#include "Dialog.h"
#include "colonize/GameData.h"
#include "game/GameState.h"
#include "game/SaveGameLoader.h"
#include "rendering/MapOverview.h"
#include "screens/SaveBrowserScreen.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "TestFixturePaths.h"

using namespace Viceroy;
namespace fs = std::filesystem;

namespace {

/** Two folders that are removed at the end: 1994 saves and named saves. */
struct SaveFolders {
    fs::path root = ViceroyTest::getTempArtifactPath("viceroy_save_browser_test");
    fs::path classic = root / "classic";
    fs::path named = root / "named";

    SaveFolders() {
        fs::remove_all(root);
        fs::create_directories(classic);
        fs::create_directories(named);
    }
    ~SaveFolders() { fs::remove_all(root); }
};

struct Fixture {
    SaveFolders folders;
    std::shared_ptr<Colonize::GameData> gameData = std::make_shared<Colonize::GameData>();
    DialogManager dialogs;
    std::unique_ptr<GameState> game;

    Fixture() {
        const bool loaded = gameData->load(ViceroyTest::getAssetsDirString());
        assert(loaded && "Failed to load assets");
        dialogs.loadFromTextFile(gameData->getGameText());
        game = GameState::createNewGame(Colonize::Difficulty::Conquistador, Colonize::Nation::English, "Tester");
    }

    void addSave(const fs::path& path, int hoursAgo) {
        const auto result = saveGameToFile(*game, path.string(), gameData.get());
        assert(result.status == SaveGameStatus::Success);
        fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::hours(hoursAgo));
    }

    std::unique_ptr<SaveBrowserScreen> open(SaveBrowserScreen::Mode mode) {
        auto screen = std::make_unique<SaveBrowserScreen>(mode, game.get());
        screen->setGameData(gameData);
        screen->setDialogManager(&dialogs);
        screen->setAssetsPath(folders.classic.string() + "/");
        screen->setVsvSavesPath(folders.named.string());
        screen->onEnter();
        return screen;
    }
};

ScreenResult press(Screen& screen, SDL_Keycode key) {
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = key;
    return screen.handleEvent(event);
}

std::string dialogName(const SaveBrowserScreen& screen) {
    return screen.getActiveDialog() ? screen.getActiveDialog()->getName() : "";
}

void testOrder(Fixture& fixture) {
    fixture.addSave(fixture.folders.classic / "COLONY00.SAV", 3);
    fixture.addSave(fixture.folders.classic / "COLONY04.SAV", 1);
    fixture.addSave(fixture.folders.named / "Middle.VSV", 2);

    const auto load = fixture.open(SaveBrowserScreen::Mode::Load);
    assert(load->getSlots().size() == 3);
    assert(load->getSlots()[0].filename == "COLONY04.SAV");
    assert(load->getSlots()[1].filename == "Middle.VSV");
    assert(load->getSlots()[2].filename == "COLONY00.SAV");
    assert(load->getSelectedIndex() == 0);
    press(*load, SDLK_DOWN);
    assert(load->getSelectedIndex() == 1);
    press(*load, SDLK_END);
    press(*load, SDLK_DOWN);
    assert(load->getSelectedIndex() == 2);
    assert(press(*load, SDLK_ESCAPE) == ScreenResult::PopScreen);

    const auto save = fixture.open(SaveBrowserScreen::Mode::Save);
    assert(save->getSlots().size() == 12);
    assert(save->getSlots()[0].isCreateNewVsv());
    assert(save->getSlots()[1].occupied && !save->getSlots().back().occupied);
}

void testSaving(Fixture& fixture) {
    const fs::path expected = fixture.folders.named / (buildDefaultVsvSaveStem(*fixture.game) + ".VSV");
    assert(!fs::exists(expected));

    // A new save under the suggested name
    auto screen = fixture.open(SaveBrowserScreen::Mode::Save);
    press(*screen, SDLK_RETURN);
    assert(dialogName(*screen) == "VICEROY_NEWSAVE");
    assert(!screen->closesOnOutsideClick());
    press(*screen, SDLK_RETURN);
    assert(fs::exists(expected));
    assert(screen->getActiveDialog() && dialogName(*screen) != "VICEROY_NEWSAVE");
    assert(press(*screen, SDLK_RETURN) == ScreenResult::PopScreen);

    // The same name again asks first, and Cancel leads back to the name
    screen = fixture.open(SaveBrowserScreen::Mode::Save);
    press(*screen, SDLK_RETURN);
    press(*screen, SDLK_RETURN);
    assert(dialogName(*screen) == "VICEROY_OVERWRITESAVE");
    press(*screen, SDLK_RETURN);
    assert(dialogName(*screen) == "VICEROY_NEWSAVE");
    press(*screen, SDLK_ESCAPE);
    assert(!screen->getActiveDialog());

    // Saving over a 1994 save asks first as well
    const auto old = fs::file_time_type::clock::now() - std::chrono::hours(100);
    const fs::path classic = fixture.folders.classic / "COLONY00.SAV";
    fs::last_write_time(classic, old);
    screen = fixture.open(SaveBrowserScreen::Mode::Save);
    while (screen->getSlots()[static_cast<size_t>(screen->getSelectedIndex())].filename != "COLONY00.SAV") {
        press(*screen, SDLK_DOWN);
    }
    press(*screen, SDLK_RETURN);
    assert(dialogName(*screen) == "VICEROY_OVERWRITESAVE");
    assert(fs::last_write_time(classic) < fs::file_time_type::clock::now() - std::chrono::hours(99));
    press(*screen, SDLK_DOWN);
    press(*screen, SDLK_RETURN);
    assert(fs::last_write_time(classic) > fs::file_time_type::clock::now() - std::chrono::hours(1));
}

void testDeleting(Fixture& fixture) {
    const fs::path named = fixture.folders.named / "Middle.VSV";
    auto screen = fixture.open(SaveBrowserScreen::Mode::Load);
    const size_t count = screen->getSlots().size();
    for (size_t i = 0; i < count; ++i) {
        const auto& slot = screen->getSlots()[static_cast<size_t>(screen->getSelectedIndex())];
        if (!slot.isVsv()) { // 1994 saves are never deleted
            press(*screen, SDLK_DELETE);
            assert(!screen->getActiveDialog());
        }
        if (slot.filename == "Middle.VSV") {
            break;
        }
        press(*screen, SDLK_DOWN);
    }
    press(*screen, SDLK_DELETE);
    assert(dialogName(*screen) == "VICEROY_DELETESAVE");
    press(*screen, SDLK_RETURN); // Cancel comes first
    assert(fs::exists(named));
    press(*screen, SDLK_DELETE);
    press(*screen, SDLK_DOWN);
    press(*screen, SDLK_RETURN);
    assert(!fs::exists(named));
    assert(screen->getSlots().size() == count - 1);
}

void testUnreadableFile(Fixture& fixture) {
    const fs::path path = fixture.folders.named / "Broken.VSV";
    fixture.addSave(path, 0);
    const auto screen = fixture.open(SaveBrowserScreen::Mode::Load);
    assert(screen->getSlots()[0].filename == "Broken.VSV");
    fs::resize_file(path, fs::file_size(path) / 2); // Damaged while the list is open
    assert(press(*screen, SDLK_RETURN) == ScreenResult::Continue);
    assert(screen->getActiveDialog());
    press(*screen, SDLK_RETURN);
    assert(!screen->getActiveDialog());
}

void testKnownArea(Fixture& fixture) {
    auto& game = *fixture.game;
    const int human = game.getHumanPlayerIndex();
    const auto setKnown = [&](bool everything) {
        for (int y = 0; y < game.getMapHeight(); ++y) {
            for (int x = 0; x < game.getMapWidth(); ++x) {
                Colonize::MapTile tile{};
                const bool isKnown = everything || (x >= 50 && x <= 53 && y >= 5 && y <= 40);
                tile.full = isKnown ? static_cast<uint8_t>(0x10 << human) : 0;
                game.setTile(3, x, y, tile);
            }
        }
    };
    setKnown(false);
    const SDL_Rect part = MapOverview::getKnownArea(game);
    assert(part.w == 24 && part.x + part.w <= game.getMapWidth() && part.x <= 50 && part.x + part.w > 53);
    assert(part.y == 3 && part.h == 40);
    setKnown(true);
    const SDL_Rect all = MapOverview::getKnownArea(game);
    assert(all.x == 0 && all.y == 0 && all.w == game.getMapWidth() && all.h == game.getMapHeight());
}

} // namespace

int main() {
    Fixture fixture;
    testOrder(fixture);
    testSaving(fixture);
    testDeleting(fixture);
    testUnreadableFile(fixture);
    testKnownArea(fixture);
    std::cout << "All save browser tests passed!\n";
    return 0;
}
