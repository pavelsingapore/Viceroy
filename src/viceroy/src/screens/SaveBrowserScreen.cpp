#include "screens/SaveBrowserScreen.h"

#include "PaletteConstants.h"
#include "colonize/GameData.h"
#include "managers/AssetManager.h"
#include "rendering/LabelManager.h"
#include "rendering/MapOverview.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <iostream>

namespace Viceroy {

namespace {

constexpr int kListX = 6;
constexpr int kListTop = 13;
constexpr int kListWidth = 179;
constexpr int kRowHeight = 20;
constexpr int kVisibleRows = 9;
constexpr int kListHeight = kVisibleRows * kRowHeight;
constexpr int kScrollBarWidth = 4;
constexpr int kDetailsX = 194;
constexpr int kDetailsRight = 314;
constexpr int kDetailsTop = 109;
constexpr int kDetailsLineHeight = 10;
constexpr SDL_Rect kMapBox{kDetailsX, 13, kDetailsRight - kDetailsX, 91};
constexpr SDL_Rect kMainButton{kDetailsX, 181, 58, 13};
constexpr SDL_Rect kDeleteButton{256, 181, 58, 13};

// @VICEROY_SAVEBROWSER in LABELS.TXT.EXT
constexpr const char* kSection = "VICEROY_SAVEBROWSER";
constexpr size_t kLabelLoadTitle = 0;
constexpr size_t kLabelSaveTitle = 1;
constexpr size_t kLabelNewSave = 2;
constexpr size_t kLabelNewSaveHint = 3;
constexpr size_t kLabelEmpty = 4;
constexpr size_t kLabelAutosave = 5;
constexpr size_t kLabelNoSaves = 6;
constexpr size_t kLabelLoad = 7;
constexpr size_t kLabelSave = 8;
constexpr size_t kLabelDelete = 9;
constexpr size_t kLabelColonies = 10;
constexpr size_t kLabelPopulation = 11;
constexpr size_t kLabelGold = 12;
constexpr size_t kLabelSaved = 13;
constexpr size_t kLabelUnreadable = 14;

bool pointInRect(int x, int y, const SDL_Rect& rect) {
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

std::string formatFileTime(std::filesystem::file_time_type time) {
    if (time == std::filesystem::file_time_type{}) {
        return "";
    }
    const auto age = std::filesystem::file_time_type::clock::now() - time;
    const auto systemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        std::chrono::system_clock::now() - age);
    const std::time_t seconds = std::chrono::system_clock::to_time_t(systemTime);
    const std::tm* local = std::localtime(&seconds);
    char text[32]{};
    if (!local || std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", local) == 0) {
        return "";
    }
    return text;
}

std::string joinNonEmpty(const std::vector<std::string>& parts) {
    std::string text;
    for (const auto& part : parts) {
        if (!part.empty()) {
            text += (text.empty() ? "" : ", ") + part;
        }
    }
    return text;
}

} // namespace

SaveBrowserScreen::SaveBrowserScreen(Mode mode, GameState* currentGame)
    : _mode(mode)
    , _currentGame(currentGame) {
}

SaveBrowserScreen::~SaveBrowserScreen() {
    clearPreview();
}

std::string SaveBrowserScreen::getLabel(size_t index) const {
    return getLabelManager() ? getLabelManager()->getLabel(kSection, index) : "";
}

std::string SaveBrowserScreen::getSlotName(const SaveSlotInfo& slot) const {
    if (slot.isCreateNewVsv()) {
        return getLabel(kLabelNewSave);
    }
    std::string name = slot.displayName;
    if (slot.isVsv()) { // Blanks of the typed name are underscores in the file name
        std::replace(name.begin(), name.end(), '_', ' ');
    }
    return name;
}

void SaveBrowserScreen::sortForBrowsing(std::vector<SaveSlotInfo>& slots) {
    const auto group = [](const SaveSlotInfo& slot) {
        if (slot.isCreateNewVsv()) {
            return 0;
        }
        return slot.occupied ? 1 : 2;
    };
    std::stable_sort(slots.begin(), slots.end(), [&group](const SaveSlotInfo& a, const SaveSlotInfo& b) {
        if (group(a) != group(b)) {
            return group(a) < group(b);
        }
        return a.occupied && b.occupied && a.modified > b.modified;
    });
}

void SaveBrowserScreen::onEnter() {
    Screen::onEnter();
    refreshSlots();
}

void SaveBrowserScreen::refreshSlots(const std::string& pathToSelect) {
    const auto gameData = getGameData();
    _slots = _mode == Mode::Save
        ? enumerateAllSaveSlots(getAssetsPath(), gameData.get(), getLabelManager(), true, getEffectiveVsvSavesPath())
        : enumerateSaveSlots(getAssetsPath(), gameData.get(), getLabelManager(), getEffectiveVsvSavesPath());
    sortForBrowsing(_slots);

    int index = _slots.empty() ? -1 : 0;
    for (size_t i = 0; i < _slots.size() && !pathToSelect.empty(); ++i) {
        if (_slots[i].filePath == pathToSelect) {
            index = static_cast<int>(i);
        }
    }
    _hovered = -1;
    scrollTo(_firstRow);
    select(index);
}

const SaveSlotInfo* SaveBrowserScreen::getSelectedSlot() const {
    return _selected >= 0 && _selected < static_cast<int>(_slots.size()) ? &_slots[static_cast<size_t>(_selected)]
                                                                         : nullptr;
}

bool SaveBrowserScreen::isSlotUsable(const SaveSlotInfo& slot) const {
    if (_mode == Mode::Load) {
        return slot.occupied;
    }
    return _currentGame && (slot.isVsv() || !_currentGame->requiresNativeSaveFormat());
}

bool SaveBrowserScreen::canDeleteSelected() const {
    const auto* slot = getSelectedSlot();
    return slot && slot->occupied && slot->isVsv();
}

int SaveBrowserScreen::getMaxScroll() const {
    return std::max(0, static_cast<int>(_slots.size()) - kVisibleRows);
}

void SaveBrowserScreen::scrollTo(int firstRow) {
    _firstRow = std::clamp(firstRow, 0, getMaxScroll());
}

void SaveBrowserScreen::select(int index) {
    _selected = _slots.empty() ? -1 : std::clamp(index, 0, static_cast<int>(_slots.size()) - 1);
    if (_selected >= 0) {
        scrollTo(std::clamp(_firstRow, _selected - kVisibleRows + 1, _selected));
    }
    loadPreview();
}

int SaveBrowserScreen::rowAt(int virtualX, int virtualY) const {
    if (!pointInRect(virtualX, virtualY, SDL_Rect{kListX, kListTop, kListWidth, kListHeight})) {
        return -1;
    }
    const int row = _firstRow + (virtualY - kListTop) / kRowHeight;
    return row < static_cast<int>(_slots.size()) ? row : -1;
}

void SaveBrowserScreen::clearPreview() {
    if (_preview.map) {
        SDL_DestroyTexture(_preview.map);
    }
    _preview = Preview{};
}

void SaveBrowserScreen::loadPreview() {
    clearPreview();
    const auto* slot = getSelectedSlot();
    if (!slot) {
        return;
    }
    if (slot->isCreateNewVsv()) {
        _preview.game = _currentGame;
    } else if (slot->occupied) {
        _preview.loadedGame = loadSaveGameFromFile(slot->filePath).gameState;
        _preview.game = _preview.loadedGame.get();
    }
    if (!_preview.game) {
        return;
    }
    const int human = _preview.game->getHumanPlayerIndex();
    for (const auto& colony : _preview.game->getColonies()) {
        if (colony.population > 0 && static_cast<int>(colony.nation) == human) {
            ++_preview.colonies;
            _preview.population += colony.population;
        }
    }
}

ScreenResult SaveBrowserScreen::activateSelected() {
    const auto* slot = getSelectedSlot();
    if (!slot || !isSlotUsable(*slot)) {
        return ScreenResult::Continue;
    }
    if (_mode == Mode::Load) {
        return loadSelected();
    }
    if (slot->isCreateNewVsv()) {
        openNewSaveDialog(buildDefaultVsvSaveStem(*_currentGame));
    } else if (slot->occupied) {
        openOverwriteDialog(slot->filePath, "");
    } else {
        saveTo(slot->filePath);
    }
    return ScreenResult::Continue;
}

ScreenResult SaveBrowserScreen::loadSelected() {
    const SaveSlotInfo slot = *getSelectedSlot();
    auto gameScreen = createGameScreenFromSaveFile(slot.filePath);
    if (!gameScreen) {
        std::cerr << "Failed to load saved game: " << slot.filePath << std::endl;
        if (getDialogManager()) {
            openDialog(createLoadConfirmationDialog(*getDialogManager(), LoadSaveGameStatus::Error, slot.filename));
        }
        return ScreenResult::Continue;
    }
    setRootScreen(std::move(gameScreen));
    return ScreenResult::SetRootScreen;
}

void SaveBrowserScreen::saveTo(const std::string& path) {
    const auto result = saveGameToFile(*_currentGame, path, getGameData().get(), getLabelManager());
    _isFinished = result.status == SaveGameStatus::Success;
    if (!_isFinished) {
        std::cerr << "Failed to save the game: " << path << std::endl;
    }
    refreshSlots(path);
    if (getDialogManager()) {
        openDialog(createSaveConfirmationDialog(*getDialogManager(), result.status, result.filename,
                                                result.description));
    }
}

void SaveBrowserScreen::openNewSaveDialog(const std::string& name) {
    if (!getDialogManager()) {
        return;
    }
    auto dialog = createNewVsvSaveDialog(*getDialogManager(), name);
    if (!dialog) {
        return;
    }
    dialog->setOptionActivatedCallback([this](Dialog& activated, int option) {
        if (option < 0 || activated.getOptionId(option) == "cancel_save") {
            return;
        }
        std::string stem = sanitizeVsvSaveStem(activated.getOptionInputTextById("save_name"));
        if (stem.empty()) {
            stem = buildDefaultVsvSaveStem(*_currentGame);
        }
        const std::string folder = getEffectiveVsvSavesPath();
        if (const auto existing = findExistingVsvSavePath(folder, stem)) {
            openOverwriteDialog(*existing, stem);
        } else {
            saveTo((std::filesystem::path(folder) / (stem + ".VSV")).string());
        }
    });
    openDialog(std::move(dialog));
}

void SaveBrowserScreen::openOverwriteDialog(const std::string& path, const std::string& nameToReturnTo) {
    if (!getDialogManager()) {
        return;
    }
    auto dialog = createOverwriteSaveDialog(*getDialogManager(), std::filesystem::path(path).filename().string());
    if (!dialog) {
        return;
    }
    dialog->setOptionActivatedCallback([this, path, nameToReturnTo](Dialog& activated, int option) {
        if (activated.getOptionId(option) == "confirm_overwrite") {
            saveTo(path);
        } else if (!nameToReturnTo.empty()) {
            openNewSaveDialog(nameToReturnTo);
        }
    });
    openDialog(std::move(dialog));
}

void SaveBrowserScreen::openDeleteDialog() {
    if (!canDeleteSelected() || !getDialogManager()) {
        return;
    }
    auto dialog = createDeleteSaveDialog(*getDialogManager(), *getSelectedSlot());
    if (!dialog) {
        return;
    }
    dialog->setOptionActivatedCallback([this](Dialog& activated, int option) {
        if (activated.getOptionId(option) == "confirm_delete" && canDeleteSelected()) {
            const int index = _selected;
            deleteVsvSaveFile(getSelectedSlot()->filePath);
            refreshSlots();
            select(index);
        }
    });
    openDialog(std::move(dialog));
}

void SaveBrowserScreen::openDialog(std::unique_ptr<Dialog> dialog) {
    if (_activeDialog) { // Called from a button of that dialog, which is still in use
        _pendingDialog = std::move(dialog);
        return;
    }
    _ignoreDialogMouseUp = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0;
    _activeDialog = std::move(dialog);
}

ScreenResult SaveBrowserScreen::handleDialogEvent(const SDL_Event& event) {
    if (event.type == SDL_MOUSEBUTTONUP && _ignoreDialogMouseUp) {
        _ignoreDialogMouseUp = false;
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN) {
        _ignoreDialogMouseUp = false;
    }

    bool isClosed = false;
    handleModalDialog(
        event, *_activeDialog, [&isClosed]() { isClosed = true; },
        [this, &isClosed](int /*option*/) { isClosed = _pendingDialog || !_activeDialog->shouldKeepOpen(); });
    if (!isClosed) {
        return ScreenResult::Continue;
    }
    _activeDialog = std::move(_pendingDialog);
    return !_activeDialog && _isFinished ? ScreenResult::PopScreen : ScreenResult::Continue;
}

ScreenResult SaveBrowserScreen::handleEvent(const SDL_Event& event) {
    if (_activeDialog) {
        return handleDialogEvent(event);
    }

    if (event.type == SDL_KEYDOWN) {
        switch (event.key.keysym.sym) {
            case SDLK_ESCAPE:
                return ScreenResult::PopScreen;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                return event.key.repeat ? ScreenResult::Continue : activateSelected();
            case SDLK_DELETE:
            case SDLK_BACKSPACE:
                openDeleteDialog();
                return ScreenResult::Continue;
            case SDLK_UP:
                select(_selected - 1);
                return ScreenResult::Continue;
            case SDLK_DOWN:
                select(_selected + 1);
                return ScreenResult::Continue;
            case SDLK_PAGEUP:
                select(_selected - kVisibleRows);
                return ScreenResult::Continue;
            case SDLK_PAGEDOWN:
                select(_selected + kVisibleRows);
                return ScreenResult::Continue;
            case SDLK_HOME:
                select(0);
                return ScreenResult::Continue;
            case SDLK_END:
                select(static_cast<int>(_slots.size()) - 1);
                return ScreenResult::Continue;
            default:
                return ScreenResult::Continue;
        }
    }
    if (event.type == SDL_MOUSEWHEEL && event.wheel.y != 0) {
        scrollTo(_firstRow - event.wheel.y);
        _hovered = -1;
        return ScreenResult::Continue;
    }

    const auto toVirtual = [](int pixel, float scale) {
        return (scale > 0.0f) ? static_cast<int>(std::floor(static_cast<float>(pixel) / scale)) : pixel;
    };
    const auto scrollToMouse = [this](int y) {
        const int rows = static_cast<int>(_slots.size());
        scrollTo((y - kListTop) * rows / kListHeight - kVisibleRows / 2);
    };
    if (event.type == SDL_MOUSEMOTION) {
        const int y = toVirtual(event.motion.y, getScaleY());
        if (_isDraggingScrollBar) {
            scrollToMouse(y);
        }
        _hovered = rowAt(toVirtual(event.motion.x, getScaleX()), y);
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONUP) {
        _isDraggingScrollBar = false;
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const int x = toVirtual(event.button.x, getScaleX());
        const int y = toVirtual(event.button.y, getScaleY());
        if (isOnCloseButton(x, y)) {
            return ScreenResult::PopScreen;
        }
        if (pointInRect(x, y, kMainButton)) {
            return activateSelected();
        }
        if (pointInRect(x, y, kDeleteButton)) {
            openDeleteDialog();
            return ScreenResult::Continue;
        }
        // A little wider than drawn, so that it is easy to catch
        if (getMaxScroll() > 0 &&
            pointInRect(x, y, SDL_Rect{kListX + kListWidth, kListTop, kScrollBarWidth + 4, kListHeight})) {
            _isDraggingScrollBar = true;
            scrollToMouse(y);
            return ScreenResult::Continue;
        }
        const int row = rowAt(x, y);
        if (row >= 0) {
            const bool isSelected = row == _selected;
            if (!isSelected) {
                select(row);
            }
            if (isSelected && event.button.clicks == 2) {
                return activateSelected();
            }
        }
    }
    return ScreenResult::Continue;
}

void SaveBrowserScreen::renderList() {
    const SDL_Color white = getColor(PaletteIndex::White);
    const SDL_Color gold = getColor(PaletteIndex::GoldEmphasis);
    const SDL_Color faint = getColor(PaletteIndex::BrownHighlight);
    const SDL_Color line = getColor(PaletteIndex::BrownHighlight);
    const auto gameData = getGameData();

    if (_slots.empty()) {
        drawTextVirtual(getLabel(kLabelNoSaves), kListX + kListWidth / 2, 90, white, FontType::Tiny, TextAlign::Center);
        return;
    }

    const int last = std::min(_firstRow + kVisibleRows, static_cast<int>(_slots.size()));
    for (int row = _firstRow; row < last; ++row) {
        const auto& slot = _slots[static_cast<size_t>(row)];
        const int y = kListTop + (row - _firstRow) * kRowHeight;
        const SDL_Rect rect{kListX, y, kListWidth, kRowHeight};
        if (row == _selected) {
            drawFilledRect(rect, getColor(PaletteIndex::BrownSelection), true);
        } else if (row == _hovered) {
            drawStrokedRect(rect, line, 1, true);
        }
        if (row > _firstRow) {
            drawLineVirtual(kListX, y, kListX + kListWidth, y, line);
        }

        std::string tag;
        std::string details;
        if (slot.isCreateNewVsv()) {
            details = getLabel(kLabelNewSaveHint);
        } else if (!slot.occupied) {
            details = getLabel(kLabelEmpty);
        } else {
            // The original keeps its own automatic saves in the last two places
            const bool isAutomatic = slot.isAutosave || (!slot.isVsv() && slot.slotNumber >= 8);
            tag = isAutomatic ? getLabel(kLabelAutosave) : "";
            const std::string season = gameData ? gameData->getSeasonName(slot.autumn ? 1 : 0) + " " : "";
            details = joinNonEmpty({season + std::to_string(slot.year), slot.leaderName, slot.nationName});
        }

        const bool isUsable = isSlotUsable(slot);
        const int right = kListX + kListWidth - 4;
        std::string name = getSlotName(slot);
        const std::string saved = slot.occupied ? "   " + formatFileTime(slot.modified) : "";
        const int room = kListWidth - 12 - (tag.empty() ? 0 : measureText(tag, FontType::Tiny) + 4) -
                         (saved.empty() ? 0 : measureText(saved, FontType::Tiny));
        while (name.size() > 1 && measureText(name, FontType::Tiny) > room) {
            name.pop_back();
        }
        drawTextVirtual(name + saved, kListX + 4, y + 4, isUsable ? gold : faint, FontType::Tiny, TextAlign::Left);
        if (!tag.empty()) {
            drawTextVirtual(tag, right, y + 4, isUsable ? white : faint, FontType::Tiny, TextAlign::Right);
        }
        drawTextVirtual(details, kListX + 4, y + 12, isUsable ? white : faint, FontType::Tiny, TextAlign::Left);
    }

    if (getMaxScroll() > 0) {
        const int total = static_cast<int>(_slots.size());
        const int thumb = std::max(10, kListHeight * kVisibleRows / total);
        const int thumbY = kListTop + (kListHeight - thumb) * _firstRow / getMaxScroll();
        const int x = kListX + kListWidth;
        drawFilledRect(SDL_Rect{x, kListTop, kScrollBarWidth, kListHeight}, getColor(PaletteIndex::Black), true);
        drawFilledRect(SDL_Rect{x, thumbY, kScrollBarWidth, thumb}, line, true);
    }
}

void SaveBrowserScreen::renderMap(SDL_Renderer* renderer) {
    // The known part of the map fills the box; the rest is cut off
    const SDL_Rect inside = scaleRect(SDL_Rect{kMapBox.x + 1, kMapBox.y + 1, kMapBox.w - 2, kMapBox.h - 2});
    const SDL_Rect& area = _preview.knownArea;
    const float tileWidth = std::min(static_cast<float>(inside.w) / static_cast<float>(area.w),
                                     static_cast<float>(inside.h) / static_cast<float>(area.h) * getScaleX() / getScaleY());
    const float tileHeight = tileWidth * getScaleY() / getScaleX();
    const float x = static_cast<float>(inside.x) + 0.5f * static_cast<float>(inside.w) -
                    (static_cast<float>(area.x) + 0.5f * static_cast<float>(area.w)) * tileWidth;
    const float y = static_cast<float>(inside.y) + 0.5f * static_cast<float>(inside.h) -
                    (static_cast<float>(area.y) + 0.5f * static_cast<float>(area.h)) * tileHeight;
    const SDL_FRect target{x, y, tileWidth * static_cast<float>(_preview.game->getMapWidth()),
                           tileHeight * static_cast<float>(_preview.game->getMapHeight())};
    SDL_RenderSetClipRect(renderer, &inside);
    SDL_RenderCopyF(renderer, _preview.map, nullptr, &target);
    SDL_RenderSetClipRect(renderer, nullptr);
}

void SaveBrowserScreen::renderDetails(SDL_Renderer* renderer) {
    const auto* slot = getSelectedSlot();
    drawFilledRect(kMapBox, getColor(PaletteIndex::Black), true);
    drawStrokedRect(kMapBox, getColor(PaletteIndex::BrownHighlight), 1, true);
    if (!slot) {
        return;
    }

    const SDL_Color white = getColor(PaletteIndex::White);
    if (_preview.game) {
        if (!_preview.map) {
            const bool isSmooth = getAssetManager() && !getAssetManager()->getHdArtPath().empty();
            _preview.map = MapOverview::createTexture(renderer, *this, *_preview.game, isSmooth);
            _preview.knownArea = MapOverview::getKnownArea(*_preview.game);
        }
        if (_preview.map) {
            renderMap(renderer);
        }

        const auto& game = *_preview.game;
        const auto gameData = getGameData();
        const int human = game.getHumanPlayerIndex();
        std::string leader = slot->leaderName;
        std::string nation = slot->nationName;
        std::string difficulty = slot->difficultyName;
        if (slot->isCreateNewVsv() && human >= 0) {
            leader = game.getPlayer(human).name;
            if (const auto* country = gameData ? gameData->getCountryByIndex(human) : nullptr) {
                nation = country->nationality;
            }
            if (const auto* level = gameData ? gameData->getDifficultyLevel(game.getHeader().difficulty) : nullptr) {
                difficulty = level->name;
            }
        }

        int y = kDetailsTop;
        const auto writeLine = [&](const std::string& text, SDL_Color color) {
            drawTextVirtual(text, kDetailsX, y, color, FontType::Tiny, TextAlign::Left);
            y += kDetailsLineHeight;
        };
        const auto writeFigure = [&](size_t label, int value) {
            drawTextVirtual(std::to_string(value), kDetailsRight, y, white, FontType::Tiny, TextAlign::Right);
            writeLine(getLabel(label), white);
        };
        const std::string season = gameData ? gameData->getSeasonName(game.isAutumn() ? 1 : 0) + " " : "";
        drawTextVirtual(season + std::to_string(game.getYear()), kDetailsRight, y,
                        getColor(PaletteIndex::GoldEmphasis), FontType::Tiny, TextAlign::Right);
        writeLine(leader, getColor(PaletteIndex::GoldEmphasis));
        writeLine(joinNonEmpty({nation, difficulty}), white);
        writeFigure(kLabelColonies, _preview.colonies);
        writeFigure(kLabelPopulation, _preview.population);
        if (human >= 0) {
            writeFigure(kLabelGold, static_cast<int>(game.getGold(game.getHumanNation())));
        }
        if (const std::string saved = formatFileTime(slot->modified); !saved.empty()) {
            drawTextVirtual(saved, kDetailsRight, y, white, FontType::Tiny, TextAlign::Right);
            writeLine(getLabel(kLabelSaved), white);
        }
    } else {
        drawTextVirtual(getLabel(slot->occupied ? kLabelUnreadable : kLabelEmpty), kMapBox.x + kMapBox.w / 2,
                        kMapBox.y + kMapBox.h / 2 - 3, white, FontType::Tiny, TextAlign::Center);
    }

    if (isSlotUsable(*slot) && (_mode == Mode::Save || _preview.game)) {
        drawPageButton(getLabel(_mode == Mode::Load ? kLabelLoad : kLabelSave), kMainButton);
    }
    if (canDeleteSelected()) {
        drawPageButton(getLabel(kLabelDelete), kDeleteButton);
    }
}

void SaveBrowserScreen::render(SDL_Renderer* renderer) {
    Screen::render(renderer);
    fillTiledRect(SDL_Rect{0, 0, 320, 200}, "WOODTILE.SS", 0);
    drawTitleBar(getLabel(_mode == Mode::Load ? kLabelLoadTitle : kLabelSaveTitle));
    drawContentFrame();
    renderList();
    renderDetails(renderer);
    if (_activeDialog) {
        renderModalDialog(renderer, _activeDialog.get(), true);
    }
}

} // namespace Viceroy
