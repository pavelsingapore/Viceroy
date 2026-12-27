#pragma once

#include "ImageUtils.h"

#include <SDL2/SDL.h>
#include <vector>

namespace Viceroy {

class GameState;
class Screen;

/**
 * The map drawn small, one original pixel per tile. Shared by the mini-map and the save browser.
 */
namespace MapOverview {

/** Something that stands on the ground, in tiles of the drawn part of the map. */
struct Mark {
    int x = 0;
    int y = 0;
    SDL_Color color{};
    bool operator==(const Mark& other) const {
        return x == other.x && y == other.y && color.r == other.color.r && color.g == other.color.g &&
               color.b == other.color.b;
    }
};

/** Color of the ground on a tile, black outside of the map. */
SDL_Color getTerrainColor(const Screen& screen, const GameState& gameState, int tileX, int tileY);

/** Color of a European nation (0 England, 1 France, 2 Spain, 3 Netherlands). */
SDL_Color getNationColor(const Screen& screen, int nation);

/** Smooth ground with round marks, a little larger than their tile. `ground` has one pixel per tile. */
SDLUtil::RgbaImage smoothWithMarks(const SDLUtil::RgbaImage& ground, const std::vector<Mark>& marks);

/**
 * The whole map as the human player knows it, with all colonies on it.
 * `smooth` goes with replacement art; without it every tile stays a square.
 */
SDL_Texture* createTexture(SDL_Renderer* renderer, const Screen& screen, const GameState& gameState, bool smooth);

/** The part of the map that the human player knows, with some room around it. In tiles. */
SDL_Rect getKnownArea(const GameState& gameState);

} // namespace MapOverview
} // namespace Viceroy
