#pragma once

#include "game/RoutePreview.h"

#include <SDL2/SDL.h>

#include <map>
#include <string>
#include <utility>

namespace Viceroy {

class Screen;

/** Draws a planned route on the map: a dotted line, a numbered mark where each turn ends, a ring at the target. */
class RouteRenderer {
public:
    /** Where map tile (0, 0) falls on the screen and how large tiles are, in screen pixels. */
    struct MapGeometry {
        float originX = 0.0f;
        float originY = 0.0f;
        float tileWidth = 16.0f;
        float tileHeight = 16.0f;
        float uiScale = 1.0f; // The marks with numbers keep one size at every zoom level
    };

    RouteRenderer() = default;
    ~RouteRenderer();
    RouteRenderer(const RouteRenderer&) = delete;
    RouteRenderer& operator=(const RouteRenderer&) = delete;

    /** The dotted line. Goes below the units. */
    void drawLine(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route, const MapGeometry& map);

    /** The ring and the numbers. Go above the units. */
    void drawMarks(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route, const MapGeometry& map);

    void clearCache();

private:
    // `thickness` 0 fills the circle, otherwise it is a ring. Sizes in screen pixels.
    void drawCircle(SDL_Renderer* renderer, float centerX, float centerY, int diameter, int thickness,
                    SDL_Color color);
    void drawBadge(SDL_Renderer* renderer, const Screen& screen, float centerX, float centerY, float uiScale,
                   const std::string& text, SDL_Color color);

    std::map<std::pair<int, int>, SDL_Texture*> _circles; // By diameter and thickness, drawn in white
};

} // namespace Viceroy
