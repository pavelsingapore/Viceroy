#include "rendering/RouteRenderer.h"

#include "FontManager.h"
#include "PaletteConstants.h"
#include "Screen.h"
#include "rendering/EntityRenderer.h"
#include "rendering/HdArt.h"
#include "rendering/RenderUtils.h"
#include "rendering/SmoothText.h"

#include <algorithm>
#include <cmath>

namespace Viceroy {

namespace {

constexpr int kMaxCachedCircles = 64; // Sizes pile up while the player zooms smoothly

SDL_Color turnColor(const Screen& screen, int turn) {
    return screen.getColor(turn <= 1 ? PaletteIndex::White : PaletteIndex::StockYellow);
}

SDL_FPoint tileCenter(const RouteRenderer::MapGeometry& map, int x, int y) {
    return SDL_FPoint{map.originX + (static_cast<float>(x) + 0.5f) * map.tileWidth,
                      map.originY + (static_cast<float>(y) + 0.5f) * map.tileHeight};
}

/** One line of text as an image: smooth letters, or the pixel font enlarged. */
SDLUtil::RgbaImage renderTextImage(const Colonize::Font& font, const std::string& text, SDL_Color color, float scale) {
    if (auto smooth = SmoothText::render(font, text, SmoothText::Colors{color, {}, {}}, scale, scale)) {
        return std::move(smooth->image);
    }
    Colonize::TextRenderOptions options;
    options.textColor = Colonize::RGBA{color.r, color.g, color.b, 255};
    options.highlightColor = Colonize::RGBA{0, 0, 0, 0};
    options.shadowColor = Colonize::RGBA{0, 0, 0, 0};
    const auto rendered = font.renderText(text, options);
    SDLUtil::RgbaImage image;
    if (rendered.width <= 0 || rendered.height <= 0) {
        return image;
    }
    image.width = rendered.width;
    image.height = rendered.height;
    image.pixels.reserve(rendered.pixels.size() * 4);
    for (const auto& pixel : rendered.pixels) {
        image.pixels.insert(image.pixels.end(), {pixel.r, pixel.g, pixel.b, pixel.a});
    }
    return SDLUtil::resizeImageNearest(image, std::max(1, static_cast<int>(std::lround(image.width * scale))),
                                       std::max(1, static_cast<int>(std::lround(image.height * scale))));
}

/** The part of the image that has ink, so a digit can be centered by what is seen of it. */
SDL_Rect inkBounds(const SDLUtil::RgbaImage& image) {
    int minX = image.width, minY = image.height, maxX = -1, maxY = -1;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (image.at(x, y)[3] > 64) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    }
    return (maxX < 0) ? SDL_Rect{0, 0, image.width, image.height}
                      : SDL_Rect{minX, minY, maxX - minX + 1, maxY - minY + 1};
}

} // namespace

RouteRenderer::~RouteRenderer() {
    clearCache();
}

void RouteRenderer::clearCache() {
    for (auto& [key, texture] : _circles) {
        SDL_DestroyTexture(texture);
    }
    _circles.clear();
}

void RouteRenderer::drawCircle(SDL_Renderer* renderer, float centerX, float centerY, int diameter,
                               SDL_Color color) {
    if (diameter <= 0) {
        return;
    }
    auto it = _circles.find(diameter);
    if (it == _circles.end()) {
        if (_circles.size() >= kMaxCachedCircles) {
            clearCache();
        }
        SDLUtil::RgbaImage image;
        image.width = diameter;
        image.height = diameter;
        image.pixels.assign(static_cast<size_t>(diameter) * static_cast<size_t>(diameter) * 4, 255);
        const float radius = static_cast<float>(diameter) * 0.5f;
        for (int y = 0; y < diameter; ++y) {
            for (int x = 0; x < diameter; ++x) {
                const float distance = std::hypot(static_cast<float>(x) + 0.5f - radius,
                                                  static_cast<float>(y) + 0.5f - radius);
                const float coverage = std::clamp(radius - distance, 0.0f, 1.0f);
                image.at(x, y)[3] = static_cast<uint8_t>(std::lround(coverage * 255.0f));
            }
        }
        SDL_Texture* texture = HdArt::createTexture(renderer, image);
        if (!texture) {
            return;
        }
        it = _circles.emplace(diameter, texture).first;
    }
    SDL_SetTextureColorMod(it->second, color.r, color.g, color.b);
    const float radius = static_cast<float>(diameter) * 0.5f;
    const SDL_Rect target{static_cast<int>(std::lround(centerX - radius)),
                          static_cast<int>(std::lround(centerY - radius)), diameter, diameter};
    SDL_RenderCopy(renderer, it->second, nullptr, &target);
}

void RouteRenderer::drawBadge(SDL_Renderer* renderer, const Screen& screen, float centerX, float centerY,
                              float pixel, const std::string& text, SDL_Color color) {
    const auto fontManager = screen.getFontManager();
    const Colonize::Font* font = fontManager ? fontManager->getFont(FontType::BookTiny) : nullptr;
    if (!font && fontManager) {
        font = fontManager->getTinyFont();
    }
    if (!font) {
        return;
    }
    const SDL_Color black = screen.getColor(PaletteIndex::Black);
    const auto image = renderTextImage(*font, text, black, pixel);
    const SDL_Rect ink = image.empty() ? SDL_Rect{0, 0, 0, 0} : inkBounds(image);

    // The size of a unit badge; only a number of two digits makes it wider.
    const auto scaled = [pixel](float size) { return std::max(1, static_cast<int>(std::lround(size * pixel))); };
    const int border = scaled(1.0f);
    const int width = std::max(scaled(EntityRenderer::kBadgeWidth), text.size() > 1 ? ink.w + 2 * border + scaled(1.0f) : 0);
    const int height = scaled(EntityRenderer::kBadgeHeight);
    const SDL_Rect rect{static_cast<int>(std::lround(centerX - static_cast<float>(width) * 0.5f)),
                        static_cast<int>(std::lround(centerY - static_cast<float>(height) * 0.5f)), width, height};
    EntityRenderer::drawBadge(renderer, rect, border, border, color, black);
    if (image.empty()) {
        return;
    }
    if (SDL_Texture* texture = HdArt::createTexture(renderer, image)) {
        const SDL_Rect target{rect.x + (rect.w - ink.w) / 2 - ink.x, rect.y + (rect.h - ink.h) / 2 - ink.y,
                              image.width, image.height};
        SDL_RenderCopy(renderer, texture, nullptr, &target);
        SDL_DestroyTexture(texture);
    }
}

void RouteRenderer::drawLine(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route,
                             const MapGeometry& map) {
    if (route.empty()) {
        return;
    }
    const float tile = std::min(map.tileWidth, map.tileHeight);
    const int dot = std::max(2, static_cast<int>(std::lround(tile * 0.13f)));
    const int border = std::max(1, static_cast<int>(std::lround(tile * 0.035f)));

    std::vector<RouteStep> points = route.steps;
    if (!points.empty() && !route.continuesUnseen &&
        (points.back().x != route.targetX || points.back().y != route.targetY)) {
        points.push_back(RouteStep{route.targetX, route.targetY, points.back().turn}); // Passengers going ashore
    }

    // Outlines first, so that no dot is cut by the outline of the next one.
    for (const bool outline : {true, false}) {
        SDL_FPoint from = tileCenter(map, route.startX, route.startY);
        for (size_t i = 0; i < points.size(); ++i) {
            const SDL_FPoint to = tileCenter(map, points[i].x, points[i].y);
            // The dots keep one distance on straight and diagonal steps. The first ones would lie under the unit.
            const float length = std::hypot(to.x - from.x, to.y - from.y);
            const int count = std::max(2, static_cast<int>(std::lround(length / (tile * 0.25f))));
            for (int d = (i == 0) ? count / 2 : 0; d < count; ++d) {
                const float t = static_cast<float>(d + 1) / static_cast<float>(count);
                drawCircle(renderer, from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
                           outline ? dot + 2 * border : dot,
                           outline ? screen.getColor(PaletteIndex::Black) : turnColor(screen, points[i].turn));
            }
            from = to;
        }
    }
}

void RouteRenderer::drawMarks(SDL_Renderer* renderer, const Screen& screen, const PlannedRoute& route,
                              const MapGeometry& map) {
    if (route.empty()) {
        return;
    }
    const float pixel = std::min(map.tileWidth, map.tileHeight) / 16.0f; // One pixel of the original on the map
    for (size_t i = 0; i + 1 < route.steps.size(); ++i) {
        const auto& step = route.steps[i];
        if (route.steps[i + 1].turn != step.turn) {
            const SDL_FPoint center = tileCenter(map, step.x, step.y);
            drawBadge(renderer, screen, center.x, center.y, pixel, std::to_string(step.turn),
                      turnColor(screen, step.turn));
        }
    }

    const int lastTurn = route.steps.empty() ? 1 : route.steps.back().turn;
    const SDL_Color color = turnColor(screen, route.continuesUnseen ? 2 : lastTurn);

    // Like the selection frame of the map, around the target tile, in the color of its number
    const auto edge = [](float origin, float size, int tile) {
        return static_cast<int>(std::lround(origin + size * static_cast<float>(tile)));
    };
    const int left = edge(map.originX, map.tileWidth, route.targetX);
    const int top = edge(map.originY, map.tileHeight, route.targetY);
    const SDL_Rect frame{left, top, edge(map.originX, map.tileWidth, route.targetX + 1) - left,
                         edge(map.originY, map.tileHeight, route.targetY + 1) - top};
    drawStrokedRect(renderer, color, std::max(1, static_cast<int>(std::lround(map.uiScale))), frame);

    // In the upper right corner of the tile, where ships have their badge
    drawBadge(renderer, screen, static_cast<float>(frame.x + frame.w) - pixel * static_cast<float>(EntityRenderer::kBadgeWidth) * 0.5f,
              static_cast<float>(frame.y) + pixel * static_cast<float>(EntityRenderer::kBadgeHeight) * 0.5f, pixel,
              route.continuesUnseen ? "?" : std::to_string(lastTurn), color);
}

} // namespace Viceroy
