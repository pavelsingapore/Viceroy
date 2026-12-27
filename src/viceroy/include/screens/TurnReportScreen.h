#pragma once

#include "Screen.h"
#include "colonize/GameData.h"
#include "game/GameState.h"
#include "game/TurnReport.h"

#include <functional>
#include <string>
#include <vector>

namespace Viceroy {

/**
 * The routine news of a turn on one page, grouped by colony.
 *
 * A click on a line opens the colony it is about, or shows the place on the map; closing the colony
 * leads back to the report. The report stays available under REPORTS until the next turn.
 */
class TurnReportScreen : public Screen {
public:
    struct Callbacks {
        std::function<void(const TurnReportEntry&)> onOpenPlace; // Colony or Europe; the report stays open
        std::function<void(int tileX, int tileY)> onShowOnMap;   // The report closes
        std::function<void()> onClosed;
    };

    TurnReportScreen(const GameState& gameState, const Colonize::GameData* gameData, TurnReport report,
                     Callbacks callbacks);

    void onEnter() override;
    void onPopped() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    void render(SDL_Renderer* renderer) override;
    bool supportsWindowedSubScreen() const override { return true; }
    bool closesOnOutsideClick() const override { return true; }

    int getPageCount() const;
    int getCurrentPage() const { return _currentPage; }
    size_t getRowCount() const { return _rows.size(); }

private:
    // A line on the page. Long texts continue on a second one.
    struct Row {
        size_t entry = 0;
        std::string text;
        bool startsEntry = false;
        bool startsPlace = false;
    };

    std::string getLabel(const std::string& section, size_t index, const std::string& fallback = "") const;
    void layOutRows();
    int rowAt(int virtualX, int virtualY) const;
    ScreenResult openRow(const Row& row);
    void turnPage(int delta);

    const GameState& _gameState;
    const Colonize::GameData* _gameData;
    TurnReport _report;
    Callbacks _callbacks;
    std::vector<Row> _rows;
    int _currentPage = 0;
    int _hoveredRow = -1;
    Uint32 _openedAt = 0;
};

} // namespace Viceroy
