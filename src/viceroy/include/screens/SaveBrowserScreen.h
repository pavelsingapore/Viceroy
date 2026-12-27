#pragma once

#include "Dialog.h"
#include "SaveGameLoader.h"
#include "Screen.h"
#include "game/GameState.h"

#include <SDL2/SDL.h>
#include <memory>
#include <string>
#include <vector>

namespace Viceroy {

/**
 * All saved games in one list, with a small map and the main figures of the selected one.
 * Loads a game or saves the current one. Used from the title menu and in the game.
 */
class SaveBrowserScreen : public Screen {
public:
    enum class Mode {
        Load,
        Save
    };

    /** `currentGame` is needed to save and must outlive the screen. */
    explicit SaveBrowserScreen(Mode mode, GameState* currentGame = nullptr);
    ~SaveBrowserScreen() override;

    void onEnter() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    void render(SDL_Renderer* renderer) override;

    bool supportsWindowedSubScreen() const override { return true; }
    bool closesOnOutsideClick() const override { return !_activeDialog; }
    bool wantsTextInput() const override { return _activeDialog && _activeDialog->hasFocusedTextInput(); }

    const std::vector<SaveSlotInfo>& getSlots() const { return _slots; }
    int getSelectedIndex() const { return _selected; }
    const Dialog* getActiveDialog() const { return _activeDialog.get(); }

    /** Newest first; the entry for a new save on top, empty slots at the end. */
    static void sortForBrowsing(std::vector<SaveSlotInfo>& slots);

private:
    // Figures of the selected game, read from its file
    struct Preview {
        std::unique_ptr<GameState> loadedGame;
        const GameState* game = nullptr;
        SDL_Texture* map = nullptr;
        SDL_Rect knownArea{}; // In tiles
        int colonies = 0;
        int population = 0;
    };

    std::string getLabel(size_t index) const;
    std::string getSlotName(const SaveSlotInfo& slot) const;
    const SaveSlotInfo* getSelectedSlot() const;
    bool isSlotUsable(const SaveSlotInfo& slot) const;
    bool canDeleteSelected() const;

    void refreshSlots(const std::string& pathToSelect = "");
    void select(int index);
    void scrollTo(int firstRow);
    int getMaxScroll() const;
    int rowAt(int virtualX, int virtualY) const;
    void clearPreview();
    void loadPreview();

    ScreenResult activateSelected();
    ScreenResult loadSelected();
    void saveTo(const std::string& path);
    void openNewSaveDialog(const std::string& name);
    void openOverwriteDialog(const std::string& path, const std::string& nameToReturnTo);
    void openDeleteDialog();
    void openDialog(std::unique_ptr<Dialog> dialog);
    ScreenResult handleDialogEvent(const SDL_Event& event);

    void renderList();
    void renderMap(SDL_Renderer* renderer);
    void renderDetails(SDL_Renderer* renderer);

    Mode _mode;
    GameState* _currentGame = nullptr;
    std::vector<SaveSlotInfo> _slots;
    int _selected = -1;
    int _hovered = -1;
    int _firstRow = 0;
    bool _isDraggingScrollBar = false;
    Preview _preview;

    std::unique_ptr<Dialog> _activeDialog;
    std::unique_ptr<Dialog> _pendingDialog;
    bool _ignoreDialogMouseUp = false;
    bool _isFinished = false; // The game is saved; the screen closes after the confirmation
};

} // namespace Viceroy
