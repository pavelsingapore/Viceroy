#include "game/RoutePreview.h"

#include "FogOfWarSystem.h"
#include "MovementSystem.h"
#include "UnitActionSystem.h"

#include <algorithm>
#include <cstdlib>

namespace Viceroy {

namespace {

const Colonize::UnitData* getMapUnit(const GameState& state, int unitIndex) {
    const auto* unit = state.getUnit(unitIndex);
    return (unit && unit->type != 0xFF && !unit->isInEuropeOrTransit()) ? unit : nullptr;
}

/** Steps with the turn each is reached, spending movement the way MovementSystem::executeMove does. */
PlannedRoute scheduleRoute(const GameState& state, const Colonize::GameData& gameData, int unitIndex,
                           const std::vector<SDL_Point>& path, int targetX, int targetY) {
    PlannedRoute route;
    if (path.empty()) {
        return route;
    }
    const auto& unit = *state.getUnit(unitIndex);
    route.startX = unit.x;
    route.startY = unit.y;
    route.targetX = targetX;
    route.targetY = targetY;

    const int fullTurn = MovementSystem::getMaxSubPoints(gameData, unit, state);
    int remaining = MovementSystem::getRemainingSubPoints(gameData, unit, state);
    const bool leavesShip = MovementSystem::getCarrierUnitIndex(state, gameData, unitIndex) >= 0;
    int turn = 1;
    SDL_Point from{unit.x, unit.y};
    for (const SDL_Point& to : path) {
        if (remaining <= 0) {
            ++turn;
            remaining = fullTurn;
        }
        route.steps.push_back(RouteStep{to.x, to.y, turn});
        const bool firstStepAshore =
            leavesShip && route.steps.size() == 1 && !MovementSystem::isWaterTile(state, to.x, to.y);
        remaining = firstStepAshore
            ? 0
            : std::max(0, remaining - MovementSystem::calculateMovementCost(state, gameData, unit, from.x, from.y,
                                                                            to.x, to.y));
        from = to;
    }
    return route;
}

} // namespace

PlannedRoute RoutePreview::planOrder(const GameState& state, const Colonize::GameData& gameData,
                                     int unitIndex, int targetX, int targetY) {
    const auto* unit = getMapUnit(state, unitIndex);
    if (!unit || (unit->x == targetX && unit->y == targetY)) {
        return {};
    }

    const bool isLandfall = MovementSystem::isNavalUnit(gameData, unit->type) &&
                            !MovementSystem::isWaterTile(state, targetX, targetY) &&
                            !MovementSystem::getContainedUnits(state, gameData, unitIndex).empty() &&
                            MovementSystem::canMakeLandfallAt(state, targetX, targetY, unit->owner);
    std::vector<SDL_Point> path;
    if (std::abs(static_cast<int>(unit->x) - targetX) <= 1 && std::abs(static_cast<int>(unit->y) - targetY) <= 1) {
        // A neighbouring tile is entered directly, even where a road around the corner would be cheaper.
        if (isLandfall || MovementSystem::canTraverse(state, gameData, *unit, targetX, targetY)) {
            path.push_back(SDL_Point{targetX, targetY});
        }
    } else if (isLandfall) {
        path = MovementSystem::findPathToAdjacentWater(state, gameData, *unit, targetX, targetY);
    } else {
        path = MovementSystem::findPath(state, gameData, *unit, targetX, targetY);
    }
    return scheduleRoute(state, gameData, unitIndex, path, targetX, targetY);
}

PlannedRoute RoutePreview::planCurrentOrder(const GameState& state, const Colonize::GameData& gameData,
                                            int unitIndex) {
    const auto* unit = getMapUnit(state, unitIndex);
    if (!unit || unit->order != UnitActionSystem::kOrderGoTo) {
        return {};
    }
    const int targetX = unit->getGotoX();
    const int targetY = unit->getGotoY();
    return scheduleRoute(state, gameData, unitIndex,
                         MovementSystem::findPath(state, gameData, *unit, targetX, targetY), targetX, targetY);
}

void RoutePreview::hideUnexplored(PlannedRoute& route, const GameState& state, int nation) {
    const auto unseen = std::find_if(route.steps.begin(), route.steps.end(), [&](const RouteStep& step) {
        return !FogOfWarSystem::isTileVisible(state, nation, step.x, step.y);
    });
    if (unseen != route.steps.end()) {
        route.steps.erase(unseen, route.steps.end());
        route.continuesUnseen = true;
    }
}

} // namespace Viceroy
