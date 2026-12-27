// The turn button in the bottom right corner (modern map controls).
#include "AssetManager.h"
#include "Dialog.h"
#include "FontManager.h"
#include "GameState.h"
#include "LabelManager.h"
#include "Screen.h"
#include "TestFixturePaths.h"
#include "colonize/GameData.h"
#include "game/ClientConfig.h"
#include "game/UnitActionSystem.h"
#include "screens/ColonyScreen.h"
#include "screens/GameScreen.h"

#include <SDL.h>
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>

using namespace Viceroy;
using Kind = SidePanelWidget::TurnButton::Kind;

namespace {

constexpr int kColonyX = 12;
constexpr int kColonyY = 10;
constexpr uint8_t kNoProject = 255;

std::unique_ptr<GameState> makeState() {
  auto state = std::make_unique<GameState>();
  for (int nation = 0; nation < Colonize::NUM_NATIONS; ++nation) {
    state->setPlayerControl(nation, nation == 0
                                        ? Colonize::PlayerControl::Human
                                        : Colonize::PlayerControl::Withdrawn);
  }
  auto &header = state->getHeader();
  header.year = 1492;
  header.turn = 1;
  header.mapSizeX = 58;
  header.mapSizeY = 72;
  header.events.discoveryOfTheNewWorld = 1;
  header.events.buildingAColony = 1;
  header.events.meetingTheNatives = 1;
  header.events.discoveryOfThePacificOcean = 1;
  state->setTutorialHintsEnabled(false);

  Colonize::MapTile plains{};
  plains.tile = 2;
  Colonize::MapTile explored{};
  explored.full = 0x10;
  for (int y = 8; y <= 14; ++y) {
    for (int x = 8; x <= 14; ++x) {
      state->setTile(0, x, y, plains);
      state->setTile(3, x, y, explored);
    }
  }

  // One carpenter with lumber at hand, and nothing to build.
  Colonize::ColonyData colony{};
  std::strncpy(colony.name, "Jamestown", sizeof(colony.name) - 1);
  colony.x = kColonyX;
  colony.y = kColonyY;
  colony.nation = 0;
  colony.population = 1;
  colony.occupation[0] =
      static_cast<uint8_t>(Colonize::Profession::MasterCarpenter);
  colony.profession[0] =
      static_cast<uint8_t>(Colonize::Profession::MasterCarpenter);
  std::fill(std::begin(colony.tiles), std::end(colony.tiles), -1);
  colony.buildings.townHall = 1;
  colony.buildings.carpentersShop = 1;
  colony.buildingInProduction = kNoProject;
  colony.stock[static_cast<int>(Colonize::CargoType::Food)] = 90;
  colony.stock[static_cast<int>(Colonize::CargoType::Lumber)] = 90;
  state->addColony(colony);

  for (const int x : {10, 11}) {
    Colonize::UnitData soldier{};
    soldier.type = static_cast<uint8_t>(Colonize::UnitType::Soldier);
    soldier.owner = 0;
    soldier.x = static_cast<uint8_t>(x);
    soldier.y = 11;
    soldier.transportChain.prevUnitIdx = -1;
    soldier.transportChain.nextUnitIdx = -1;
    state->addUnit(soldier);
  }
  return state;
}

struct Game {
  SDL_Surface *surface = nullptr;
  SDL_Renderer *renderer = nullptr;
  std::shared_ptr<Colonize::GameData> gameData;
  std::shared_ptr<FontManager> fontManager;
  AssetManager assetManager;
  LabelManager labelManager;
  DialogManager dialogManager;
  ClientConfig config;
  ScreenManager screenManager;
  GameScreen *screen = nullptr;

  explicit Game(bool modernControls) {
    const std::string assets = ViceroyTest::getAssetsDirString();
    surface = SDL_CreateRGBSurfaceWithFormat(0, 640, 400, 32,
                                             SDL_PIXELFORMAT_RGBA32);
    renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);

    gameData = std::make_shared<Colonize::GameData>();
    Colonize::ExtensionLoadOptions options;
    options.builtinOverlayDirs = {"extensions"};
    const bool loaded = gameData->load(assets, options);
    assert(loaded);
    fontManager = std::make_shared<FontManager>();
    fontManager->setAssetsPath(assets);
    fontManager->loadDefaultPalette();
    fontManager->loadStandardFonts();
    assetManager.initialize(renderer, assets);
    assetManager.setDefaultPalette(fontManager->getPalette());
    labelManager.loadFromTextFile(gameData->getLabels());
    dialogManager.loadFromTextFile(gameData->getGameText());
    config.setModernMapControlsEnabled(modernControls);

    screenManager.setRenderer(renderer);
    screenManager.setClientConfig(&config);
    screenManager.setDialogManager(&dialogManager);
    screenManager.setLabelManager(&labelManager);
    screenManager.setAssetManager(&assetManager);
    screenManager.setGameData(gameData);
    screenManager.setFontManager(fontManager);
    screenManager.setPalette(fontManager->getPalette());
    screenManager.setAssetsPath(assets);

    auto gameScreen = std::make_unique<GameScreen>(makeState());
    screen = gameScreen.get();
    screenManager.setRootScreen(std::move(gameScreen));
    screenManager.applyPendingTransitions();
    screenManager.render(renderer);
  }

  ~Game() {
    screenManager.setRootScreen(nullptr);
    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
  }

  GameState &state() { return *screen->getGameState(); }
  Kind kind() const { return screen->currentTurnButton().kind; }

  void clickButton(uint8_t mouseButton = SDL_BUTTON_LEFT, uint8_t clicks = 1) {
    const SDL_Rect rect = SidePanelWidget::getTurnButtonRect(
        screen->getSidePanel().getPanelLayout());
    SDL_Event event{};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = mouseButton;
    event.button.clicks = clicks;
    event.button.x = rect.x + rect.w / 2;
    event.button.y = rect.y + rect.h / 2;
    screenManager.handleEvent(event);
    event.type = SDL_MOUSEBUTTONUP;
    screenManager.handleEvent(event);
    screenManager.applyPendingTransitions();
  }

  void pressKey(SDL_Keycode key) {
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = key;
    screenManager.handleEvent(event);
    screenManager.applyPendingTransitions();
  }
};

void test_button_leads_through_the_turn() {
  std::cout << "Testing the turn button from units to the next turn..."
            << std::endl;
  Game game(true);
  auto &state = game.state();
  assert(state.getActiveUnitIndex() == -1);
  assert(game.kind() == Kind::NextUnit);
  assert(game.screen->currentTurnButton().unitCount == 2);

  // It selects one waiting unit after the other.
  game.clickButton();
  const int first = state.getActiveUnitIndex();
  assert(first >= 0);
  game.clickButton();
  assert(state.getActiveUnitIndex() >= 0 && state.getActiveUnitIndex() != first);
  assert(state.getYear() == 1492);

  // Units with a standing order do not count.
  state.getUnit(0)->order = UnitActionSystem::kOrderFortified;
  assert(game.screen->currentTurnButton().unitCount == 1);
  state.setActiveUnitIndex(1);
  game.pressKey(SDLK_SPACE);
  assert(state.getUnit(1)->moves > 0);

  // The turn does not end by itself after the last unit: the colony has nothing to build.
  assert(state.getYear() == 1492);
  assert(game.kind() == Kind::ChooseBuilding);
  assert(game.screen->currentTurnButton().colonyIndex == 0);
  game.clickButton();
  assert(dynamic_cast<ColonyScreen *>(game.screenManager.getCurrentScreen()));
  game.pressKey(SDLK_ESCAPE); // the list of buildings
  assert(dynamic_cast<ColonyScreen *>(game.screenManager.getCurrentScreen()));
  game.pressKey(SDLK_ESCAPE); // the colony
  assert(game.screenManager.getCurrentScreen() == game.screen);

  // It asks once a turn, so that a colony may stay without a project.
  assert(state.getColonies()[0].buildingInProduction == kNoProject);
  assert(game.kind() == Kind::EndTurn);

  // The second half of a double click does not end a turn.
  game.clickButton(SDL_BUTTON_LEFT, 2);
  assert(state.getYear() == 1492);
  game.clickButton();
  assert(state.getYear() == 1493);
  std::cout << "[PASS] test_button_leads_through_the_turn" << std::endl;
}

void test_right_click_ends_the_turn_anyway() {
  std::cout << "Testing the right click on the turn button..." << std::endl;
  Game game(true);
  game.clickButton(SDL_BUTTON_RIGHT);
  assert(game.screen->hasActiveDialog());
  assert(game.screen->getActiveDialog()->getName() == "VICEROY_ENDTURN");
  assert(game.state().getYear() == 1492);

  game.pressKey(SDLK_DOWN); // No
  game.pressKey(SDLK_RETURN);
  assert(!game.screen->hasActiveDialog());
  assert(game.state().getYear() == 1492);

  game.clickButton(SDL_BUTTON_RIGHT);
  game.pressKey(SDLK_RETURN); // Yes
  assert(game.state().getYear() == 1493);
  std::cout << "[PASS] test_right_click_ends_the_turn_anyway" << std::endl;
}

void test_space_still_ends_the_turn() {
  std::cout << "Testing the space bar next to the turn button..." << std::endl;
  Game game(true);
  auto &state = game.state();
  for (int i = 0; i < 2; ++i) {
    state.getUnit(i)->order = UnitActionSystem::kOrderFortified;
  }
  state.getColonies()[0].buildingInProduction = 0;
  game.screen->onResume();
  assert(game.kind() == Kind::EndTurn);
  assert(game.screen->isAwaitingEndOfTurn());
  game.pressKey(SDLK_SPACE);
  assert(state.getYear() == 1493);
  std::cout << "[PASS] test_space_still_ends_the_turn" << std::endl;
}

void test_classic_controls_have_no_button() {
  std::cout << "Testing classic controls without the turn button..."
            << std::endl;
  Game game(false);
  assert(game.kind() == Kind::Hidden);
  game.pressKey(SDLK_SPACE);
  assert(game.state().getYear() == 1492);
  game.pressKey(SDLK_SPACE); // the last unit: the turn ends by itself
  assert(game.state().getYear() == 1493);
  std::cout << "[PASS] test_classic_controls_have_no_button" << std::endl;
}

} // namespace

int main() {
  if (ViceroyTest::getAssetsDir().empty()) {
    std::cout << "Skipping turn button tests (no game assets)" << std::endl;
    return 0;
  }
  test_button_leads_through_the_turn();
  test_right_click_ends_the_turn_anyway();
  test_space_still_ends_the_turn();
  test_classic_controls_have_no_button();
  std::cout << "All turn button tests passed!" << std::endl;
  return 0;
}
