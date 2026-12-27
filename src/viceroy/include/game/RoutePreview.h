#pragma once

#include "GameState.h"
#include "colonize/GameData.h"

#include <vector>

namespace Viceroy {

/** One tile of a planned route. */
struct RouteStep {
    int x = 0;
    int y = 0;
    int turn = 1; // 1 = reached this turn, 2 = next turn, ...
};

/** The way a unit would take to a tile, before the order is given. */
struct PlannedRoute {
    int startX = -1;
    int startY = -1;
    int targetX = -1;
    int targetY = -1;
    std::vector<RouteStep> steps;  // Without the starting tile; may stop short of the target, see below
    bool continuesUnseen = false;  // The rest runs through land or sea the player has not explored

    bool empty() const { return startX < 0 || (steps.empty() && !continuesUnseen); }
};

/**
 * Works out routes for display. Nothing here changes the game.
 *
 * The route is the one the movement code follows: the same path search, the same movement costs, the
 * same rule that a unit with any movement left can always make one more step.
 */
class RoutePreview {
public:
    /**
     * The route a unit takes when the player sends it to a tile. Empty when the order would be refused.
     * A ship that lands its passengers stops on the water next to the target.
     */
    static PlannedRoute planOrder(const GameState& state, const Colonize::GameData& gameData,
                                  int unitIndex, int targetX, int targetY);

    /** The rest of a Go To order the unit is carrying out. Empty when it has none. */
    static PlannedRoute planCurrentOrder(const GameState& state, const Colonize::GameData& gameData,
                                         int unitIndex);

    /** Cut the route at the first tile that `nation` has not explored. */
    static void hideUnexplored(PlannedRoute& route, const GameState& state, int nation);
};

} // namespace Viceroy
