#include "rendering/HdArt.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <unordered_map>
#include <vector>

#include "colonize/PhysSprites.h"

namespace Viceroy::HdArt {

namespace {

constexpr size_t kFishSprite = 96;

struct Level {
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
};

struct Replacement {
    int originalWidth = 0;
    int originalHeight = 0;
    GroundShadow shadow; // without its pixels once the texture exists
    SDL_Texture* shadowTexture = nullptr;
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
    // Sprites at 16 times the original can have a margin around the original frame, which needs its share too.
    int width = std::min(image.width, std::max(replacement.originalWidth, image.width / 16) * scale);
    int height = std::min(image.height, std::max(replacement.originalHeight, image.height / 16) * scale);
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
    if (it->second.shadowTexture) SDL_DestroyTexture(it->second.shadowTexture);
    registry().erase(it);
}

namespace {

/** Resource icons are shown a little smaller than their art, around the middle of the tile. */
SDLUtil::RgbaImage shrink(const SDLUtil::RgbaImage& image) {
    constexpr float kResourceScale = 0.9f;
    const auto scaled = [](int length) {
        return std::max(1, static_cast<int>(std::lround(kResourceScale * static_cast<float>(length))));
    };
    const auto small = SDLUtil::resizeImage(image, scaled(image.width), scaled(image.height));
    SDLUtil::RgbaImage out = image;
    std::fill(out.pixels.begin(), out.pixels.end(), uint8_t{0});
    const int left = (image.width - small.width) / 2;
    const int top = (image.height - small.height) / 2;
    for (int y = 0; y < small.height; ++y) {
        std::copy_n(small.at(0, y), static_cast<size_t>(small.width) * 4, out.at(left, top + y));
    }
    return out;
}

/** Resources lie on forests and fields of their own color; a thin black line keeps them apart. */
SDLUtil::RgbaImage withOutline(const SDLUtil::RgbaImage& image) {
    const float radius = 0.021f * static_cast<float>(image.width); // about one screen pixel at normal zoom
    const int reach = static_cast<int>(std::ceil(radius));
    // Make room for the line inside the frame.
    const auto small = SDLUtil::resizeImage(image, std::max(1, image.width - 2 * reach), std::max(1, image.height - 2 * reach));
    const auto alphaAt = [&](int x, int y) {
        x -= reach;
        y -= reach;
        return x < 0 || y < 0 || x >= small.width || y >= small.height ? 0 : static_cast<int>(small.at(x, y)[3]);
    };
    SDLUtil::RgbaImage out = image;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            float line = 0.0f;
            for (int dy = -reach; dy <= reach; ++dy) {
                for (int dx = -reach; dx <= reach; ++dx) {
                    const float cover = std::clamp(radius + 0.5f - std::hypot(static_cast<float>(dx), static_cast<float>(dy)), 0.0f, 1.0f);
                    if (cover > 0.0f) line = std::max(line, cover * static_cast<float>(alphaAt(x + dx, y + dy)));
                }
            }
            const int alpha = alphaAt(x, y);
            const float behind = line * static_cast<float>(255 - alpha) / 255.0f;
            const float total = static_cast<float>(alpha) + behind;
            uint8_t* o = out.at(x, y);
            for (int c = 0; c < 3; ++c) { // the line is black
                o[c] = alpha == 0 ? 0 : static_cast<uint8_t>(static_cast<float>(small.at(x - reach, y - reach)[c] * alpha) / total);
            }
            o[3] = static_cast<uint8_t>(std::min(255.0f, total));
        }
    }
    return out;
}

} // namespace

GroundShadow makeGroundShadow(const SDLUtil::RgbaImage& sprite) {
    constexpr int kHeight = 96; // soft edges need no more detail
    constexpr float kSquash = 0.38f;
    constexpr float kLean = 0.55f;
    constexpr float kOpacity = 0.60f;
    constexpr float kBlur = 0.018f;
    GroundShadow shadow;
    if (sprite.empty()) return shadow;
    const int spriteW = std::max(1, sprite.width * kHeight / sprite.height);
    const auto small = SDLUtil::resizeImage(sprite, spriteW, kHeight);
    int left = spriteW, right = -1, top = kHeight, bottom = -1;
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < spriteW; ++x) {
            if (small.at(x, y)[3] <= 40) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (right < 0) return shadow;

    const float bodyH = static_cast<float>(bottom - top + 1);
    const int flatH = std::max(1, static_cast<int>(std::lround(bodyH * kSquash)));
    const float lean = bodyH * kLean;
    const float sigma = static_cast<float>(kHeight) * kBlur;
    const int pad = static_cast<int>(std::ceil(sigma * 3.0f)) + 1;
    const int width = right - left + 1 + static_cast<int>(std::ceil(lean)) + 2 * pad;
    const int height = flatH + 2 * pad;
    std::vector<float> alpha(static_cast<size_t>(width) * static_cast<size_t>(height), 0.0f);
    for (int y = 0; y < flatH; ++y) {
        const float up = 1.0f - (static_cast<float>(y) + 0.5f) / static_cast<float>(flatH); // 0 at the feet
        const int from = top + static_cast<int>(static_cast<float>(y) * bodyH / static_cast<float>(flatH));
        const int to = std::max(from + 1, top + static_cast<int>(static_cast<float>(y + 1) * bodyH / static_cast<float>(flatH)));
        const int shift = pad + static_cast<int>(std::lround(lean * up));
        for (int x = left; x <= right; ++x) {
            float sum = 0.0f;
            for (int row = from; row < to; ++row) sum += small.at(x, std::min(row, bottom))[3];
            alpha[static_cast<size_t>(y + pad) * static_cast<size_t>(width) + static_cast<size_t>(x - left + shift)] =
                sum / static_cast<float>(to - from);
        }
    }
    std::vector<float> kernel;
    float total = 0.0f;
    for (int i = -pad; i <= pad; ++i) {
        kernel.push_back(std::exp(-0.5f * static_cast<float>(i * i) / (sigma * sigma)));
        total += kernel.back();
    }
    const auto blur = [&](int stepX, int stepY) {
        std::vector<float> out(alpha.size(), 0.0f);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float sum = 0.0f;
                for (int i = -pad; i <= pad; ++i) {
                    const int px = x + i * stepX;
                    const int py = y + i * stepY;
                    if (px < 0 || py < 0 || px >= width || py >= height) continue;
                    sum += kernel[static_cast<size_t>(i + pad)] *
                           alpha[static_cast<size_t>(py) * static_cast<size_t>(width) + static_cast<size_t>(px)];
                }
                out[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = sum / total;
            }
        }
        alpha.swap(out);
    };
    blur(1, 0);
    blur(0, 1);

    shadow.image.width = width;
    shadow.image.height = height;
    shadow.image.pixels.assign(alpha.size() * 4, 0); // black
    for (size_t i = 0; i < alpha.size(); ++i) {
        shadow.image.pixels[i * 4 + 3] = static_cast<uint8_t>(std::clamp(alpha[i] * kOpacity + 0.5f, 0.0f, 255.0f));
    }
    shadow.x = static_cast<float>(left - pad) / static_cast<float>(spriteW);
    shadow.y = static_cast<float>(bottom + 1 - flatH - pad - 1) / kHeight;
    shadow.width = static_cast<float>(width) / static_cast<float>(spriteW);
    shadow.height = static_cast<float>(height) / kHeight;
    return shadow;
}

void attachShadow(SDL_Renderer* renderer, SDL_Texture* texture, const SDLUtil::RgbaImage& image) {
    const auto it = registry().find(texture);
    if (it == registry().end() || it->second.shadowTexture) return;
    GroundShadow shadow = makeGroundShadow(image);
    if (shadow.image.empty()) return;
    it->second.shadowTexture = createTexture(renderer, shadow.image);
    shadow.image = {};
    it->second.shadow = std::move(shadow);
}

bool renderShadow(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect& dst) {
    const auto it = registry().find(texture);
    if (it == registry().end() || !it->second.shadowTexture) return false;
    const GroundShadow& shadow = it->second.shadow;
    const auto w = static_cast<float>(dst.w);
    const auto h = static_cast<float>(dst.h);
    const SDL_Rect to{dst.x + static_cast<int>(std::lround(shadow.x * w)), dst.y + static_cast<int>(std::lround(shadow.y * h)),
                      std::max(1, static_cast<int>(std::lround(shadow.width * w))),
                      std::max(1, static_cast<int>(std::lround(shadow.height * h)))};
    return SDL_RenderCopy(renderer, it->second.shadowTexture, nullptr, &to) == 0;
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

SDLUtil::RgbaImage smoothOriginal(const SDLUtil::RgbaImage& original, bool edges) {
    constexpr int kScale = 4;
    constexpr int kReach = 2;       // original pixels on each side that count
    constexpr float kSigma = 0.47f; // softness, in original pixels
    SDLUtil::RgbaImage out;
    if (original.empty()) return out;
    out.width = original.width * kScale;
    out.height = original.height * kScale;
    out.pixels.assign(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4, 0);

    float weights[kScale][2 * kReach + 1];
    for (int phase = 0; phase < kScale; ++phase) {
        float total = 0.0f;
        for (int i = -kReach; i <= kReach; ++i) {
            const float distance = (static_cast<float>(phase) + 0.5f) / kScale - 0.5f - static_cast<float>(i);
            total += weights[phase][i + kReach] = std::exp(-0.5f * distance * distance / (kSigma * kSigma));
        }
        for (float& w : weights[phase]) w /= total;
    }

    // Colors weighted by alpha, first along the rows, then down the columns. The rim repeats itself.
    std::vector<float> rows(static_cast<size_t>(out.width) * static_cast<size_t>(original.height) * 4, 0.0f);
    for (int y = 0; y < original.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            float* to = &rows[(static_cast<size_t>(y) * static_cast<size_t>(out.width) + static_cast<size_t>(x)) * 4];
            for (int i = -kReach; i <= kReach; ++i) {
                const uint8_t* from = original.at(std::clamp(x / kScale + i, 0, original.width - 1), y);
                const float w = weights[x % kScale][i + kReach] * static_cast<float>(from[3]) / 255.0f;
                for (int c = 0; c < 3; ++c) to[c] += w * static_cast<float>(from[c]);
                to[3] += w;
            }
        }
    }
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            float sum[4] = {};
            for (int i = -kReach; i <= kReach; ++i) {
                const int row = std::clamp(y / kScale + i, 0, original.height - 1);
                const float* from = &rows[(static_cast<size_t>(row) * static_cast<size_t>(out.width) + static_cast<size_t>(x)) * 4];
                for (int c = 0; c < 4; ++c) sum[c] += weights[y % kScale][i + kReach] * from[c];
            }
            if (sum[3] <= 0.001f) continue;
            uint8_t* to = out.at(x, y);
            for (int c = 0; c < 3; ++c) to[c] = static_cast<uint8_t>(std::clamp(sum[c] / sum[3] + 0.5f, 0.0f, 255.0f));
            const float alpha = edges ? (sum[3] - 0.5f) * 2.5f + 0.5f : sum[3];
            to[3] = static_cast<uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
    return out;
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
    auto image = loadIfPresent(std::filesystem::path(root) / "sprites" / stem(sheetFile) / (number + suffix + ".png"));
    const bool onMap = stem(sheetFile) == "PHYS0" && index >= Colonize::PhysBase::Resource &&
                       index <= Colonize::PhysSpecial::LostCityRumour;
    if (!image || !onMap) return image;
    if (index != Colonize::PhysSpecial::LostCityRumour) image = shrink(*image);
    // The fish has no outline: its rings belong to the water.
    return index == kFishSprite ? image : withOutline(*image);
}

std::optional<SDLUtil::RgbaImage> loadMapArt(const std::string& root, const std::string& name, int variant) {
    if (root.empty()) return std::nullopt;
    return loadIfPresent(std::filesystem::path(root) / "map" / (name + "_" + std::to_string(variant) + ".png"));
}

} // namespace Viceroy::HdArt
