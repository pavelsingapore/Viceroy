#pragma once

#include "game/GameState.h"
#include "game/TurnSystem.h"

#include <string>
#include <vector>

namespace Viceroy {

class Dialog;
class DialogManager;

/** One line of the turn report. */
struct TurnReportEntry {
    enum class Target {
        None,
        Colony, // A click opens the colony
        Europe, // A click opens the European view
        Map     // A click shows the place on the map
    };

    std::string text;
    std::string place; // Colony name, home port, or empty for news from nowhere in particular
    size_t iconSprite = 0; // In ICONS.SS
    bool isWarning = false; // Something the player will want to change
    Target target = Target::None;
    int colonyIndex = -1;
    int colonyView = -1; // Lower panel the colony opens with, -1 = the usual one
    int unitIndex = -1;  // Unit the colony opens with
    int tileX = -1;
    int tileY = -1;
};

/** The news of one turn, ordered by place, with the warnings of each place first. */
struct TurnReport {
    std::vector<TurnReportEntry> entries;
    uint16_t year = 0;
    bool isAutumn = false;
    uint32_t gold = 0;
    int taxPercent = 0;
};

/**
 * Collects the routine news of a turn, which the original game shows one dialog at a time.
 *
 * Decisions and events of the story (the king, founding fathers, wars, a lost colony) are not routine
 * and keep their dialogs.
 */
class TurnReportBuilder {
public:
    static bool isRoutineNews(TurnAlertKind kind);

    /**
     * @param saleMessages Sales of the custom houses, each starting with the name of the colony.
     * Texts are the @REPORT_<dialog> entries of GAME.TXT.EXT, or else the text of the original dialog.
     */
    static TurnReport build(const GameState& state, const Colonize::GameData& gameData,
                            const DialogManager& dialogs, const std::vector<TurnAlert>& news,
                            const std::vector<std::string>& saleMessages);

    /** The colony of an entry now, or -1. Colonies may have been lost, and others renumbered, since. */
    static int findColony(const GameState& state, const TurnReportEntry& entry);

    /** Put the names and numbers of an alert into its dialog. */
    static void applyPlaceholders(Dialog& dialog, const TurnAlert& alert);
};

} // namespace Viceroy
