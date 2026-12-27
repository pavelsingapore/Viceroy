#include "colonize/GameData.h"
#include "colonize/Map.h"
#include "colonize/SaveGame.h"
#include "game/FogOfWarSystem.h"
#include "game/GameState.h"
#include "game/MovementSystem.h"
#include "game/RoutePreview.h"
#include "game/UnitActionSystem.h"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>

#include "TestFixturePaths.h"

using namespace Viceroy;

namespace {

constexpr int kFirstSeaColumn = 40;

/** Plains with hills, forest and mountains strewn in, and an ocean in the east. */
std::unique_ptr<GameState> createMixedState(unsigned seed, bool rough) {
    auto state = GameState::createNewGame(Colonize::Difficulty::Conquistador, Colonize::Nation::English, "Tester");
    std::mt19937 random(seed);
    for (int y = 0; y < Colonize::MAP_HEIGHT; ++y) {
        for (int x = 0; x < Colonize::MAP_WIDTH; ++x) {
            Colonize::MapTile terrain{};
            terrain.full = 2;
            if (x >= kFirstSeaColumn) {
                terrain.full = static_cast<uint8_t>(Colonize::TerrainFeature::Sea | 1);
            } else if (rough) {
                static constexpr uint8_t kFeatures[] = {0, 0, 0, Colonize::TerrainFeature::LightForest, 0x20, 0x80};
                terrain.full = static_cast<uint8_t>(2 | kFeatures[random() % 6]);
            }
            state->setTile(0, x, y, terrain);
            state->setTile(1, x, y, Colonize::MapTile{});
            Colonize::MapTile continent{};
            continent.full = (x < kFirstSeaColumn) ? 1 : 0;
            state->setTile(2, x, y, continent);
        }
    }
    while (!state->getUnits().empty() && state->getUnits().back().type != 0xFF) {
        state->removeUnit(static_cast<int>(state->getUnits().size()) - 1);
    }
    return state;
}

int addUnit(GameState& state, Colonize::UnitType type, int x, int y) {
    Colonize::UnitData unit{};
    unit.owner = static_cast<uint8_t>(std::max(0, state.getHumanPlayerIndex()));
    unit.type = static_cast<uint8_t>(type);
    unit.x = static_cast<uint8_t>(x);
    unit.y = static_cast<uint8_t>(y);
    state.addUnit(unit);
    return static_cast<int>(state.getUnits().size()) - 1;
}

/** Walk the route with the real movement code and compare the turn in which each tile is reached. */
void assertRouteIsWhatHappens(GameState& state, const Colonize::GameData& gameData, int unitIndex,
                              const PlannedRoute& route) {
    int turn = 1;
    for (const auto& step : route.steps) {
        if (!MovementSystem::hasMovesRemaining(gameData, *state.getUnit(unitIndex), state)) {
            ++turn;
            state.getUnit(unitIndex)->moves = 0;
        }
        assert(turn == step.turn);
        MovementSystem::executeMove(state, gameData, unitIndex, step.x, step.y);
        assert(state.getUnit(unitIndex)->x == step.x && state.getUnit(unitIndex)->y == step.y);
    }
}

void testTurnsMatchMovement(const Colonize::GameData& gameData) {
    std::cout << "Testing that the preview reaches every tile in the turn the unit does...\n";
    for (unsigned seed = 1; seed <= 20; ++seed) {
        for (const auto type : {Colonize::UnitType::Colonist, Colonize::UnitType::Scout}) {
            auto state = createMixedState(seed, true);
            const int unit = addUnit(*state, type, 5, 20);
            state->getUnit(unit)->moves = static_cast<uint8_t>(seed % 4); // Some of the turn may be spent already
            const auto route = RoutePreview::planOrder(*state, gameData, unit, 30, 10 + static_cast<int>(seed));
            assert(!route.empty() && !route.continuesUnseen);
            assert(route.steps.back().x == 30 && route.steps.back().turn > 1);
            assertRouteIsWhatHappens(*state, gameData, unit, route);
        }
    }
}

void testShipsAndPassengers(const Colonize::GameData& gameData) {
    std::cout << "Testing ships, landing and going aboard...\n";
    auto state = createMixedState(1, false);
    const int ship = addUnit(*state, Colonize::UnitType::Caravel, 50, 20);

    auto route = RoutePreview::planOrder(*state, gameData, ship, 42, 20);
    assert(route.steps.size() == 8);
    for (const auto& step : route.steps) {
        assert(step.y == 20); // As the crow flies, without a detour of the same length
    }
    assertRouteIsWhatHappens(*state, gameData, ship, route);

    // An empty ship cannot be sent ashore; with a passenger it stops on the water next to the target.
    assert(RoutePreview::planOrder(*state, gameData, ship, 39, 30).empty());
    const int colonist = addUnit(*state, Colonize::UnitType::Colonist, 42, 20);
    MovementSystem::boardUnitOntoShip(*state, gameData, colonist, ship);
    route = RoutePreview::planOrder(*state, gameData, ship, 39, 30);
    assert(!route.empty() && route.targetX == 39 && route.targetY == 30);
    assert(MovementSystem::isWaterTile(*state, route.steps.back().x, route.steps.back().y));
    assert(std::abs(route.steps.back().x - 39) <= 1 && std::abs(route.steps.back().y - 30) <= 1);

    // Going ashore takes the whole turn.
    state->getUnit(ship)->x = kFirstSeaColumn;
    state->getUnit(colonist)->x = kFirstSeaColumn;
    state->getUnit(colonist)->moves = 0;
    route = RoutePreview::planOrder(*state, gameData, colonist, 37, 20);
    assert(route.steps.size() == 3 && route.steps[0].turn == 1 && route.steps[1].turn == 2);
    assertRouteIsWhatHappens(*state, gameData, colonist, route);
}

void testRefusedAndRunningOrders(const Colonize::GameData& gameData) {
    std::cout << "Testing refused orders, neighbouring tiles and running orders...\n";
    auto state = createMixedState(1, false);
    const int unit = addUnit(*state, Colonize::UnitType::Colonist, 10, 10);
    assert(RoutePreview::planOrder(*state, gameData, unit, 10, 10).empty());
    assert(RoutePreview::planOrder(*state, gameData, unit, 45, 10).empty()); // The sea
    assert(RoutePreview::planOrder(*state, gameData, unit, -1, 10).empty());
    assert(RoutePreview::planOrder(*state, gameData, 999, 12, 10).empty());
    assert(RoutePreview::planOrder(*state, gameData, unit, 11, 11).steps.size() == 1);

    assert(RoutePreview::planCurrentOrder(*state, gameData, unit).empty());
    state->getUnit(unit)->order = UnitActionSystem::kOrderGoTo;
    state->getUnit(unit)->setGotoTarget(14, 10);
    const auto route = RoutePreview::planCurrentOrder(*state, gameData, unit);
    assert(route.steps.size() == 4 && route.steps.back().turn == 4);
}

void testUnexploredPart(const Colonize::GameData& gameData) {
    std::cout << "Testing that unexplored land gives nothing away...\n";
    auto state = createMixedState(1, false);
    const int nation = std::max(0, state->getHumanPlayerIndex());
    for (int y = 0; y < Colonize::MAP_HEIGHT; ++y) {
        for (int x = 0; x < Colonize::MAP_WIDTH; ++x) {
            state->setTile(3, x, y, Colonize::MapTile{});
        }
    }
    for (int x = 0; x <= 13; ++x) {
        FogOfWarSystem::revealTile(*state, nation, x, 10);
    }
    const int unit = addUnit(*state, Colonize::UnitType::Colonist, 10, 10);
    auto route = RoutePreview::planOrder(*state, gameData, unit, 13, 10);
    RoutePreview::hideUnexplored(route, *state, nation);
    assert(route.steps.size() == 3 && !route.continuesUnseen);

    route = RoutePreview::planOrder(*state, gameData, unit, 20, 10);
    RoutePreview::hideUnexplored(route, *state, nation);
    assert(route.steps.size() == 3 && route.continuesUnseen && !route.empty());
}

void measureLongRoute(const Colonize::GameData& gameData) {
    auto state = createMixedState(3, true);
    const int unit = addUnit(*state, Colonize::UnitType::Scout, 2, 2);
    const auto start = std::chrono::steady_clock::now();
    const auto route = RoutePreview::planOrder(*state, gameData, unit, kFirstSeaColumn - 1, Colonize::MAP_HEIGHT - 3);
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
    assert(!route.empty());
    std::cout << "  A route across the whole map took " << elapsed.count() << " ms\n";
}

} // namespace

int main() {
    Colonize::GameData gameData;
    const bool loaded = gameData.load(ViceroyTest::getAssetsDirString());
    assert(loaded && "Failed to load assets");
    testTurnsMatchMovement(gameData);
    testShipsAndPassengers(gameData);
    testRefusedAndRunningOrders(gameData);
    testUnexploredPart(gameData);
    measureLongRoute(gameData);
    std::cout << "All route preview tests passed!\n";
    return 0;
}
