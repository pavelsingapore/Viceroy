#include "rendering/HdArt.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <unordered_map>
#include <vector>

namespace Viceroy::HdArt {

namespace {

struct Level {
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
};

struct Replacement {
    int originalWidth = 0;
    int originalHeight = 0;
    std::vector<Level> levels; // largest first, each half the size of the one before
};

std::unordered_map<SDL_Texture*, Replacement>& registry() {
    static std::unordered_map<SDL_Texture*, Replacement> instance;
    return instance;
}

std::string stem(const std::string& filename) {
    return std::filesystem::path(filename).stem().string();
}

std::optional<SDLUtil::RgbaImage> loadIfPresent(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return std::nullopt;
    }
    auto image = SDLUtil::loadPng(path.string());
    if (!image) {
        std::cerr << "HdArt: could not read " << path.string() << ", using the original art\n";
    }
    return image;
}

} // namespace

SDL_Texture* createTexture(SDL_Renderer* renderer, const SDLUtil::RgbaImage& image) {
    if (!renderer || image.empty()) {
        return nullptr;
    }
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                             image.width, image.height);
    if (!texture) {
        std::cerr << "HdArt: could not create a " << image.width << "x" << image.height
                  << " texture: " << SDL_GetError() << "\n";
        return nullptr;
    }
    SDL_UpdateTexture(texture, nullptr, image.pixels.data(), image.width * 4);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(2, 0, 12)
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
#endif
    return texture;
}

int maxUsefulScale(SDL_Renderer* renderer) {
    int height = 0;
    SDL_Window* window = renderer ? SDL_RenderGetWindow(renderer) : nullptr;
    SDL_DisplayMode mode{};
    if (window && SDL_GetDesktopDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(window)), &mode) == 0) {
        height = mode.h;
    }
    return std::clamp((height + 199) / 200, 6, 12);
}

void attach(SDL_Renderer* renderer, SDL_Texture* texture, const SDLUtil::RgbaImage& image) {
    if (!renderer || !texture || image.empty()) {
        return;
    }
    detach(texture);

    Replacement replacement;
    if (SDL_QueryTexture(texture, nullptr, nullptr, &replacement.originalWidth, &replacement.originalHeight) != 0) {
        return;
    }
    const int scale = maxUsefulScale(renderer);
    int width = std::min(image.width, replacement.originalWidth * scale);
    int height = std::min(image.height, replacement.originalHeight * scale);
    SDL_RendererInfo info{};
    if (SDL_GetRendererInfo(renderer, &info) == 0) {
        if (info.max_texture_width > 0) width = std::min(width, info.max_texture_width);
        if (info.max_texture_height > 0) height = std::min(height, info.max_texture_height);
    }

    SDLUtil::RgbaImage current = SDLUtil::resizeImage(image, width, height);
    while (true) {
        SDL_Texture* level = createTexture(renderer, current);
        if (level) {
            replacement.levels.push_back(Level{level, current.width, current.height});
        }
        if (current.width <= replacement.originalWidth || current.height <= replacement.originalHeight) {
            break;
        }
        current = SDLUtil::resizeImage(current, std::max(1, current.width / 2), std::max(1, current.height / 2));
    }
    if (!replacement.levels.empty()) {
        registry()[texture] = std::move(replacement);
    }
}

void detach(SDL_Texture* texture) {
    auto it = registry().find(texture);
    if (it == registry().end()) {
        return;
    }
    for (const Level& level : it->second.levels) {
        SDL_DestroyTexture(level.texture);
    }
    registry().erase(it);
}

bool isAttached(SDL_Texture* texture) {
    return registry().contains(texture);
}

int renderCopy(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_Rect* dst) {
    const auto it = registry().find(texture);
    if (it == registry().end()) {
        return SDL_RenderCopy(renderer, texture, src, dst);
    }

    const Replacement& replacement = it->second;
    const SDL_Rect whole{0, 0, replacement.originalWidth, replacement.originalHeight};
    const SDL_Rect& from = src ? *src : whole;
    if (from.w <= 0 || from.h <= 0) {
        return 0;
    }
    int targetWidth = 0;
    if (dst) {
        targetWidth = dst->w;
    } else {
        SDL_Rect viewport{};
        SDL_RenderGetViewport(renderer, &viewport);
        targetWidth = viewport.w;
    }

    // Smallest stored size that still has a texel for (nearly) every screen pixel.
    const double wanted = 0.9 * static_cast<double>(targetWidth) * replacement.originalWidth / from.w;
    const Level* level = &replacement.levels.front();
    for (const Level& candidate : replacement.levels) {
        if (candidate.width < wanted) {
            break;
        }
        level = &candidate;
    }

    Uint8 r = 255, g = 255, b = 255, a = 255;
    SDL_BlendMode blend = SDL_BLENDMODE_BLEND;
    SDL_GetTextureColorMod(texture, &r, &g, &b);
    SDL_GetTextureAlphaMod(texture, &a);
    SDL_GetTextureBlendMode(texture, &blend);
    SDL_SetTextureColorMod(level->texture, r, g, b);
    SDL_SetTextureAlphaMod(level->texture, a);
    // Originals without transparency may be drawn unblended, but painted edges need blending.
    SDL_SetTextureBlendMode(level->texture, blend == SDL_BLENDMODE_NONE ? SDL_BLENDMODE_BLEND : blend);

    if (!src) {
        return SDL_RenderCopy(renderer, level->texture, nullptr, dst);
    }
    const double scaleX = static_cast<double>(level->width) / replacement.originalWidth;
    const double scaleY = static_cast<double>(level->height) / replacement.originalHeight;
    const int x1 = static_cast<int>(std::lround(from.x * scaleX));
    const int y1 = static_cast<int>(std::lround(from.y * scaleY));
    const int x2 = static_cast<int>(std::lround((from.x + from.w) * scaleX));
    const int y2 = static_cast<int>(std::lround((from.y + from.h) * scaleY));
    const SDL_Rect scaled{x1, y1, std::max(1, x2 - x1), std::max(1, y2 - y1)};
    return SDL_RenderCopy(renderer, level->texture, &scaled, dst);
}

std::optional<SDLUtil::RgbaImage> loadPicture(const std::string& root, const std::string& pictureFile) {
    if (root.empty()) return std::nullopt;
    return loadIfPresent(std::filesystem::path(root) / "pictures" / (stem(pictureFile) + ".png"));
}

std::optional<SDLUtil::RgbaImage> loadSprite(const std::string& root, const std::string& sheetFile, size_t index,
                                             const std::string& suffix) {
    if (root.empty()) return std::nullopt;
    std::string number = std::to_string(index);
    number.insert(0, number.size() < 3 ? 3 - number.size() : 0, '0');
    return loadIfPresent(std::filesystem::path(root) / "sprites" / stem(sheetFile) / (number + suffix + ".png"));
}

std::optional<SDLUtil::RgbaImage> loadMapArt(const std::string& root, const std::string& name, int variant) {
    if (root.empty()) return std::nullopt;
    return loadIfPresent(std::filesystem::path(root) / "map" / (name + "_" + std::to_string(variant) + ".png"));
}

} // namespace Viceroy::HdArt
