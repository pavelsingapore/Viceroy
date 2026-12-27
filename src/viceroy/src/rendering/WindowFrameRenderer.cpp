#include "rendering/WindowFrameRenderer.h"
#include "rendering/RenderUtils.h"
#include "rendering/SmoothText.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Viceroy {

void WindowFrameRenderer::drawDialogFrame(SDL_Renderer* renderer,
                                          int x, int y, int width, int height,
                                          float scaleX, float /*scaleY*/,
                                          const FrameColors& colors) {
    if (!renderer) return;

    int p1 = std::max(1, static_cast<int>(scaleX * 1.0f));
    int p2 = std::max(1, static_cast<int>(scaleX * 2.0f));
    int p3 = std::max(1, static_cast<int>(scaleX * 3.0f));

    // Layer 1: Black outline (outermost, 1 native pixel)
    // The soft shadow sets a popup off from the map, so the line around it is brown there.
    drawStrokedRect(renderer, SmoothText::isActive() ? colors.border : colors.outer, p1, x, y, width, height);

    // Layer 2: Brown border (1 native pixel inward)
    drawStrokedRect(renderer, colors.border, p1, x + p1, y + p1, width - p2, height - p2);

    // Layer 3: Inner bevel (1 native pixel inward from brown)
    // Top: light brown
    drawFilledRect(renderer, colors.highlight, x + p2, y + p2, width - 2 * p2, p1);
    // Right: light brown
    drawFilledRect(renderer, colors.highlight, x + width - p3, y + p2, p1, height - 2 * p2);

    // Left: dark brown (start 1 pixel below top-left corner to keep it light)
    drawFilledRect(renderer, colors.shadow, x + p2, y + p3, p1, height - p3 - p2);
    // Bottom: dark brown
    drawFilledRect(renderer, colors.shadow, x + p2, y + height - p3, width - 2 * p2, p1);
}

void WindowFrameRenderer::drawDropShadow(SDL_Renderer* renderer,
                                        const SDL_Rect& rect,
                                        int offsetX, int offsetY,
                                        uint8_t alpha) {
    if (!renderer) return;
    SDL_Rect shadowRect{rect.x + offsetX, rect.y + offsetY, rect.w, rect.h};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);
    SDL_RenderFillRect(renderer, &shadowRect);
}

void WindowFrameRenderer::drawPopupShadow(SDL_Renderer* renderer, const SDL_Rect& rect, float scale) {
    if (!renderer || rect.w <= 0 || rect.h <= 0) return;
    if (!SmoothText::isActive()) {
        const int offset = std::max(2, static_cast<int>(std::lround(3.0f * scale)));
        drawDropShadow(renderer, rect, offset, offset, 255);
        return;
    }

    // A blurred rectangle is the product of one falloff across and one down, so a mesh of a few
    // steps along each edge draws it without a texture.
    constexpr int kSteps = 12;
    constexpr int kPoints = 2 * (kSteps + 1);
    constexpr float kStrength = 0.85f * 255.0f;
    const float reach = 9.0f * scale;
    const float left = static_cast<float>(rect.x);
    const float top = static_cast<float>(rect.y) + 2.5f * scale;

    struct Falloff {
        std::array<float, kPoints> position;
        std::array<float, kPoints> weight;
    };
    const auto falloff = [&](float start, float length) {
        Falloff result{};
        const float inner = std::min(reach, length * 0.5f);
        for (int i = 0; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / kSteps;
            const float weight = t * t * (3.0f - 2.0f * t);
            const float distance = -reach + t * (reach + inner);
            result.position[i] = start + distance;
            result.position[kPoints - 1 - i] = start + length - distance;
            result.weight[i] = weight;
            result.weight[kPoints - 1 - i] = weight;
        }
        return result;
    };
    const Falloff across = falloff(left, static_cast<float>(rect.w));
    const Falloff down = falloff(top, static_cast<float>(rect.h));

    std::array<SDL_Vertex, kPoints * kPoints> vertices{};
    std::array<int, (kPoints - 1) * (kPoints - 1) * 6> indices{};
    size_t next = 0;
    for (int y = 0; y < kPoints; ++y) {
        for (int x = 0; x < kPoints; ++x) {
            const int at = y * kPoints + x;
            const float alpha = kStrength * across.weight[x] * down.weight[y];
            vertices[at].position = SDL_FPoint{across.position[x], down.position[y]};
            vertices[at].color = SDL_Color{0, 0, 0, static_cast<Uint8>(std::lround(alpha))};
            if (x + 1 < kPoints && y + 1 < kPoints) {
                for (const int corner : {at, at + 1, at + kPoints, at + 1, at + kPoints + 1, at + kPoints}) {
                    indices[next++] = corner;
                }
            }
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(),
                       static_cast<int>(indices.size()));
}

void WindowFrameRenderer::drawBevelBox(SDL_Renderer* renderer,
                                      const SDL_Rect& rect,
                                      SDL_Color highlightCol,
                                      SDL_Color shadowCol,
                                      SDL_Color fillCol,
                                      int bevelWidth) {
    if (!renderer) return;

    // Fill interior
    SDL_SetRenderDrawColor(renderer, fillCol.r, fillCol.g, fillCol.b, fillCol.a);
    SDL_RenderFillRect(renderer, &rect);

    // Top & left edges (highlight)
    SDL_SetRenderDrawColor(renderer, highlightCol.r, highlightCol.g, highlightCol.b, highlightCol.a);
    SDL_Rect topEdge{rect.x, rect.y, rect.w, bevelWidth};
    SDL_Rect leftEdge{rect.x, rect.y, bevelWidth, rect.h};
    SDL_RenderFillRect(renderer, &topEdge);
    SDL_RenderFillRect(renderer, &leftEdge);

    // Bottom & right edges (shadow)
    SDL_SetRenderDrawColor(renderer, shadowCol.r, shadowCol.g, shadowCol.b, shadowCol.a);
    SDL_Rect bottomEdge{rect.x, rect.y + rect.h - bevelWidth, rect.w, bevelWidth};
    SDL_Rect rightEdge{rect.x + rect.w - bevelWidth, rect.y, bevelWidth, rect.h};
    SDL_RenderFillRect(renderer, &bottomEdge);
    SDL_RenderFillRect(renderer, &rightEdge);
}

} // namespace Viceroy
