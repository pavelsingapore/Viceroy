#pragma once

#include "game/RoutePreview.h"

#include <SDL2/SDL.h>

#include <map>
#include <string>

namespace Viceroy {

class Screen;

/** Draws a planned route on the map: a dotted line, a numbered badge where each turn ends, the selection frame at the target. */
class RouteRenderer {
public:
    /** Where map tile (0, 0) falls on the screen and how large tiles are, in screen pixels. */
    struct MapGeometry {
        float originX = 0.0f;
        float originY = 0.0f;
        float tileWidth = 16.0f;
        float tileHeight = 16.0f;
        float uiScale = 1.0f; // Thickness of the selection frame
    };

    RouteRenderer() = default;
    ~RouteRenderer();
    RouteRenderer(const RouteRenderer&) = delete;
    RouteRenderer& operator=(const RouteRenderer&) = delete;

    /** The dotted line. Goes below the units. */
    void drawLine(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route, const MapGeometry& map);

    /** The frame and the numbers. Go above the units. */
    void drawMarks(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route, const MapGeometry& map);

    void clearCache();

private:
    // A filled dot. Sizes in screen pixels.
    void drawCircle(SDL_Renderer* renderer, float centerX, float centerY, int diameter, SDL_Color color);
    // Like the badge of a unit. `pixel` is the size of one original pixel on the map.
    void drawBadge(SDL_Renderer* renderer, const Screen& screen, float centerX, float centerY, float pixel,
                   const std::string& text, SDL_Color color);

    std::map<int, SDL_Texture*> _circles; // By diameter, drawn in white
};

} // namespace Viceroy
