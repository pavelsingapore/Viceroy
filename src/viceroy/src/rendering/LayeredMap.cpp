#include "rendering/LayeredMap.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>

#include "GameState.h"
#include "PaletteConstants.h"
#include "TextureUtils.h"
#include "colonize/Map.h"
#include "colonize/PhysSprites.h"
#include "managers/AssetManager.h"
#include "rendering/HdArt.h"
#include "rendering/TileRenderer.h"
#include "widgets/RoadRenderer.h"

namespace Viceroy {

namespace {

constexpr int kGroundCount = 14;
constexpr int kLandCount = 10;
constexpr int kScrub = 8;
constexpr int kArctic = 9;
constexpr int kOcean = 10;
constexpr int kSeaLane = 11;
constexpr int kUnexplored = 12;
constexpr int kBeach = 13; // has no original sprite
constexpr int kTextureTiles = 4; // a ground texture shows 4x4 map tiles
constexpr int kVariants = 3;
constexpr int kTreeVariants = 8; // at most, for each kind of forest
constexpr std::array<const char*, kGroundCount> kGroundNames = {
    "tundra", "desert", "plains", "prairie", "grassland", "savannah", "marsh",
    "swamp", "scrub", "arctic", "ocean", "sealane", "unexplored", "beach"};

// Border softness, in tiles. Small enough that the middle of a tile always shows its own terrain.
constexpr float kGroundSoftness = 0.24f;
constexpr float kFogSoftness = 0.18f;

// River widths, in tiles.
constexpr float kSmallRiverWidth = 0.085f;
constexpr float kLargeRiverWidth = 0.15f;
constexpr int kCactusVariants = 6;
constexpr float kCactusTilePixels = 256.0f; // cactus pictures are drawn for this tile size
constexpr float kRiverMouthGrowth = 0.09f; // added on both sides where a river meets the sea

// Free-standing art is prepared in these sizes, in tiles. The largest leans over its neighbours.
constexpr float kClumpPixels = 896.0f; // size of a clump picture; single trees are drawn to the same scale
constexpr float kClumpSizeStep = 0.07f;
constexpr std::array<float, 12> kClumpSizes = {0.41f, 0.48f, 0.55f, 0.62f, 0.69f, 0.76f, 0.83f, 0.90f, 0.97f, 1.04f, 1.11f, 1.18f};

constexpr int kNoiseTiles = 16;           // the irregularity repeats every 16 tiles
constexpr int kNoiseSamplesPerTile = 32;
constexpr int kNoiseSize = kNoiseTiles * kNoiseSamplesPerTile;

struct Rgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

Rgb mix(const Rgb& a, const Rgb& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

Rgb scale(const Rgb& c, float f) {
    return {c.r * f, c.g * f, c.b * f};
}

float smoothStep(float x, float from, float to) {
    const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

uint8_t toByte(float value) {
    return static_cast<uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
}

int floorMod(int value, int modulus) {
    const int r = value % modulus;
    return r < 0 ? r + modulus : r;
}

uint32_t hash(int x, int y, int salt) {
    uint32_t h = static_cast<uint32_t>(x) * 0x9E3779B1u ^ static_cast<uint32_t>(y) * 0x85EBCA77u ^
                 static_cast<uint32_t>(salt) * 0xC2B2AE3Du;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h = (h ^ (h >> 12)) * 0x297A2D39u;
    return h ^ (h >> 15);
}

// -1 .. 1, always the same for the same place on the map
float jitter(int x, int y, int salt) {
    return static_cast<float>(hash(x, y, salt) & 0xFFFFu) / 32767.5f - 1.0f;
}

// ---------------------------------------------------------------------------
// Irregularity
// ---------------------------------------------------------------------------

/** Smooth random field with mean 0 and deviation 1 that repeats without a seam. */
std::vector<float> makeNoise(int salt, float sigma) {
    std::vector<float> field(static_cast<size_t>(kNoiseSize) * kNoiseSize);
    for (int y = 0; y < kNoiseSize; ++y) {
        for (int x = 0; x < kNoiseSize; ++x) {
            field[static_cast<size_t>(y) * kNoiseSize + static_cast<size_t>(x)] = jitter(x, y, salt);
        }
    }
    const int radius = static_cast<int>(std::ceil(sigma * 3.0f));
    std::vector<float> kernel;
    for (int i = -radius; i <= radius; ++i) {
        kernel.push_back(std::exp(-0.5f * static_cast<float>(i * i) / (sigma * sigma)));
    }
    std::vector<float> temp(field.size());
    for (int pass = 0; pass < 2; ++pass) { // blur the rows and transpose, twice
        for (int y = 0; y < kNoiseSize; ++y) {
            for (int x = 0; x < kNoiseSize; ++x) {
                float sum = 0.0f;
                for (int i = -radius; i <= radius; ++i) {
                    sum += kernel[static_cast<size_t>(i + radius)] *
                           field[static_cast<size_t>(y) * kNoiseSize + static_cast<size_t>(floorMod(x + i, kNoiseSize))];
                }
                temp[static_cast<size_t>(x) * kNoiseSize + static_cast<size_t>(y)] = sum;
            }
        }
        field.swap(temp);
    }
    double mean = 0.0;
    for (const float v : field) mean += v;
    mean /= static_cast<double>(field.size());
    double variance = 0.0;
    for (const float v : field) variance += (v - mean) * (v - mean);
    const double deviation = std::sqrt(variance / static_cast<double>(field.size()));
    for (float& v : field) v = static_cast<float>((v - mean) / deviation);
    return field;
}

struct NoiseSet {
    std::vector<float> coarse; // breaks in the surf
    std::vector<float> wobble; // shape of coasts and ground borders
    std::vector<float> broad;  // larger bulges
    std::vector<float> patchA; // where the second texture version shows
    std::vector<float> patchB; // where the third texture version shows
};

const NoiseSet& noiseSet() {
    static const NoiseSet instance = [] {
        NoiseSet set;
        const auto coarse = makeNoise(1, 3.5f);
        const auto fine = makeNoise(2, 1.25f);
        set.wobble.resize(coarse.size());
        for (size_t i = 0; i < coarse.size(); ++i) {
            set.wobble[i] = 0.6f * coarse[i] + 0.4f * fine[i];
        }
        set.coarse = coarse;
        set.broad = makeNoise(3, 9.5f);
        set.patchA = makeNoise(4, 14.0f);
        set.patchB = makeNoise(5, 14.0f);
        return set;
    }();
    return instance;
}

struct NoisePoint {
    size_t i00 = 0, i10 = 0, i01 = 0, i11 = 0;
    float fx = 0.0f, fy = 0.0f;

    NoisePoint(float tileX, float tileY) {
        const float x = tileX * kNoiseSamplesPerTile;
        const float y = tileY * kNoiseSamplesPerTile;
        const float bx = std::floor(x);
        const float by = std::floor(y);
        fx = x - bx;
        fy = y - by;
        const auto x0 = static_cast<size_t>(floorMod(static_cast<int>(bx), kNoiseSize));
        const auto y0 = static_cast<size_t>(floorMod(static_cast<int>(by), kNoiseSize));
        const size_t x1 = (x0 + 1) % kNoiseSize;
        const size_t y1 = (y0 + 1) % kNoiseSize;
        i00 = y0 * kNoiseSize + x0;
        i10 = y0 * kNoiseSize + x1;
        i01 = y1 * kNoiseSize + x0;
        i11 = y1 * kNoiseSize + x1;
    }
    float sample(const std::vector<float>& field) const {
        const float top = field[i00] + (field[i10] - field[i00]) * fx;
        const float bottom = field[i01] + (field[i11] - field[i01]) * fx;
        return top + (bottom - top) * fy;
    }
};

/** Run fn(0..count-1) on several threads and wait for all of them. */
template <typename Fn>
void parallelFor(int count, Fn&& fn) {
    const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 8);
    std::atomic<int> next{0};
    auto work = [&] {
        for (int i = next++; i < count; i = next++) fn(i);
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < std::min(threads, count); ++t) pool.emplace_back(work);
    work();
    for (auto& thread : pool) thread.join();
}

// ---------------------------------------------------------------------------
// Ground textures
// ---------------------------------------------------------------------------

struct Channels {
    Rgb mean;
    Rgb deviation;
};

Channels measure(const SDLUtil::RgbaImage& image) {
    double sum[3] = {};
    double squares[3] = {};
    const size_t count = image.pixels.size() / 4;
    for (size_t i = 0; i < count; ++i) {
        for (size_t c = 0; c < 3; ++c) {
            const double v = image.pixels[i * 4 + c];
            sum[c] += v;
            squares[c] += v * v;
        }
    }
    float mean[3];
    float deviation[3];
    for (size_t c = 0; c < 3; ++c) {
        const double m = sum[c] / static_cast<double>(count);
        mean[c] = static_cast<float>(m);
        deviation[c] = static_cast<float>(std::sqrt(std::max(0.0, squares[c] / static_cast<double>(count) - m * m)));
    }
    return {{mean[0], mean[1], mean[2]}, {deviation[0], deviation[1], deviation[2]}};
}

/** Pull a texture version towards the first one, so versions differ in detail and not in color. */
void matchColors(SDLUtil::RgbaImage& image, const Channels& target) {
    const Channels own = measure(image);
    const float from[3] = {own.mean.r, own.mean.g, own.mean.b};
    const float fromDev[3] = {own.deviation.r, own.deviation.g, own.deviation.b};
    const float to[3] = {target.mean.r, target.mean.g, target.mean.b};
    const float toDev[3] = {target.deviation.r, target.deviation.g, target.deviation.b};
    for (size_t i = 0; i < image.pixels.size(); i += 4) {
        for (size_t c = 0; c < 3; ++c) {
            const float allowed = std::clamp(from[c], to[c] * 0.94f, to[c] * 1.06f);
            const float mean = 0.5f * to[c] + 0.5f * allowed;
            image.pixels[i + c] = toByte((image.pixels[i + c] - from[c]) / (fromDev[c] + 1e-3f) * toDev[c] + mean);
        }
    }
}

/** True when the picture can be repeated without a visible line at its edges. */
bool edgesMatch(const SDLUtil::RgbaImage& image) {
    const int w = image.width;
    const int h = image.height;
    if (w < 4 || h < 4) return true;
    double edge = 0.0;
    double inside = 0.0;
    const auto difference = [&](int x1, int y1, int x2, int y2) {
        double d = 0.0;
        for (int c = 0; c < 3; ++c) d += std::abs(image.at(x1, y1)[c] - image.at(x2, y2)[c]);
        return d;
    };
    for (int y = 0; y < h; ++y) {
        edge += difference(w - 1, y, 0, y) / h;
        inside += difference(w / 2, y, w / 2 + 1, y) / h;
    }
    for (int x = 0; x < w; ++x) {
        edge += difference(x, h - 1, x, 0) / w;
        inside += difference(x, h / 2, x, h / 2 + 1) / w;
    }
    return edge <= inside * 1.6 + 4.0;
}

/** Fade the borders into a copy shifted by half, so that opposite edges meet. */
SDLUtil::RgbaImage makeSeamless(const SDLUtil::RgbaImage& image) {
    if (edgesMatch(image)) return image;
    SDLUtil::RgbaImage out = image;
    const int w = image.width;
    const int h = image.height;
    for (int y = 0; y < h; ++y) {
        const float ey = std::abs(2.0f * (static_cast<float>(y) + 0.5f) / static_cast<float>(h) - 1.0f);
        for (int x = 0; x < w; ++x) {
            const float ex = std::abs(2.0f * (static_cast<float>(x) + 0.5f) / static_cast<float>(w) - 1.0f);
            const float k = smoothStep(std::max(ex, ey), 0.70f, 0.97f);
            if (k <= 0.0f) continue;
            const uint8_t* a = image.at(x, y);
            const uint8_t* b = image.at((x + w / 2) % w, (y + h / 2) % h);
            uint8_t* o = out.at(x, y);
            for (int c = 0; c < 3; ++c) {
                o[c] = toByte(static_cast<float>(a[c]) * (1.0f - k) + static_cast<float>(b[c]) * k);
            }
        }
    }
    return out;
}

/** A slightly different version of a texture, for art that comes in one version only. */
SDLUtil::RgbaImage deriveVariant(const SDLUtil::RgbaImage& image, int variant) {
    SDLUtil::RgbaImage out = image;
    const int tile = image.width / kTextureTiles;
    const float brightness = variant == 1 ? 0.97f : 1.03f;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const uint8_t* p = image.at((x + tile * (variant + 1)) % image.width,
                                        (y + tile * variant) % image.height);
            uint8_t* o = out.at(x, y);
            for (int c = 0; c < 3; ++c) o[c] = toByte(static_cast<float>(p[c]) * brightness);
        }
    }
    return out;
}

SDLUtil::RgbaImage originalSprite(const AssetManager& assetManager, const CachedSpriteSheet* sheet,
                                  size_t index, bool transparentGray) {
    SDLUtil::RgbaImage image;
    if (!sheet || !sheet->data || index >= sheet->data->getSpriteCount()) return image;
    const auto& sprite = sheet->data->getSprite(index);
    const auto palette = assetManager.getDefaultPalette();
    if (!sheet->data->hasPalette() && !palette) return image;
    SDL_Surface* surface = SDLUtil::createSurfaceFromIndexedPixels(
        sprite.getPixels(), sprite.getWidth(), sprite.getHeight(),
        sheet->data->hasPalette() ? sheet->data->getPalette() : *palette, 0, false, transparentGray);
    if (!surface) return image;
    image.width = surface->w;
    image.height = surface->h;
    for (int y = 0; y < surface->h; ++y) {
        const auto* row = static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch;
        image.pixels.insert(image.pixels.end(), row, row + surface->w * 4);
    }
    SDL_FreeSurface(surface);
    return image;
}

} // namespace

// ---------------------------------------------------------------------------
// Art prepared for one resolution
// ---------------------------------------------------------------------------

struct LayeredMap::Art {
    int tilePixels = 16;
    int textureSize = 64;
    std::array<std::array<SDLUtil::RgbaImage, kVariants>, kGroundCount> ground;
    std::vector<SDLUtil::RgbaImage> sprites; // PHYS0.SS, scaled so that 16 pixels fill a tile
    // Free-standing forests, hills and mountains: kind, version, size.
    // No versions = use the connected PHYS0.SS sprites.
    std::array<std::vector<std::vector<SDLUtil::RgbaImage>>, 3> clumps;
    // Single trees for forests without a visible pattern. They replace the forest clumps.
    struct Tree {
        std::vector<SDLUtil::RgbaImage> sizes; // for the clump sizes of kClumpSizes
        float width = 0.0f; // of the picture, as a share of a clump
        float height = 0.0f;
        bool pine = false;
    };
    std::vector<Tree> trees;
    // Indices in `trees`: the kinds that grow on each ground, and the common mix for the other grounds
    std::array<std::vector<size_t>, kGroundCount> treesOnGround;
    std::vector<size_t> commonTrees;

    const std::vector<size_t>& treesFor(int type) const {
        const auto& own = treesOnGround[static_cast<size_t>(type)];
        return own.empty() ? commonTrees : own;
    }
    std::vector<SDLUtil::RgbaImage> cactus; // stands on scrub, which is plain desert then
    std::array<std::vector<SDLUtil::RgbaImage>, 3> shoreDetails; // rocks, boulders, tufts of grass
    Rgb bank;
    Rgb shallow;
    Rgb foam;
    Rgb roadLight;
    Rgb roadDark;
    SDLUtil::RgbaImage road;  // repeating earth, empty = plain color
    SDLUtil::RgbaImage field; // repeating furrows with clear ground between them, empty = PHYS0.SS sprite

    const uint8_t* texel(int type, int variant, int worldPixelX, int worldPixelY) const {
        const auto& image = ground[static_cast<size_t>(type)][static_cast<size_t>(variant)];
        return image.at(floorMod(worldPixelX, textureSize), floorMod(worldPixelY, textureSize));
    }
};

std::shared_ptr<const LayeredMap::Art> makeFlatMapArt(int tilePixels) {
    auto art = std::make_shared<LayeredMap::Art>();
    art->tilePixels = tilePixels;
    art->textureSize = tilePixels * kTextureTiles;
    for (size_t type = 0; type < kGroundCount; ++type) {
        for (auto& version : art->ground[type]) {
            version.width = art->textureSize;
            version.height = art->textureSize;
            version.pixels.assign(static_cast<size_t>(art->textureSize) * static_cast<size_t>(art->textureSize) * 4,
                                  static_cast<uint8_t>(20 * type));
        }
    }
    return art;
}

namespace {

using Tile = LayeredMap::Tile;
constexpr int kStride = LayeredMap::kInputTiles;

const Tile& tileAt(const LayeredMap::ChunkInput& input, int localX, int localY) {
    return input[static_cast<size_t>((localY + LayeredMap::kMargin) * kStride + localX + LayeredMap::kMargin)];
}

/** How much the tiles before, at and after a point count, per pixel column of a tile. */
std::vector<std::array<float, 3>> makeWeights(int tilePixels, float softness) {
    std::vector<std::array<float, 3>> weights(static_cast<size_t>(tilePixels));
    const auto cumulative = [&](float x) { return 0.5f * std::erfc(-x / (softness * 1.41421356f)); };
    for (int i = 0; i < tilePixels; ++i) {
        const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(tilePixels);
        const float before = cumulative(-u);
        const float after = 1.0f - cumulative(1.0f - u);
        weights[static_cast<size_t>(i)] = {before, 1.0f - before - after, after};
    }
    return weights;
}

/** Same for the western (or northern) and eastern (or southern) half of the three tiles. */
std::vector<std::array<float, 6>> makeHalfWeights(int tilePixels, float softness) {
    std::vector<std::array<float, 6>> weights(static_cast<size_t>(tilePixels));
    const auto cumulative = [&](float x) { return 0.5f * std::erfc(-x / (softness * 1.41421356f)); };
    for (int i = 0; i < tilePixels; ++i) {
        const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(tilePixels);
        for (int half = 0; half < 6; ++half) {
            const float from = -1.0f + 0.5f * static_cast<float>(half);
            weights[static_cast<size_t>(i)][static_cast<size_t>(half)] = cumulative(from + 0.5f - u) - cumulative(from - u);
        }
    }
    return weights;
}

/**
 * A water tile with land on two adjacent sides and in the corner between them is a cove.
 * The original fills that corner with a diagonal beach. Returns the half column and half row
 * of the corner, or -1 when the tile is no cove.
 */
std::array<int, 2> coveCorner(const LayeredMap::ChunkInput& input, int tx, int ty) {
    const auto land = [&](int x, int y) { return tileAt(input, x, y).isLand(); };
    if (land(tx, ty)) return {-1, -1};
    const bool west = land(tx - 1, ty);
    const bool east = land(tx + 1, ty);
    const bool north = land(tx, ty - 1);
    const bool south = land(tx, ty + 1);
    if (west == east || north == south) return {-1, -1};
    if (!land(tx + (east ? 1 : -1), ty + (south ? 1 : -1))) return {-1, -1};
    return {east ? 1 : 0, south ? 1 : 0};
}

constexpr float kRoadWidth = 0.09f; // in tiles
constexpr float kLineReach = 0.60f; // distances to rivers and roads are known up to here
constexpr float kFarInland = 0.74f; // largest distance to the sea that is told apart

/** Turns the share of land around a point into its distance from the waterline, in tiles. */
float distanceFromShare(float share) {
    constexpr int kSteps = 1024;
    static const std::vector<float> table = [] {
        std::vector<float> values(kSteps + 1);
        for (int i = 0; i <= kSteps; ++i) {
            const float wanted = static_cast<float>(i) / kSteps;
            float low = -kFarInland;
            float high = kFarInland;
            for (int k = 0; k < 24; ++k) {
                const float middle = 0.5f * (low + high);
                const float value = 0.5f * std::erfc(-middle / (kGroundSoftness * 1.41421356f));
                (value < wanted ? low : high) = middle;
            }
            values[static_cast<size_t>(i)] = 0.5f * (low + high);
        }
        return values;
    }();
    const float at = std::clamp(share, 0.0f, 1.0f) * kSteps;
    const auto index = std::min(static_cast<size_t>(at), static_cast<size_t>(kSteps - 1));
    return table[index] + (table[index + 1] - table[index]) * (at - static_cast<float>(index));
}

/** Moves the waterline in and out, so that coasts do not follow the tiles. */
float irregularCoast(float share, float wobble, float broad) {
    return share + (0.05f * wobble + 0.07f * broad) * std::min(1.0f, 5.0f * std::max(0.0f, share)) *
                       std::min(1.0f, 5.0f * std::max(0.0f, 1.0f - share));
}

/**
 * Settlements are wider than a tile and would stand in the water on a narrow coast. This is the
 * distance from the waterline of the ground kept dry below one, for a point relative to its tile.
 */
float settlementGround(float x, float y) {
    constexpr float kHalfWidth = 0.64f; // the pictures are 21 pixels wide on tiles of 16
    constexpr float kHalfHeight = 0.36f;
    constexpr float kCenterY = 0.62f; // roofs may reach over the water, walls may not
    constexpr float kCorner = 0.20f;
    constexpr float kMargin = 0.07f;
    const float dx = std::abs(x - 0.5f) - kHalfWidth + kCorner;
    const float dy = std::abs(y - kCenterY) - kHalfHeight + kCorner;
    const float outside = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - kCorner;
    return kMargin - outside;
}

/** The larger of two distances, with a smooth bend where they meet. */
float smoothMax(float a, float b) {
    constexpr float kBend = 0.16f;
    const float h = std::max(kBend - std::abs(a - b), 0.0f) / kBend;
    return std::max(a, b) + 0.25f * kBend * h * h;
}

/** Width of the beach here, in tiles: from almost nothing to a quarter of a tile. */
float beachWidth(const NoisePoint& at, const NoiseSet& noise) {
    const float wide = std::clamp(0.5f + 0.28f * at.sample(noise.patchA), 0.0f, 1.0f);
    return 0.02f + 0.23f * std::pow(wide, 1.7f);
}

/** Soft line across a distance, never thinner than a pixel can show. */
float softLine(float distance, float center, float halfWidth, float pixel) {
    const float shown = std::max(halfWidth, 0.6f * pixel);
    const float d = (distance - center) / shown;
    return std::exp(-d * d) * halfWidth / shown;
}

/** Distance in tiles from every pixel to the nearest edge of the lines drawn (negative = inside). */
class LineField {
public:
    explicit LineField(int tilePixels)
        : _tilePixels(tilePixels), _size(tilePixels * LayeredMap::kChunkTiles) {}

    bool empty() const { return _distance.empty(); }
    float at(int x, int y) const {
        return _distance[static_cast<size_t>(y) * static_cast<size_t>(_size) + static_cast<size_t>(x)];
    }

    // Curve from a to b bending towards c, in tiles relative to the chunk.
    void addCurve(SDL_FPoint a, SDL_FPoint c, SDL_FPoint b, float widthA, float widthB) {
        constexpr int steps = 10;
        SDL_FPoint previous = a;
        float previousWidth = widthA;
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / steps;
            const float s = 1.0f - t;
            const SDL_FPoint point{s * s * a.x + 2.0f * s * t * c.x + t * t * b.x,
                                   s * s * a.y + 2.0f * s * t * c.y + t * t * b.y};
            const float width = widthA + (widthB - widthA) * t;
            addSegment(previous, point, previousWidth, width);
            previous = point;
            previousWidth = width;
        }
    }

    void addSegment(SDL_FPoint a, SDL_FPoint b, float widthA, float widthB) {
        constexpr float reach = kLineReach; // beyond this the distance is never used
        const float margin = std::max(widthA, widthB) * 0.5f + reach;
        const auto pixel = [&](float v) { return static_cast<int>(std::floor(v * static_cast<float>(_tilePixels))); };
        const int x1 = std::max(0, pixel(std::min(a.x, b.x) - margin));
        const int y1 = std::max(0, pixel(std::min(a.y, b.y) - margin));
        const int x2 = std::min(_size - 1, pixel(std::max(a.x, b.x) + margin));
        const int y2 = std::min(_size - 1, pixel(std::max(a.y, b.y) + margin));
        if (x1 > x2 || y1 > y2) return;
        if (_distance.empty()) _distance.assign(static_cast<size_t>(_size) * static_cast<size_t>(_size), 9.0f);
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float lengthSquared = std::max(dx * dx + dy * dy, 1e-9f);
        for (int y = y1; y <= y2; ++y) {
            const float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(_tilePixels);
            float* row = _distance.data() + static_cast<size_t>(y) * static_cast<size_t>(_size);
            for (int x = x1; x <= x2; ++x) {
                const float px = (static_cast<float>(x) + 0.5f) / static_cast<float>(_tilePixels);
                const float t = std::clamp(((px - a.x) * dx + (py - a.y) * dy) / lengthSquared, 0.0f, 1.0f);
                const float ex = px - (a.x + dx * t);
                const float ey = py - (a.y + dy * t);
                const float distance = std::sqrt(ex * ex + ey * ey) - 0.5f * (widthA + (widthB - widthA) * t);
                row[x] = std::min(row[x], distance);
            }
        }
    }

private:
    int _tilePixels;
    int _size;
    std::vector<float> _distance;
};

struct Direction {
    int dx;
    int dy;
    uint8_t bit;
};
constexpr std::array<Direction, 4> kRiverDirections = {{
    {1, 0, Colonize::PhysConnection::East},
    {-1, 0, Colonize::PhysConnection::West},
    {0, 1, Colonize::PhysConnection::South},
    {0, -1, Colonize::PhysConnection::North},
}};
// Same order as PhysRoad::North .. PhysRoad::NorthWest
constexpr std::array<std::array<int, 2>, 8> kRoadDirections = {{
    {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}}};

struct RiverPath {
    std::vector<SDL_FPoint> points; // smooth line, in tiles relative to the chunk
    int start = -1;                 // directions of the edges it touches, -1 = a spring or a fork
    int end = -1;
};

SDL_FPoint unit(SDL_FPoint v) {
    const float length = std::max(1e-4f, std::hypot(v.x, v.y));
    return {v.x / length, v.y / length};
}

/** A river that turns through a quarter; it needs no other bends to look natural. */
bool isRiverCorner(const Tile& tile) {
    const bool acrossX = (tile.riverLinks & (Colonize::PhysConnection::East | Colonize::PhysConnection::West)) != 0;
    const bool acrossY = (tile.riverLinks & (Colonize::PhysConnection::North | Colonize::PhysConnection::South)) != 0;
    const uint8_t links = tile.riverLinks;
    return acrossX && acrossY && links != 0 && (links & (links - 1) & ((links & (links - 1)) - 1)) == 0;
}

/** Where a river crosses an edge of a tile. Both tiles at the edge compute the same point. */
SDL_FPoint riverCrossing(const LayeredMap::ChunkInput& input, int tx, int ty, int direction, int firstTileX, int firstTileY) {
    const Direction& d = kRiverDirections[static_cast<size_t>(direction)];
    // A tile where the river turns moves its crossings outwards, which makes the bend wide.
    const auto outwards = [&](const Tile& tile) {
        if (!isRiverCorner(tile)) return 0.0f;
        if (d.dx != 0) return (tile.riverLinks & Colonize::PhysConnection::South) != 0 ? -1.0f : 1.0f;
        return (tile.riverLinks & Colonize::PhysConnection::East) != 0 ? -1.0f : 1.0f;
    };
    const float here = outwards(tileAt(input, tx, ty));
    const float there = outwards(tileAt(input, tx + d.dx, ty + d.dy));
    const float random = here == 0.0f && there == 0.0f ? 0.22f : 0.06f;
    const float along = std::clamp(0.2f * (here + there), -0.28f, 0.28f) +
                        random * jitter(firstTileX + tx + std::min(d.dx, 0), firstTileY + ty + std::min(d.dy, 0),
                                        d.dx != 0 ? 13 : 14);
    const auto x = static_cast<float>(tx) + 0.5f;
    const auto y = static_cast<float>(ty) + 0.5f;
    return d.dx != 0 ? SDL_FPoint{x + 0.5f * static_cast<float>(d.dx), y + along}
                     : SDL_FPoint{x + along, y + 0.5f * static_cast<float>(d.dy)};
}

/** Middle of the other places a river reaches in a tile, seen from one of its edges. */
SDL_FPoint riverBeyond(const LayeredMap::ChunkInput& input, int tx, int ty, int from, int firstTileX, int firstTileY) {
    const Tile& tile = tileAt(input, tx, ty);
    SDL_FPoint sum{0.0f, 0.0f};
    float count = 0.0f;
    for (int k = 0; k < 4; ++k) {
        if (k == from || (tile.riverLinks & kRiverDirections[static_cast<size_t>(k)].bit) == 0) continue;
        const SDL_FPoint p = riverCrossing(input, tx, ty, k, firstTileX, firstTileY);
        sum = {sum.x + p.x, sum.y + p.y};
        count += 1.0f;
    }
    if (count > 0.0f) return {sum.x / count, sum.y / count};
    if (tile.riverLinks != 0) return {static_cast<float>(tx) + 0.5f, static_cast<float>(ty) + 0.5f};
    const Direction& d = kRiverDirections[static_cast<size_t>(from)]; // the sea: straight on
    return {static_cast<float>(tx) + 0.5f - 0.5f * static_cast<float>(d.dx),
            static_cast<float>(ty) + 0.5f - 0.5f * static_cast<float>(d.dy)};
}

/**
 * The course of a river through one tile. It enters and leaves in the direction from the tile
 * before to the tile after, so it sweeps through corners and runs diagonally over steps.
 */
std::vector<RiverPath> riverPaths(const LayeredMap::ChunkInput& input, int tx, int ty, int firstTileX, int firstTileY) {
    const Tile& tile = tileAt(input, tx, ty);
    const int wx = firstTileX + tx;
    const int wy = firstTileY + ty;
    const auto linked = [&](int k) { return (tile.riverLinks & kRiverDirections[static_cast<size_t>(k)].bit) != 0; };
    const auto crossing = [&](int k) { return riverCrossing(input, tx, ty, k, firstTileX, firstTileY); };
    // Direction of the river where it leaves over edge k
    const auto outward = [&](int k) {
        const Direction& d = kRiverDirections[static_cast<size_t>(k)];
        const SDL_FPoint before = riverBeyond(input, tx, ty, k, firstTileX, firstTileY);
        const SDL_FPoint after = riverBeyond(input, tx + d.dx, ty + d.dy, k ^ 1, firstTileX, firstTileY);
        const SDL_FPoint course = unit({after.x - before.x, after.y - before.y});
        const bool corner = isRiverCorner(tile) || isRiverCorner(tileAt(input, tx + d.dx, ty + d.dy));
        const float turn = (corner ? 0.25f : 0.85f) * jitter(wx + std::min(d.dx, 0), wy + std::min(d.dy, 0), d.dx != 0 ? 15 : 16);
        const float c = std::cos(turn);
        const float n = std::sin(turn);
        // Never along the edge, where the river would leave the tile too early
        const SDL_FPoint turned{course.x * c - course.y * n, course.x * n + course.y * c};
        const bool mouth = tileAt(input, tx + d.dx, ty + d.dy).riverLinks == 0;
        const float push = mouth ? 1.0f : corner ? 0.15f : 0.45f;
        return unit({turned.x + push * static_cast<float>(d.dx), turned.y + push * static_cast<float>(d.dy)});
    };
    const auto curve = [&](SDL_FPoint a, SDL_FPoint fromA, SDL_FPoint b, SDL_FPoint toB, int salt) {
        const float distance = std::hypot(b.x - a.x, b.y - a.y);
        const SDL_FPoint normal = unit({a.y - b.y, b.x - a.x});
        const float bend = jitter(wx, wy, salt);
        const float swing = (isRiverCorner(tile) ? 0.25f : 1.0f) * distance * ((bend < 0.0f ? -0.10f : 0.10f) + 0.05f * bend);
        std::vector<SDL_FPoint> points;
        constexpr int steps = 24;
        for (int i = 0; i <= steps; ++i) {
            const float t = static_cast<float>(i) / steps;
            const float h1 = t * t * (3.0f - 2.0f * t);
            const float m0 = t * (1.0f - t) * (1.0f - t) * distance;
            const float m1 = t * t * (t - 1.0f) * distance;
            const float window = std::sin(3.14159265f * t);
            const float meander = swing * window * window * std::sin(6.2831853f * t); // a gentle S, still at both ends
            points.push_back({a.x + (b.x - a.x) * h1 + fromA.x * m0 + toB.x * m1 + normal.x * meander,
                              a.y + (b.y - a.y) * h1 + fromA.y * m0 + toB.y * m1 + normal.y * meander});
        }
        return points;
    };
    const auto reversed = [](SDL_FPoint v) { return SDL_FPoint{-v.x, -v.y}; };

    std::vector<int> sides;
    for (int k = 0; k < 4; ++k) {
        if (linked(k)) sides.push_back(k);
    }
    if (sides.empty()) return {};
    if (sides.size() == 1) { // a spring somewhere near the middle
        const int k = sides[0];
        const SDL_FPoint spring{static_cast<float>(tx) + 0.5f + 0.16f * jitter(wx, wy, 11),
                                static_cast<float>(ty) + 0.5f + 0.16f * jitter(wx, wy, 12)};
        const SDL_FPoint edge = crossing(k);
        const SDL_FPoint out = outward(k);
        const float turn = 0.9f * jitter(wx, wy, 18);
        const SDL_FPoint first{out.x * std::cos(turn) - out.y * std::sin(turn), out.x * std::sin(turn) + out.y * std::cos(turn)};
        return {{curve(spring, first, edge, out, 19), -1, k}};
    }
    // The main course joins two edges, opposite ones when it can. Others flow into it.
    std::array<int, 2> main{sides[0], sides[1]};
    if (linked(0) && linked(1)) main = {0, 1};
    else if (linked(2) && linked(3)) main = {2, 3};
    std::vector<RiverPath> paths;
    paths.push_back({curve(crossing(main[0]), reversed(outward(main[0])), crossing(main[1]), outward(main[1]), 19), main[0], main[1]});
    const std::vector<SDL_FPoint> course = paths.front().points;
    const float flow = (hash(wx, wy, 17) & 1u) != 0 ? 1.0f : -1.0f;
    int branch = 0;
    for (const int k : sides) {
        if (k == main[0] || k == main[1]) continue;
        const size_t at = sides.size() == 3 ? 12 : (branch++ == 0 ? 8 : 16);
        const SDL_FPoint along = unit({course[at + 1].x - course[at - 1].x, course[at + 1].y - course[at - 1].y});
        const SDL_FPoint edge = crossing(k);
        const SDL_FPoint inwards = unit({course[at].x - edge.x, course[at].y - edge.y});
        const SDL_FPoint join = unit({inwards.x + flow * along.x, inwards.y + flow * along.y});
        paths.push_back({curve(edge, reversed(outward(k)), course[at], join, 20), k, -1});
    }
    return paths;
}

float riverWidth(const Tile& tile) {
    return tile.riverWidth == 2 ? kLargeRiverWidth : kSmallRiverWidth;
}

void drawRivers(LineField& field, const LayeredMap::ChunkInput& input, int firstTileX, int firstTileY) {
    for (int ty = -1; ty <= LayeredMap::kChunkTiles; ++ty) {
        for (int tx = -1; tx <= LayeredMap::kChunkTiles; ++tx) {
            const Tile& tile = tileAt(input, tx, ty);
            if (tile.riverWidth == 0 || tile.riverLinks == 0) continue;
            const float width = riverWidth(tile);
            const bool spring = (tile.riverLinks & (tile.riverLinks - 1)) == 0;
            for (const RiverPath& path : riverPaths(input, tx, ty, firstTileX, firstTileY)) {
                const auto count = static_cast<float>(path.points.size() - 1);
                const auto widthAt = [&](size_t i) { // a river grows from its spring
                    return spring ? width * std::min(1.0f, 0.35f + static_cast<float>(i) / count) : width;
                };
                for (size_t i = 1; i < path.points.size(); ++i) {
                    field.addSegment(path.points[i - 1], path.points[i], widthAt(i - 1), widthAt(i));
                }
                for (const int side : {path.start, path.end}) {
                    if (side < 0) continue;
                    const Direction& d = kRiverDirections[static_cast<size_t>(side)];
                    if ((tile.riverMouths & d.bit) == 0) continue;
                    const SDL_FPoint edge = side == path.end ? path.points.back() : path.points.front();
                    const SDL_FPoint out{edge.x + 0.25f * static_cast<float>(d.dx), edge.y + 0.25f * static_cast<float>(d.dy)};
                    field.addSegment(edge, out, width, width * 1.7f); // cut through the beach as well
                }
            }
        }
    }
}

bool isPlowed(const Tile& tile) {
    return tile.improvement == Colonize::PhysMisc::PlowedField;
}

/**
 * The roads of one tile as smooth lines, in tiles relative to the chunk. Both tiles at an edge
 * compute the same crossing and the same direction there, so a road runs on without a corner.
 */
std::vector<std::vector<SDL_FPoint>> roadPaths(const LayeredMap::ChunkInput& input, int tx, int ty, int firstTileX,
                                               int firstTileY) {
    const Tile& tile = tileAt(input, tx, ty);
    if (tile.hidden || (!tile.roadHub && tile.roadLinks == 0)) return {};
    const SDL_FPoint center{static_cast<float>(tx) + 0.5f, static_cast<float>(ty) + 0.5f};
    if (tile.roadLinks == 0) {
        return {{{center.x - 0.22f, center.y + 0.05f}, center, {center.x + 0.22f, center.y - 0.05f}}};
    }
    struct Crossing {
        SDL_FPoint point;
        SDL_FPoint outward;
    };
    const auto crossing = [&](int k) {
        const auto& d = kRoadDirections[static_cast<size_t>(k)];
        const auto& line = kRoadDirections[static_cast<size_t>(k % 4)]; // same for both tiles
        const int ownerX = firstTileX + tx + (k < 4 ? 0 : d[0]);
        const int ownerY = firstTileY + ty + (k < 4 ? 0 : d[1]);
        const auto dx = static_cast<float>(d[0]);
        const auto dy = static_cast<float>(d[1]);
        // Diagonal roads cross at the corner itself, or they would cut through a third tile
        const float shift = d[0] != 0 && d[1] != 0 ? 0.0f : 0.15f * jitter(ownerX, ownerY, 500 + k % 4);
        const float turn = 0.45f * jitter(ownerX, ownerY, 510 + k % 4);
        const SDL_FPoint out = unit({dx, dy});
        return Crossing{{center.x + 0.5f * dx - shift * static_cast<float>(line[1]),
                         center.y + 0.5f * dy + shift * static_cast<float>(line[0])},
                        {out.x * std::cos(turn) - out.y * std::sin(turn), out.x * std::sin(turn) + out.y * std::cos(turn)}};
    };
    const auto curve = [](SDL_FPoint a, SDL_FPoint fromA, SDL_FPoint b, SDL_FPoint toB) {
        const float distance = std::hypot(b.x - a.x, b.y - a.y);
        std::vector<SDL_FPoint> points;
        constexpr int steps = 16;
        for (int i = 0; i <= steps; ++i) {
            const float t = static_cast<float>(i) / steps;
            const float h1 = t * t * (3.0f - 2.0f * t);
            const float m0 = t * (1.0f - t) * (1.0f - t) * distance;
            const float m1 = t * t * (t - 1.0f) * distance;
            points.push_back({a.x + (b.x - a.x) * h1 + fromA.x * m0 + toB.x * m1,
                              a.y + (b.y - a.y) * h1 + fromA.y * m0 + toB.y * m1});
        }
        return points;
    };
    const auto reversed = [](SDL_FPoint v) { return SDL_FPoint{-v.x, -v.y}; };

    std::vector<int> links;
    for (int k = 0; k < static_cast<int>(kRoadDirections.size()); ++k) {
        if ((tile.roadLinks & (1u << k)) != 0) links.push_back(k);
    }
    // The straightest pair of links is the main road, the others join it in the middle
    int first = -1;
    int second = -1;
    int widest = 1; // neighboring directions would make a hairpin
    for (const int a : links) {
        for (const int b : links) {
            const int turn = std::min(b - a, 8 - (b - a));
            if (b > a && turn > widest) {
                widest = turn;
                first = a;
                second = b;
            }
        }
    }
    std::vector<std::vector<SDL_FPoint>> paths;
    SDL_FPoint middle = center;
    if (first >= 0) {
        const Crossing a = crossing(first);
        const Crossing b = crossing(second);
        paths.push_back(curve(a.point, reversed(a.outward), b.point, b.outward));
        middle = paths.back()[paths.back().size() / 2];
    }
    for (const int k : links) {
        if (k == first || k == second) continue;
        const Crossing c = crossing(k);
        paths.push_back(curve(middle, unit({c.point.x - middle.x, c.point.y - middle.y}), c.point, c.outward));
    }
    return paths;
}

void drawRoads(LineField& field, const LayeredMap::ChunkInput& input, int firstTileX, int firstTileY) {
    for (int ty = -1; ty <= LayeredMap::kChunkTiles; ++ty) {
        for (int tx = -1; tx <= LayeredMap::kChunkTiles; ++tx) {
            for (const auto& path : roadPaths(input, tx, ty, firstTileX, firstTileY)) {
                for (size_t i = 1; i < path.size(); ++i) field.addSegment(path[i - 1], path[i], kRoadWidth, kRoadWidth);
            }
        }
    }
}

/** Distance from the open sea at any point near the chunk (+ on land), in tiles relative to the chunk. */
float seaDistanceAt(const LayeredMap::ChunkInput& input, float x, float y, int firstTileX, int firstTileY) {
    const int tx = static_cast<int>(std::floor(x));
    const int ty = static_cast<int>(std::floor(y));
    const auto cumulative = [](float v) { return 0.5f * std::erfc(-v / (kGroundSoftness * 1.41421356f)); };
    const auto weight = [&](float from, float to, float v) { return cumulative(to - v) - cumulative(from - v); };
    float share = 0.0f;
    for (int j = ty - 1; j <= ty + 1; ++j) {
        for (int i = tx - 1; i <= tx + 1; ++i) {
            const auto left = static_cast<float>(i);
            const auto top = static_cast<float>(j);
            if (tileAt(input, i, j).isLand()) {
                share += weight(left, left + 1.0f, x) * weight(top, top + 1.0f, y);
            }
        }
    }
    const NoisePoint at(static_cast<float>(firstTileX) + x, static_cast<float>(firstTileY) + y);
    float distance = distanceFromShare(irregularCoast(share, at.sample(noiseSet().wobble), at.sample(noiseSet().broad)));
    for (int j = ty - 1; j <= ty + 1; ++j) {
        for (int i = tx - 1; i <= tx + 1; ++i) {
            if (tileAt(input, i, j).settlement == 0) continue;
            distance = smoothMax(distance, settlementGround(x - static_cast<float>(i), y - static_cast<float>(j)));
        }
    }
    return distance;
}

/** Put a straight-alpha sprite on a premultiplied canvas. With `shore`, nothing lands on water. */
void placeSprite(SDLUtil::RgbaImage& canvas, const SDLUtil::RgbaImage& sprite, int left, int top,
                 const std::vector<uint8_t>* shore = nullptr) {
    const int x1 = std::max(0, left);
    const int y1 = std::max(0, top);
    const int x2 = std::min(canvas.width, left + sprite.width);
    const int y2 = std::min(canvas.height, top + sprite.height);
    if (x1 >= x2) return;
    for (int y = y1; y < y2; ++y) {
        const uint8_t* s = sprite.at(x1 - left, y - top);
        uint8_t* d = canvas.at(x1, y);
        for (int x = x1; x < x2; ++x, s += 4, d += 4) {
            int alpha = s[3];
            if (alpha == 0) continue;
            if (shore) {
                const int inland = (*shore)[static_cast<size_t>(y) * static_cast<size_t>(canvas.width) + static_cast<size_t>(x)];
                if (inland < 140) {
                    alpha = alpha * std::max(0, inland - 128) / 12;
                    if (alpha == 0) continue;
                }
            }
            const int rest = 255 - alpha;
            for (int c = 0; c < 3; ++c) {
                d[c] = static_cast<uint8_t>((s[c] * alpha + d[c] * rest + 127) / 255);
            }
            d[3] = static_cast<uint8_t>(alpha + (d[3] * rest + 127) / 255);
        }
    }
}

/** Scattered points with an even distance and no visible rows. Repeats every kTreePatternTiles tiles. */
constexpr int kTreePatternTiles = 16;
constexpr float kTreeDistance = 0.29f; // crowded: the crowns overlap

const std::vector<std::vector<SDL_FPoint>>& treePattern() {
    static const std::vector<std::vector<SDL_FPoint>> pattern = [] {
        constexpr auto size = static_cast<float>(kTreePatternTiles);
        std::vector<std::vector<SDL_FPoint>> tiles(static_cast<size_t>(kTreePatternTiles * kTreePatternTiles));
        const auto tile = [&](int x, int y) -> std::vector<SDL_FPoint>& {
            return tiles[static_cast<size_t>(floorMod(y, kTreePatternTiles) * kTreePatternTiles + floorMod(x, kTreePatternTiles))];
        };
        const auto apart = [&](float a, float b) {
            const float d = std::abs(a - b);
            return std::min(d, size - d);
        };
        for (int n = 0; n < 40000; ++n) {
            const float x = 0.4999f * size * (1.0f + jitter(n, 1, 301));
            const float y = 0.4999f * size * (1.0f + jitter(n, 2, 302));
            const int tx = static_cast<int>(x);
            const int ty = static_cast<int>(y);
            bool free = true;
            for (int j = -1; j <= 1 && free; ++j) {
                for (int i = -1; i <= 1 && free; ++i) {
                    for (const SDL_FPoint& p : tile(tx + i, ty + j)) {
                        if (std::hypot(apart(p.x, x), apart(p.y, y)) < kTreeDistance) free = false;
                    }
                }
            }
            if (free) tile(tx, ty).push_back({x, y});
        }
        for (int y = 0; y < kTreePatternTiles; ++y) {
            for (int x = 0; x < kTreePatternTiles; ++x) {
                for (SDL_FPoint& p : tile(x, y)) p = {p.x - static_cast<float>(x), p.y - static_cast<float>(y)};
            }
        }
        return tiles;
    }();
    return pattern;
}

struct GroundSampler {
    const LayeredMap::Art& art;
    int worldPixelX;
    int worldPixelY;
    float second; // share of the second and third texture version here
    float third;

    Rgb operator()(int type) const {
        const uint8_t* a = art.texel(type, 0, worldPixelX, worldPixelY);
        Rgb color{static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])};
        if (second > 0.0f) {
            const uint8_t* b = art.texel(type, 1, worldPixelX, worldPixelY);
            color = mix(color, {static_cast<float>(b[0]), static_cast<float>(b[1]), static_cast<float>(b[2])}, second);
        }
        if (third > 0.0f) {
            const uint8_t* b = art.texel(type, 2, worldPixelX, worldPixelY);
            color = mix(color, {static_cast<float>(b[0]), static_cast<float>(b[1]), static_cast<float>(b[2])}, third);
        }
        return color;
    }
};

} // namespace

SDLUtil::RgbaImage paintMapChunk(const LayeredMap::Art& art, const LayeredMap::ChunkInput& input,
                                 int chunkX, int chunkY) {
    constexpr int kTiles = LayeredMap::kChunkTiles;
    const int tp = art.tilePixels;
    const int size = tp * kTiles;
    const int firstTileX = chunkX * kTiles;
    const int firstTileY = chunkY * kTiles;
    const NoiseSet& noise = noiseSet();
    const auto weights = makeWeights(tp, kGroundSoftness);
    const auto halfWeights = makeHalfWeights(tp, kGroundSoftness);
    const auto fogWeights = makeWeights(tp, kFogSoftness);

    LineField rivers(tp);
    LineField roads(tp);
    drawRivers(rivers, input, firstTileX, firstTileY);
    drawRoads(roads, input, firstTileX, firstTileY);

    // One screen pixel, in tiles. Keeps borders smooth at small sizes and crisp at large ones.
    const float pixel = 1.0f / static_cast<float>(tp);
    const float lineEdge = std::max(0.010f, 0.7f * pixel);

    SDLUtil::RgbaImage canvas; // premultiplied until the end
    canvas.width = size;
    canvas.height = size;
    canvas.pixels.resize(static_cast<size_t>(size) * static_cast<size_t>(size) * 4);

    // Dry ground: below 128 in the sea and in rivers, above it on land. `coast` leaves out the rivers.
    std::vector<uint8_t> shore(static_cast<size_t>(size) * static_cast<size_t>(size), 255);
    std::vector<uint8_t> coast = shore;
    const auto shoreAt = [&](int x, int y) -> uint8_t& {
        return shore[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)];
    };

    // 1. Ground, beaches and shallow water
    for (int ty = 0; ty < kTiles; ++ty) {
        for (int tx = 0; tx < kTiles; ++tx) {
            std::array<const Tile*, 9> near{};
            bool anyLand = false;
            bool anyWater = false;
            bool anySeaLane = false;
            bool anyRiver = false;
            bool allHidden = true;
            std::array<bool, kLandCount> present{};
            for (int j = 0; j < 3; ++j) {
                for (int i = 0; i < 3; ++i) {
                    const Tile& t = tileAt(input, tx + i - 1, ty + j - 1);
                    near[static_cast<size_t>(j * 3 + i)] = &t;
                    allHidden = allHidden && t.hidden;
                    anyRiver = anyRiver || (t.riverWidth > 0 && t.riverLinks != 0);
                    anySeaLane = anySeaLane || t.ground == kSeaLane;
                    if (t.isLand()) {
                        anyLand = true;
                        present[static_cast<size_t>(t.ground)] = true;
                    } else {
                        anyWater = true;
                    }
                }
            }
            if (!anyLand) {
                for (int py = 0; py < tp; ++py) {
                    std::fill_n(&shoreAt(tx * tp, ty * tp + py), tp, uint8_t{0});
                    std::fill_n(&coast[static_cast<size_t>(ty * tp + py) * static_cast<size_t>(size) + static_cast<size_t>(tx * tp)],
                                tp, uint8_t{0});
                }
            }
            if (allHidden || (!anyLand && !anySeaLane)) continue; // covered later, or open sea
            std::vector<std::array<size_t, 2>> coves; // half columns and rows filled in by a beach
            for (int j = 0; j < 3 && anyLand && anyWater; ++j) {
                for (int i = 0; i < 3; ++i) {
                    const auto corner = coveCorner(input, tx + i - 1, ty + j - 1);
                    if (corner[0] >= 0) {
                        coves.push_back({static_cast<size_t>(i * 2 + corner[0]), static_cast<size_t>(j * 2 + corner[1])});
                    }
                }
            }
            std::array<int, kLandCount> types{};
            int typeCount = 0;
            for (int type = 0; type < kLandCount; ++type) {
                if (present[static_cast<size_t>(type)]) types[static_cast<size_t>(typeCount++)] = type;
            }

            for (int py = 0; py < tp; ++py) {
                const auto& wy = weights[static_cast<size_t>(py)];
                uint8_t* out = canvas.at(tx * tp, ty * tp + py);
                for (int px = 0; px < tp; ++px, out += 4) {
                    const auto& wx = weights[static_cast<size_t>(px)];
                    const float worldX = static_cast<float>(firstTileX + tx) + (static_cast<float>(px) + 0.5f) * pixel;
                    const float worldY = static_cast<float>(firstTileY + ty) + (static_cast<float>(py) + 0.5f) * pixel;
                    const NoisePoint at(worldX, worldY);
                    const float wobble = at.sample(noise.wobble);
                    const float broad = at.sample(noise.broad);
                    const GroundSampler ground{art, (firstTileX + tx) * tp + px, (firstTileY + ty) * tp + py,
                                               smoothStep(at.sample(noise.patchA), 0.1f, 0.9f),
                                               smoothStep(at.sample(noise.patchB), 0.1f, 0.9f)};

                    float land = 0.0f;
                    float seaLane = 0.0f;
                    std::array<float, kLandCount> share{};
                    for (size_t j = 0; j < 3; ++j) {
                        for (size_t i = 0; i < 3; ++i) {
                            const float w = wx[i] * wy[j];
                            const Tile& t = *near[j * 3 + i];
                            if (t.isLand()) {
                                land += w;
                                share[static_cast<size_t>(t.ground)] += w;
                            } else if (t.ground == kSeaLane) {
                                seaLane += w;
                            }
                        }
                    }

                    float shape = land; // `land` stays the plain share, for mixing grounds
                    for (const auto& cove : coves) {
                        shape += halfWeights[static_cast<size_t>(px)][cove[0]] * halfWeights[static_cast<size_t>(py)][cove[1]];
                    }

                    // Distances in tiles. All widths below are tuned for 128 pixels per tile.
                    const bool atWater = anyWater || (anyRiver && !rivers.empty());
                    const int canvasX = tx * tp + px;
                    const int canvasY = ty * tp + py;
                    float fromSea = kFarInland; // + on land
                    float fromWater = kFarInland; // from the sea or a river, + on dry ground
                    float fromRiver = kFarInland;
                    float turf = kFarInland; // + where plants grow
                    float coastal = 0.0f; // 1 at the sea, 0 up the river
                    if (atWater) {
                        if (anyWater) fromSea = anyLand ? distanceFromShare(irregularCoast(shape, wobble, broad)) : -kFarInland;
                        for (size_t k = 0; anyWater && k < near.size(); ++k) {
                            if (near[k]->settlement == 0) continue;
                            const float x = (static_cast<float>(px) + 0.5f) * pixel + 1.0f - static_cast<float>(k % 3);
                            const float y = (static_cast<float>(py) + 0.5f) * pixel + 1.0f - static_cast<float>(k / 3);
                            fromSea = smoothMax(fromSea, settlementGround(x, y) + 0.02f * wobble);
                        }
                        if (anyRiver && !rivers.empty()) {
                            // A river widens into a funnel where it reaches the sea.
                            const float open = 1.0f - std::clamp((shape - 0.5f) / 0.45f, 0.0f, 1.0f);
                            const float line = rivers.at(canvasX, canvasY);
                            if (line < kLineReach) fromRiver = line - kRiverMouthGrowth * open * open + 0.014f * wobble;
                        }
                        fromWater = std::min(fromSea, fromRiver);
                        coastal = 1.0f - smoothStep(fromSea, 0.11f, 0.27f);
                        shoreAt(canvasX, canvasY) = toByte(128.0f + 800.0f * fromWater);
                        coast[static_cast<size_t>(canvasY) * static_cast<size_t>(size) + static_cast<size_t>(canvasX)] =
                            toByte(128.0f + 800.0f * fromSea);
                    }
                    const float landAlpha = smoothStep(fromWater, -0.8f * pixel, 0.8f * pixel);

                    // Transparent part: sea lanes, shallows, rivers and surf over the moving water below
                    Rgb under = art.shallow;
                    float underAlpha = 0.0f;
                    const auto cover = [&](const Rgb& c, float alpha) {
                        const float total = alpha + underAlpha * (1.0f - alpha);
                        if (total > 0.0f) under = mix(under, c, alpha / total);
                        underAlpha = total;
                    };
                    if (atWater && landAlpha < 1.0f) {
                        const float lane = anySeaLane ? 0.65f * smoothStep(seaLane + 0.05f * broad, 0.35f, 0.65f) : 0.0f;
                        if (lane > 0.0f) cover(ground(kSeaLane), lane);
                        const float glow = fromSea < 0.0f ? 1.0f - smoothStep(-fromSea, 0.0f, 0.36f)
                                                          : 1.0f - 0.55f * smoothStep(fromSea, 0.0f, 0.70f);
                        cover(art.shallow, 0.66f * glow);
                        const float depth = -fromWater;
                        if (anyLand && depth < 0.25f) {
                            const float calm = coastal * smoothStep(fromRiver, 0.0f, 0.065f); // no surf across a river mouth
                            cover(mix(art.shallow, ground(kBeach), 0.55f), (1.0f - smoothStep(depth, 0.0f, 0.07f)) * 0.45f * coastal);
                            const NoisePoint second(worldX + 5.3f, worldY + 9.1f);
                            const float breaks = at.sample(noise.coarse);
                            const float bend = second.sample(noise.broad);
                            float foam = softLine(depth, 0.012f, 0.012f, pixel) *
                                         (0.2f + 0.75f * std::clamp(0.5f + 0.28f * breaks, 0.0f, 1.0f));
                            foam += 0.55f * softLine(depth, 0.0625f + 0.023f * bend, 0.010f, pixel) *
                                    smoothStep(second.sample(noise.coarse), 0.0f, 0.8f);
                            foam += 0.28f * softLine(depth, 0.133f + 0.031f * at.sample(noise.patchB), 0.011f, pixel) *
                                    smoothStep(breaks, 0.3f, 1.1f);
                            cover(art.foam, std::clamp(foam * calm, 0.0f, 0.92f));
                        }
                    }

                    Rgb color{};
                    if (landAlpha > 0.0f) {
                        if (typeCount == 1) {
                            color = ground(types[0]);
                        } else {
                            // Each ground pushes back the others; the irregularity moves the border.
                            float total = 0.0f;
                            for (int k = 0; k < typeCount; ++k) {
                                float& s = share[static_cast<size_t>(types[static_cast<size_t>(k)])];
                                const float sign = (types[static_cast<size_t>(k)] & 1) ? 1.0f : -1.0f;
                                s = std::max(0.0f, s / std::max(land, 1e-4f));
                                s = std::max(0.0f, s + sign * (0.08f * wobble + 0.07f * broad) * std::min(1.0f, 4.0f * s) *
                                                          std::min(1.0f, 4.0f * (1.0f - s)));
                                s = s * s;
                                s = s * s;
                                total += s;
                            }
                            for (int k = 0; k < typeCount; ++k) {
                                const int type = types[static_cast<size_t>(k)];
                                const float s = share[static_cast<size_t>(type)] / std::max(total, 1e-6f);
                                if (s < 0.004f) continue;
                                const Rgb c = ground(type);
                                color = {color.r + c.r * s, color.g + c.g * s, color.b + c.b * s};
                            }
                        }
                        if (atWater && fromWater < 0.40f) {
                            // Sand along the sea, a narrow muddy bank along rivers, and a ragged edge of plants
                            const float ice = types[0] == kArctic && typeCount == 1 ? 1.0f : share[kArctic] > 0.5f ? 1.0f : 0.0f;
                            const float ragged = NoisePoint(worldX * 4.0f, worldY * 4.0f).sample(noise.wobble);
                            const float width = beachWidth(at, noise) * coastal * (1.0f - ice) + 0.012f * (1.0f - coastal);
                            turf = fromWater - width + 0.017f * ragged * (0.35f + 0.65f * coastal);
                            Rgb sand = ground(kBeach);
                            sand = scale(sand, 1.0f - 0.30f * (1.0f - smoothStep(fromWater, 0.008f, 0.055f)));
                            sand = mix(art.bank, sand, coastal);
                            sand = scale(sand, 1.0f - 0.38f * smoothStep(turf, -0.04f, 0.0f));
                            color = scale(color, 1.0f - 0.22f * (1.0f - smoothStep(turf, 0.0f, std::max(0.031f, pixel))));
                            color = mix(sand, color, smoothStep(turf, -0.7f * pixel, 0.7f * pixel));
                        }
                    }

                    const float below = underAlpha * (1.0f - landAlpha);
                    out[0] = toByte(color.r * landAlpha + under.r * below);
                    out[1] = toByte(color.g * landAlpha + under.g * below);
                    out[2] = toByte(color.b * landAlpha + under.b * below);
                    out[3] = toByte(255.0f * (landAlpha + below));
                }
            }
        }
    }

    // 3. Hills, mountains and forests. Rows run from north to south, so nearer ones overlap.
    const auto place = [&](int index, int tx, int ty, const std::vector<uint8_t>* clip) {
        if (index < 0 || static_cast<size_t>(index) >= art.sprites.size()) return;
        const auto& sprite = art.sprites[static_cast<size_t>(index)];
        if (!sprite.empty()) placeSprite(canvas, sprite, tx * tp, ty * tp, clip);
    };

    // 2. Fields and roads, below everything that stands on the land
    if (art.field.empty()) {
        for (int ty = 0; ty < kTiles; ++ty) {
            for (int tx = 0; tx < kTiles; ++tx) {
                const Tile& tile = tileAt(input, tx, ty);
                if (!tile.hidden && isPlowed(tile)) place(tile.improvement, tx, ty, &shore);
            }
        }
    } else {
        for (int ty = 0; ty < kTiles; ++ty) {
            for (int tx = 0; tx < kTiles; ++tx) {
                std::array<float, 9> plowed{};
                bool any = false;
                for (int j = 0; j < 3; ++j) {
                    for (int i = 0; i < 3; ++i) {
                        const Tile& near = tileAt(input, tx + i - 1, ty + j - 1);
                        if (near.hidden || !isPlowed(near)) continue;
                        plowed[static_cast<size_t>(j * 3 + i)] = 1.0f;
                        any = true;
                    }
                }
                if (!any) continue;
                for (int py = 0; py < tp; ++py) {
                    uint8_t* out = canvas.at(tx * tp, ty * tp + py);
                    for (int px = 0; px < tp; ++px, out += 4) {
                        const int worldPixelX = (firstTileX + tx) * tp + px;
                        const int worldPixelY = (firstTileY + ty) * tp + py;
                        const uint8_t* texel = art.field.at(floorMod(worldPixelX, art.textureSize), floorMod(worldPixelY, art.textureSize));
                        if (texel[3] == 0) continue;
                        float share = 0.0f;
                        for (size_t j = 0; j < 3; ++j) {
                            for (size_t i = 0; i < 3; ++i) {
                                share += plowed[j * 3 + i] * weights[static_cast<size_t>(px)][i] * weights[static_cast<size_t>(py)][j];
                            }
                        }
                        const NoisePoint at((static_cast<float>(worldPixelX) + 0.5f) * pixel, (static_cast<float>(worldPixelY) + 0.5f) * pixel);
                        share += 0.05f * at.sample(noise.wobble) + 0.05f * at.sample(noise.broad);
                        const float dry = static_cast<float>(shoreAt(tx * tp + px, ty * tp + py)) - 128.0f;
                        const float alpha = static_cast<float>(texel[3]) / 255.0f * smoothStep(share, 0.46f, 0.62f) *
                                            smoothStep(dry, 20.0f, 50.0f); // a green strip stays along the water
                        if (alpha <= 0.0f) continue;
                        for (int c = 0; c < 3; ++c) {
                            out[c] = toByte(static_cast<float>(out[c]) * (1.0f - alpha) + static_cast<float>(texel[c]) * alpha);
                        }
                    }
                }
            }
        }
    }
    const auto paintRoads = [&](bool onlyRelief) {
        if (roads.empty()) return;
        for (int y = 0; y < size; ++y) {
            const float worldY = static_cast<float>(firstTileY) + (static_cast<float>(y) + 0.5f) * pixel;
            uint8_t* out = canvas.at(0, y);
            for (int x = 0; x < size; ++x, out += 4) {
                float distance = roads.at(x, y);
                if (distance > 0.1f || (onlyRelief && tileAt(input, x / tp, y / tp).relief < 0)) continue;
                const float worldX = static_cast<float>(firstTileX) + (static_cast<float>(x) + 0.5f) * pixel;
                distance += 0.010f * NoisePoint(worldX, worldY).sample(noise.wobble);
                const float alpha = 1.0f - smoothStep(distance, -lineEdge, lineEdge);
                if (alpha <= 0.0f) continue;
                Rgb road = mix(art.roadLight, art.roadDark, smoothStep(distance, -0.035f, 0.0f));
                if (!art.road.empty()) {
                    const uint8_t* texel = art.road.at(floorMod(firstTileX * tp + x, art.textureSize),
                                                       floorMod(firstTileY * tp + y, art.textureSize));
                    road = scale({static_cast<float>(texel[0]), static_cast<float>(texel[1]), static_cast<float>(texel[2])},
                                 1.0f - 0.12f * smoothStep(distance, -0.035f, -0.010f) - 0.38f * smoothStep(distance, -0.014f, -0.004f));
                }
                out[0] = toByte(static_cast<float>(out[0]) * (1.0f - alpha) + road.r * alpha);
                out[1] = toByte(static_cast<float>(out[1]) * (1.0f - alpha) + road.g * alpha);
                out[2] = toByte(static_cast<float>(out[2]) * (1.0f - alpha) + road.b * alpha);
                out[3] = toByte(static_cast<float>(out[3]) * (1.0f - alpha) + 255.0f * alpha);
            }
        }
    };
    paintRoads(false);

    const auto placeClumpAt = [&](size_t kind, uint32_t pick, float cx, float cy, float tiles,
                                  const std::vector<uint8_t>* clip) {
        const auto& versions = art.clumps[kind];
        const auto& sizes = versions[pick % versions.size()];
        const auto step = static_cast<size_t>(std::lround((tiles - kClumpSizes.front()) / kClumpSizeStep));
        const auto& sprite = sizes[std::min(step, sizes.size() - 1)];
        placeSprite(canvas, sprite,
                    static_cast<int>(std::lround(cx * static_cast<float>(tp) - 0.5f * static_cast<float>(sprite.width))),
                    static_cast<int>(std::lround(cy * static_cast<float>(tp) - 0.5f * static_cast<float>(sprite.height))),
                    clip);
    };
    const auto placeClump = [&](size_t kind, int tx, int ty) {
        const int wx = firstTileX + tx;
        const int wy = firstTileY + ty;
        // Clumps lean over neighbouring land a little, but stay clear of water.
        const auto margin = [&](int dx, int dy) { return tileAt(input, tx + dx, ty + dy).isLand() ? -0.09f : 0.11f; };
        const float west = margin(-1, 0);
        const float east = margin(1, 0);
        const float north = margin(0, -1);
        const float south = margin(0, 1);
        const float left = static_cast<float>(tx) + west;
        const float top = static_cast<float>(ty) + north;
        const float width = 1.0f - west - east;
        const float height = 1.0f - north - south;
        const float size = std::min({width, height, kClumpSizes.back()});
        const float slackX = width - size + 0.10f;
        const float slackY = height - size + 0.10f;
        placeClumpAt(kind, hash(wx, wy, 30),
                     left + 0.5f * width + 0.5f * slackX * jitter(wx, wy, 31) * (west < 0.0f && east < 0.0f ? 1.0f : 0.3f),
                     top + 0.5f * height + 0.5f * slackY * jitter(wx, wy, 32) * (north < 0.0f && south < 0.0f ? 1.0f : 0.3f),
                     size, &shore);
    };
    // What stands on the land is collected first and drawn from north to south
    struct Standing {
        float foot;
        std::function<void()> draw;
    };
    std::vector<Standing> standing;
    const auto plantForest = [&](int tx, int ty) {
        struct Tree {
            float x; // middle of the picture
            float y;
            float scale;
            size_t picture;
        };
        const int wx = firstTileX + tx;
        const int wy = firstTileY + ty;
        std::vector<RiverPath> rivers;
        std::vector<std::vector<SDL_FPoint>> tracks;
        for (int j = ty - 1; j <= ty + 1; ++j) {
            for (int i = tx - 1; i <= tx + 1; ++i) {
                auto lines = roadPaths(input, i, j, firstTileX, firstTileY);
                std::move(lines.begin(), lines.end(), std::back_inserter(tracks));
                if (tileAt(input, i, j).riverLinks == 0) continue;
                auto paths = riverPaths(input, i, j, firstTileX, firstTileY);
                std::move(paths.begin(), paths.end(), std::back_inserter(rivers));
            }
        }
        // A tree may lean over the next forest, a little over open land, and not over water.
        const auto lean = [&](int dx, int dy) {
            const Tile& next = tileAt(input, tx + dx, ty + dy);
            return !next.isLand() ? -0.08f : next.forest >= 0 ? 0.5f : 0.10f;
        };
        const float left = static_cast<float>(tx) - lean(-1, 0);
        const float right = static_cast<float>(tx) + 1.0f + lean(1, 0);
        const float top = static_cast<float>(ty) - lean(0, -1);
        const float bottom = static_cast<float>(ty) + 1.0f + lean(0, 1);
        std::vector<Tree> trees;
        const auto fits = [&](const Tree& tree) {
            const float halfWidth = 0.5f * tree.scale * art.trees[tree.picture].width;
            const float halfHeight = 0.5f * tree.scale * art.trees[tree.picture].height;
            const auto inland = [&](float x, float y) { return seaDistanceAt(input, x, y, firstTileX, firstTileY); };
            if (inland(tree.x - 0.5f * halfWidth, tree.y + halfHeight) < 0.10f ||
                inland(tree.x + 0.5f * halfWidth, tree.y + halfHeight) < 0.10f ||
                inland(tree.x - halfWidth, tree.y) < 0.05f || inland(tree.x + halfWidth, tree.y) < 0.05f ||
                inland(tree.x, tree.y - halfHeight) < 0.05f) {
                return false;
            }
            for (const RiverPath& path : rivers) {
                for (const SDL_FPoint& p : path.points) {
                    if (std::hypot((p.x - tree.x) / (halfWidth + 0.02f), (p.y - tree.y) / (halfHeight + 0.03f)) < 1.0f) return false;
                }
            }
            for (const auto& track : tracks) { // the crown may touch the edge of a road
                for (const SDL_FPoint& p : track) {
                    if (std::hypot((p.x - tree.x) / halfWidth, (p.y - tree.y) / halfHeight) < 1.0f) return false;
                }
            }
            return std::none_of(trees.begin(), trees.end(), [&](const Tree& other) {
                return std::hypot(other.x - tree.x, other.y - tree.y) < 0.13f * (other.scale + tree.scale);
            });
        };
        // The largest size up to `scale` that has room, near the wanted place
        const auto plant = [&](Tree tree) {
            const SDL_FPoint wanted{tree.x, tree.y};
            // Trees pushed in from the border do not line up along it
            const auto hundredths = [](float v) { return static_cast<int>(std::lround(v * 100.0f)); };
            const float insetX = 0.09f * (1.0f + jitter(wx, wy, 1000 + hundredths(wanted.y - top)));
            const float insetY = 0.09f * (1.0f + jitter(wx, wy, 2000 + hundredths(wanted.x - left)));
            for (; tree.scale >= kClumpSizes.front(); tree.scale -= kClumpSizeStep) {
                const float halfWidth = 0.5f * tree.scale * art.trees[tree.picture].width;
                const float halfHeight = 0.5f * tree.scale * art.trees[tree.picture].height;
                if (2.0f * (halfWidth + insetX) > right - left || 2.0f * (halfHeight + insetY) > bottom - top) continue;
                tree.x = std::clamp(wanted.x, left + halfWidth + insetX, right - halfWidth - insetX);
                tree.y = std::clamp(wanted.y, top + halfHeight + insetY, bottom - halfHeight - insetY);
                if (fits(tree)) return tree;
            }
            tree.scale = 0.0f;
            return tree;
        };
        const int type = tileAt(input, tx, ty).ground;
        const auto& kinds = art.treesFor(type);
        // Leafy trees and pines stand mixed everywhere, as in the original forest sprites
        const auto pick = [&](int n) {
            const size_t first = hash(wx, wy, 330) % kinds.size() + static_cast<size_t>(n);
            if (&kinds != &art.commonTrees) return kinds[first % kinds.size()]; // all kinds in turn: an even mix
            const bool pine = (hash(wx, wy, 320 + n) & 1u) != 0;
            for (size_t k = 0; k < kinds.size(); ++k) {
                const size_t index = kinds[(first + k) % kinds.size()];
                if (art.trees[index].pine == pine) return index;
            }
            return kinds[first % kinds.size()];
        };
        const auto& points = treePattern()[static_cast<size_t>(floorMod(wy, kTreePatternTiles) * kTreePatternTiles +
                                                               floorMod(wx, kTreePatternTiles))];
        int n = 0;
        for (const SDL_FPoint& p : points) {
            const float scale = 0.96f + 0.16f * jitter(wx, wy, 340 + n);
            const Tree tree = plant({static_cast<float>(tx) + p.x, static_cast<float>(ty) + p.y, scale, pick(n)});
            if (tree.scale > 0.0f) trees.push_back(tree);
            ++n;
        }
        // Every forest tile must look like one: fill up where water or chance left it bare
        const size_t enough = rivers.empty() && tracks.empty() ? 7 : 8;
        for (; trees.size() < enough && n < 20; ++n) {
            Tree best{0.0f, 0.0f, 0.0f, 0};
            for (int k = 0; k < 24; ++k) {
                const Tree tree = plant({static_cast<float>(tx) + 0.5f + 0.5f * jitter(wx, wy, 400 + 40 * n + k),
                                         static_cast<float>(ty) + 0.5f + 0.5f * jitter(wy, wx, 400 + 40 * n + k), 0.84f, pick(n)});
                if (tree.scale > best.scale) best = tree;
            }
            if (best.scale > 0.0f) trees.push_back(best);
        }
        for (const Tree& tree : trees) {
            standing.push_back({tree.y + 0.5f * tree.scale * art.trees[tree.picture].height, [&, tree] {
                                    const auto step = static_cast<size_t>(
                                        std::max(0L, std::lround((tree.scale - kClumpSizes.front()) / kClumpSizeStep)));
                                    const auto& sizes = art.trees[tree.picture].sizes;
                                    const auto& sprite = sizes[std::min(step, sizes.size() - 1)];
                                    placeSprite(canvas, sprite,
                                                static_cast<int>(std::lround(tree.x * static_cast<float>(tp))) - sprite.width / 2,
                                                static_cast<int>(std::lround(tree.y * static_cast<float>(tp))) - sprite.height / 2,
                                                &coast);
                                }});
        }
    };
    for (int ty = -1; ty <= kTiles; ++ty) {
        for (int tx = -1; tx <= kTiles; ++tx) {
            const Tile& tile = tileAt(input, tx, ty);
            if (tile.hidden) continue;
            const float row = static_cast<float>(ty) + 0.95f; // where hills and mountains stand
            const bool singleTrees = !art.treesFor(tile.ground).empty();
            if (tile.forest >= 0 && (tile.relief < 0 || !singleTrees)) { // a hill or mountain hides the trees
                if (!singleTrees) standing.push_back({row, [&, tx, ty] {
                                                               if (art.clumps[0].empty()) place(tile.forest, tx, ty, &shore);
                                                               else placeClump(0, tx, ty);
                                                           }});
                else plantForest(tx, ty);
            }
            if (tile.ground == kScrub && tile.forest < 0 && tile.relief < 0 && !art.cactus.empty()) {
                const auto paths = riverPaths(input, tx, ty, firstTileX, firstTileY);
                const auto tracks = roadPaths(input, tx, ty, firstTileX, firstTileY);
                const int wx = firstTileX + tx;
                const int wy = firstTileY + ty;
                // Grows on dry ground, but may stand in front of a river. Mouths stay open.
                const auto isDry = [&](float x, float foot) {
                    for (const auto& track : tracks) {
                        if (std::any_of(track.begin(), track.end(), [&](const SDL_FPoint& p) {
                                return std::hypot(p.x - x, p.y - foot) <= 0.5f * kRoadWidth + 0.03f;
                            })) {
                            return false;
                        }
                    }
                    const float sea = seaDistanceAt(input, x, foot, firstTileX, firstTileY);
                    const float bank = 0.5f * riverWidth(tile) + (sea < 0.5f ? 0.18f : 0.04f);
                    return sea > 0.10f && std::none_of(paths.begin(), paths.end(), [&](const RiverPath& path) {
                        return std::any_of(path.points.begin(), path.points.end(), [&](const SDL_FPoint& p) {
                            return std::hypot(p.x - x, p.y - foot) <= bank;
                        });
                    });
                };
                struct Plant {
                    float x;
                    float foot;
                    size_t variant;
                };
                std::vector<Plant> plants;
                const size_t first = hash(wx, wy, 180) % art.cactus.size();
                for (int attempt = 0; attempt < 40 && plants.size() < 5; ++attempt) {
                    const float x = static_cast<float>(tx) + 0.5f + 0.37f * jitter(wx, wy, 200 + 2 * attempt);
                    const float foot = static_cast<float>(ty) + 0.62f + 0.31f * jitter(wx, wy, 201 + 2 * attempt);
                    const bool free = std::none_of(plants.begin(), plants.end(), [&](const Plant& other) {
                        return std::hypot((other.x - x) / 0.34f, (other.foot - foot) / 0.27f) < 1.0f;
                    });
                    if (free && isDry(x, foot)) plants.push_back({x, foot, (first + plants.size()) % art.cactus.size()});
                }
                std::sort(plants.begin(), plants.end(), [](const Plant& a, const Plant& b) { return a.foot < b.foot; });
                for (const Plant& plant : plants) {
                    standing.push_back({plant.foot, [&, plant] {
                                            const auto& sprite = art.cactus[plant.variant];
                                            placeSprite(canvas, sprite,
                                                        static_cast<int>(std::lround(plant.x * static_cast<float>(tp))) - sprite.width / 2,
                                                        static_cast<int>(std::lround(plant.foot * static_cast<float>(tp))) - sprite.height,
                                                        &coast);
                                        }});
                }
            }
            if (tile.relief >= 0) {
                const size_t kind = tile.relief >= Colonize::PhysBase::Hill ? 1 : 2;
                standing.push_back({row, [&, kind, tx, ty] {
                                        if (art.clumps[kind].empty()) place(tile.relief, tx, ty, &shore);
                                        else placeClump(kind, tx, ty);
                                    }});
            }
        }
    }
    std::stable_sort(standing.begin(), standing.end(), [](const Standing& a, const Standing& b) { return a.foot < b.foot; });
    for (const Standing& item : standing) item.draw();
    paintRoads(true); // the passes over hills and mountains

    // 4. Rocks where the beach is narrow, tufts of grass where it is wide
    for (int ty = -1; ty <= kTiles; ++ty) {
        for (int tx = -1; tx <= kTiles; ++tx) {
            const Tile& tile = tileAt(input, tx, ty);
            if (tile.hidden || !tile.isLand() || tile.ground == kArctic || tile.riverLinks != 0) continue;
            const int wx = firstTileX + tx;
            const int wy = firstTileY + ty;
            const Direction& side = kRiverDirections[hash(wx, wy, 40) % kRiverDirections.size()];
            const int seaX = tx + side.dx;
            const int seaY = ty + side.dy;
            if (seaX < -1 || seaY < -1 || seaX > kTiles || seaY > kTiles) continue; // too far to be seen here
            if (tileAt(input, seaX, seaY).isLand()) continue;
            const float along = 0.3f * jitter(wx, wy, 41);
            const auto dx = static_cast<float>(side.dx);
            const auto dy = static_cast<float>(side.dy);
            const auto pointAt = [&](float out) {
                return SDL_FPoint{static_cast<float>(tx) + 0.5f + dx * out + (side.dx != 0 ? 0.0f : along),
                                  static_cast<float>(ty) + 0.5f + dy * out + (side.dy != 0 ? 0.0f : along)};
            };
            const auto isDry = [&](float out) {
                const SDL_FPoint p = pointAt(out);
                return seaDistanceAt(input, p.x, p.y, firstTileX, firstTileY) > 0.0f;
            };
            float dry = 0.0f; // steps from the middle of the tile to the sea
            float wet = 0.95f;
            if (!isDry(dry) || isDry(wet)) continue;
            for (int i = 0; i < 8; ++i) {
                const float middle = 0.5f * (dry + wet);
                (isDry(middle) ? dry : wet) = middle;
            }
            SDL_FPoint p = pointAt(dry);
            const float width = beachWidth(NoisePoint(static_cast<float>(firstTileX) + p.x, static_cast<float>(firstTileY) + p.y), noise);
            const uint32_t pick = hash(wx, wy, 42);
            const size_t kind = width >= 0.0625f ? 2 : (pick & 1u);
            const auto& versions = art.shoreDetails[kind];
            if (versions.empty()) continue;
            if (kind == 2) p = pointAt(dry - 1.05f * width);
            const auto& sprite = versions[(pick >> 4) % versions.size()];
            placeSprite(canvas, sprite,
                        static_cast<int>(std::lround(p.x * static_cast<float>(tp))) - sprite.width / 2,
                        static_cast<int>(std::lround(p.y * static_cast<float>(tp) - 0.7f * static_cast<float>(sprite.height))));
        }
    }

    // 5. Mines, resources and rumours
    for (int ty = 0; ty < kTiles; ++ty) {
        for (int tx = 0; tx < kTiles; ++tx) {
            const Tile& tile = tileAt(input, tx, ty);
            if (tile.hidden) continue;
            if (!isPlowed(tile)) place(tile.improvement, tx, ty, &shore);
            place(tile.resource, tx, ty, nullptr);
        }
    }

    // 6. Unexplored land
    for (int ty = 0; ty < kTiles; ++ty) {
        for (int tx = 0; tx < kTiles; ++tx) {
            bool anyHidden = false;
            for (int j = -1; j <= 1; ++j) {
                for (int i = -1; i <= 1; ++i) anyHidden = anyHidden || tileAt(input, tx + i, ty + j).hidden;
            }
            if (!anyHidden) continue;
            for (int py = 0; py < tp; ++py) {
                uint8_t* out = canvas.at(tx * tp, ty * tp + py);
                for (int px = 0; px < tp; ++px, out += 4) {
                    float hidden = 0.0f;
                    for (int j = 0; j < 3; ++j) {
                        for (int i = 0; i < 3; ++i) {
                            if (tileAt(input, tx + i - 1, ty + j - 1).hidden) {
                                hidden += fogWeights[static_cast<size_t>(px)][static_cast<size_t>(i)] *
                                          fogWeights[static_cast<size_t>(py)][static_cast<size_t>(j)];
                            }
                        }
                    }
                    const float worldX = static_cast<float>(firstTileX + tx) + (static_cast<float>(px) + 0.5f) * pixel;
                    const float worldY = static_cast<float>(firstTileY + ty) + (static_cast<float>(py) + 0.5f) * pixel;
                    const NoisePoint at(worldX, worldY);
                    if (hidden < 0.999f) {
                        hidden += (0.04f * at.sample(noise.wobble) + 0.04f * at.sample(noise.broad)) *
                                  std::min(1.0f, 5.0f * hidden) * std::min(1.0f, 5.0f * (1.0f - hidden));
                    }
                    const float alpha = smoothStep(hidden, 0.38f, 0.56f);
                    if (alpha <= 0.0f) continue;
                    const GroundSampler ground{art, (firstTileX + tx) * tp + px, (firstTileY + ty) * tp + py,
                                               smoothStep(at.sample(noise.patchA), 0.1f, 0.9f),
                                               smoothStep(at.sample(noise.patchB), 0.1f, 0.9f)};
                    const Rgb fog = ground(kUnexplored);
                    out[0] = toByte(static_cast<float>(out[0]) * (1.0f - alpha) + fog.r * alpha);
                    out[1] = toByte(static_cast<float>(out[1]) * (1.0f - alpha) + fog.g * alpha);
                    out[2] = toByte(static_cast<float>(out[2]) * (1.0f - alpha) + fog.b * alpha);
                    out[3] = toByte(static_cast<float>(out[3]) * (1.0f - alpha) + 255.0f * alpha);
                }
            }
        }
    }

    // SDL blends straight alpha. Fully clear pixels get the shallow color, so filtering adds no dark rim.
    for (size_t i = 0; i < canvas.pixels.size(); i += 4) {
        uint8_t* p = canvas.pixels.data() + i;
        const int alpha = p[3];
        if (alpha == 255) continue;
        if (alpha == 0) {
            p[0] = toByte(art.shallow.r);
            p[1] = toByte(art.shallow.g);
            p[2] = toByte(art.shallow.b);
            continue;
        }
        for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>(std::min(255, (p[c] * 255 + alpha / 2) / alpha));
    }
    return canvas;
}

// ---------------------------------------------------------------------------
// Reading the map
// ---------------------------------------------------------------------------

LayeredMap::ChunkInput LayeredMap::readTiles(const GameState& gameState, int chunkX, int chunkY,
                                             uint8_t playerMask, bool resources) {
    ChunkInput input{};
    const int mapW = gameState.getMapWidth();
    const int mapH = gameState.getMapHeight();
    const auto inside = [&](int x, int y) { return x >= 0 && x < mapW && y >= 0 && y < mapH; };
    const auto isSea = [&](int x, int y) {
        const uint8_t terrain = gameState.getTile(0, x, y).full;
        return !TileRenderer::isArcticTile(terrain, y, mapH) &&
               (terrain & Colonize::TerrainFeature::Sea) == Colonize::TerrainFeature::Sea;
    };

    for (int j = 0; j < kInputTiles; ++j) {
        for (int i = 0; i < kInputTiles; ++i) {
            Tile& tile = input[static_cast<size_t>(j * kInputTiles + i)];
            const int x = chunkX * kChunkTiles + i - kMargin;
            const int y = chunkY * kChunkTiles + j - kMargin;
            // Beyond the edge of the map the last row or column simply continues.
            const int nearX = std::clamp(x, 0, mapW - 1);
            const int nearY = std::clamp(y, 0, mapH - 1);
            const uint8_t terrain = gameState.getTile(0, nearX, nearY).full;
            tile.ground = static_cast<int8_t>(TileRenderer::getTerrainTileIndex(terrain, nearY, mapH));
            tile.hidden = playerMask != 0 && (gameState.getTile(3, nearX, nearY).full & playerMask) == 0 ? 1 : 0;
            if (!inside(x, y)) continue;

            for (const int index : TileRenderer::getPhysSpriteIndices(gameState, x, y)) {
                if (index >= Colonize::PhysBase::Forest) {
                    tile.forest = static_cast<int16_t>(index);
                } else if (index >= Colonize::PhysBase::Mountain) {
                    tile.relief = static_cast<int16_t>(index);
                } else {
                    tile.riverWidth = index < Colonize::PhysBase::SmallRiver ? 2 : 1;
                    tile.riverLinks = static_cast<uint8_t>(index & 0x0F);
                    for (const Direction& d : kRiverDirections) {
                        if ((tile.riverLinks & d.bit) != 0 && inside(x + d.dx, y + d.dy) && isSea(x + d.dx, y + d.dy)) {
                            tile.riverMouths |= d.bit;
                        }
                    }
                }
            }
            for (const int index : RoadRenderer::getRoadSpriteIndices(gameState, x, y)) {
                if (index == Colonize::PhysRoad::Isolated) {
                    tile.roadHub = 1;
                } else if (index >= Colonize::PhysRoad::North && index <= Colonize::PhysRoad::NorthWest) {
                    tile.roadLinks |= static_cast<uint8_t>(1u << (index - Colonize::PhysRoad::North));
                }
            }
            tile.improvement = static_cast<int16_t>(TileRenderer::getImprovementSpriteIndex(gameState, x, y));
            if (resources) {
                tile.resource = static_cast<int16_t>(TileRenderer::getResourceSpriteIndex(gameState, x, y));
            }
        }
    }
    const auto addSettlement = [&](int x, int y) {
        const int i = x - chunkX * kChunkTiles + kMargin;
        const int j = y - chunkY * kChunkTiles + kMargin;
        if (i < 0 || j < 0 || i >= kInputTiles || j >= kInputTiles) return;
        Tile& tile = input[static_cast<size_t>(j * kInputTiles + i)];
        if (tile.isLand() && !tile.hidden) tile.settlement = 1;
    };
    for (const auto& colony : gameState.getColonies()) addSettlement(colony.x, colony.y);
    for (const auto& village : gameState.getTribes()) addSettlement(village.x, village.y);
    return input;
}

// ---------------------------------------------------------------------------
// Chunk cache
// ---------------------------------------------------------------------------

LayeredMap::LayeredMap() {
    const int count = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 8);
    for (int i = 0; i < count; ++i) {
        _workers.emplace_back([this] { workerLoop(); });
    }
}

LayeredMap::~LayeredMap() {
    {
        const std::lock_guard lock(_mutex);
        _stopping = true;
        _jobs.clear();
    }
    _wake.notify_all();
    for (auto& worker : _workers) worker.join();
    clear();
}

void LayeredMap::clear() {
    {
        const std::lock_guard lock(_mutex);
        _jobs.clear();
        _results.clear();
        ++_generation;
    }
    for (auto& [key, chunk] : _chunks) {
        if (chunk.texture) SDL_DestroyTexture(chunk.texture);
    }
    _chunks.clear();
    _art.clear();
    for (SDL_Texture*& texture : _water) {
        if (texture) SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    _waterTilePixels = 0;
}

void LayeredMap::workerLoop() {
    std::unique_lock lock(_mutex);
    while (true) {
        _wake.wait(lock, [this] { return _stopping || !_jobs.empty(); });
        if (_stopping) return;
        Job job = std::move(_jobs.front());
        _jobs.pop_front();
        ++_running;
        lock.unlock();
        Result result{job.key, job.input, paintMapChunk(*job.art, job.input, job.key.x, job.key.y), job.generation};
        lock.lock();
        --_running;
        if (result.generation == _generation) _results.push_back(std::move(result));
        _finished.notify_all();
    }
}

std::shared_ptr<const LayeredMap::Art> LayeredMap::getArt(AssetManager& assetManager, int tilePixels) {
    if (const auto it = _art.find(tilePixels); it != _art.end()) return it->second;

    const auto terrain = assetManager.loadSpriteSheet("TERRAIN.SS");
    const auto phys = assetManager.loadSpriteSheet("PHYS0.SS");
    if (!terrain || !terrain->data || !phys || !phys->data) return nullptr;
    const std::string& root = assetManager.getHdArtPath();

    auto art = std::make_shared<Art>();
    art->tilePixels = tilePixels;
    art->textureSize = tilePixels * kTextureTiles;

    for (int v = 1; v <= kCactusVariants; ++v) {
        const auto hd = HdArt::loadMapArt(root, "cactus", v);
        if (!hd) continue;
        const float factor = static_cast<float>(tilePixels) / kCactusTilePixels;
        art->cactus.push_back(
            SDLUtil::resizeImage(*hd, std::max(1, static_cast<int>(std::lround(static_cast<float>(hd->width) * factor))),
                                 std::max(1, static_cast<int>(std::lround(static_cast<float>(hd->height) * factor)))));
    }
    const auto groundName = [&](int type) {
        return kGroundNames[static_cast<size_t>(type == kScrub && !art->cactus.empty() ? 1 : type)];
    };

    parallelFor(kGroundCount, [&](int type) {
        auto& versions = art->ground[static_cast<size_t>(type)];
        Channels first;
        for (int v = 0; v < kVariants; ++v) {
            auto& version = versions[static_cast<size_t>(v)];
            if (const auto hd = HdArt::loadMapArt(root, groundName(type), v + 1);
                hd && (v == 0 || !versions[0].empty())) {
                version = makeSeamless(SDLUtil::resizeImage(*hd, art->textureSize, art->textureSize));
                if (v == 0) first = measure(version);
                else matchColors(version, first);
                continue;
            }
            if (v > 0) {
                version = deriveVariant(versions[0], v);
                continue;
            }
            if (type == kBeach) { // plain sand in the color of the desert, with a little grain
                Rgb sand = measure(originalSprite(assetManager, terrain.get(), 1, false)).mean;
                sand = mix(sand, {255.0f, 255.0f, 255.0f}, 0.12f);
                version.width = art->textureSize;
                version.height = art->textureSize;
                version.pixels.resize(static_cast<size_t>(art->textureSize) * static_cast<size_t>(art->textureSize) * 4);
                for (int y = 0; y < version.height; ++y) {
                    for (int x = 0; x < version.width; ++x) {
                        const Rgb c = scale(sand, 1.0f + 0.05f * jitter(x, y, 50));
                        uint8_t* o = version.at(x, y);
                        o[0] = toByte(c.r);
                        o[1] = toByte(c.g);
                        o[2] = toByte(c.b);
                        o[3] = 255;
                    }
                }
                first = measure(version);
                continue;
            }
            if (type == kSeaLane) {
                if (const auto ocean = HdArt::loadMapArt(root, kGroundNames[kOcean], 1)) {
                    // Painted sea without a painted sea lane: a lighter sea fits better than pixel art.
                    version = makeSeamless(SDLUtil::resizeImage(*ocean, art->textureSize, art->textureSize));
                    for (size_t i = 0; i < version.pixels.size(); ++i) {
                        if (i % 4 != 3) version.pixels[i] = toByte(static_cast<float>(version.pixels[i]) * 1.08f + 4.0f);
                    }
                    first = measure(version);
                    continue;
                }
            }
            const auto tile = type == kUnexplored
                                  ? originalSprite(assetManager, phys.get(), Colonize::PhysMisc::FogOfWar, false)
                                  : originalSprite(assetManager, terrain.get(), static_cast<size_t>(type), false);
            const auto enlarged = SDLUtil::resizeImageNearest(tile, tilePixels, tilePixels);
            version.width = art->textureSize;
            version.height = art->textureSize;
            version.pixels.resize(static_cast<size_t>(art->textureSize) * static_cast<size_t>(art->textureSize) * 4);
            if (!enlarged.empty()) {
                for (int y = 0; y < version.height; ++y) {
                    for (int x = 0; x < version.width; x += tilePixels) {
                        std::copy_n(enlarged.at(0, y % tilePixels), static_cast<size_t>(tilePixels) * 4, version.at(x, y));
                    }
                }
            }
            first = measure(version);
        }
    });

    art->sprites.resize(phys->data->getSpriteCount());
    parallelFor(static_cast<int>(art->sprites.size()), [&](int i) {
        const auto index = static_cast<size_t>(i);
        const bool used = (i >= Colonize::PhysBase::Mountain && i < Colonize::PhysBase::Road) ||
                          (i >= Colonize::PhysBase::Resource && i <= Colonize::PhysSpecial::LostCityRumour) ||
                          i == Colonize::PhysMisc::PlowedField;
        if (!used) return;
        const auto& sprite = phys->data->getSprite(index);
        const int width = std::max(1, sprite.getWidth() * tilePixels / 16);
        const int height = std::max(1, sprite.getHeight() * tilePixels / 16);
        if (const auto hd = HdArt::loadSprite(root, "PHYS0.SS", index)) {
            art->sprites[index] = SDLUtil::resizeImage(*hd, width, height);
        } else {
            art->sprites[index] =
                SDLUtil::resizeImageNearest(originalSprite(assetManager, phys.get(), index, true), width, height);
        }
    });

    const auto loadTexture = [&](const std::string& name) {
        const auto hd = HdArt::loadMapArt(root, name, 1);
        return hd ? SDLUtil::resizeImage(*hd, art->textureSize, art->textureSize) : SDLUtil::RgbaImage{};
    };
    art->road = loadTexture("road");
    art->field = loadTexture("field");

    const auto loadTrees = [&](const std::string& name, bool pine, std::vector<size_t>& kinds) {
        for (int v = 1; v <= kTreeVariants; ++v) {
            const auto hd = HdArt::loadMapArt(root, name, v);
            if (!hd) continue;
            kinds.push_back(art->trees.size());
            auto& tree = art->trees.emplace_back();
            tree.pine = pine;
            tree.width = static_cast<float>(hd->width) / kClumpPixels;
            tree.height = static_cast<float>(hd->height) / kClumpPixels;
            tree.sizes.resize(kClumpSizes.size());
            parallelFor(static_cast<int>(tree.sizes.size()), [&](int i) {
                const auto index = static_cast<size_t>(i);
                const float pixels = kClumpSizes[index] * static_cast<float>(tilePixels);
                tree.sizes[index] = SDLUtil::resizeImage(*hd, std::max(1, static_cast<int>(std::lround(tree.width * pixels))),
                                                         std::max(1, static_cast<int>(std::lround(tree.height * pixels))));
            });
        }
    };
    loadTrees("leafy", false, art->commonTrees);
    loadTrees("pine", true, art->commonTrees);
    for (size_t type = 0; type < static_cast<size_t>(kLandCount); ++type) {
        loadTrees(std::string("tree_") + kGroundNames[type], false, art->treesOnGround[type]);
    }

    constexpr std::array<const char*, 3> clumpNames = {"forest", "hill", "mountain"};
    for (size_t kind = 0; kind < clumpNames.size(); ++kind) {
        for (int v = 1; v <= kVariants; ++v) {
            const auto hd = HdArt::loadMapArt(root, clumpNames[kind], v);
            if (!hd) continue;
            auto& sizes = art->clumps[kind].emplace_back(kClumpSizes.size());
            parallelFor(static_cast<int>(sizes.size()), [&](int i) {
                const auto index = static_cast<size_t>(i);
                const int side = std::max(1, static_cast<int>(std::lround(kClumpSizes[index] * static_cast<float>(tilePixels))));
                sizes[index] = SDLUtil::resizeImage(*hd, side, side);
            });
        }
    }

    constexpr std::array<const char*, 3> detailNames = {"rock", "boulder", "tuft"};
    constexpr std::array<float, 3> detailSizes = {0.20f, 0.12f, 0.17f};
    for (size_t kind = 0; kind < detailNames.size(); ++kind) {
        for (int v = 1; v <= kVariants; ++v) {
            const auto hd = HdArt::loadMapArt(root, detailNames[kind], v);
            if (!hd) continue;
            const float size = detailSizes[kind] * (0.70f + 0.15f * static_cast<float>(v)) * static_cast<float>(tilePixels);
            const float factor = size / static_cast<float>(std::max(hd->width, hd->height));
            art->shoreDetails[kind].push_back(
                SDLUtil::resizeImage(*hd, std::max(1, static_cast<int>(std::lround(static_cast<float>(hd->width) * factor))),
                                     std::max(1, static_cast<int>(std::lround(static_cast<float>(hd->height) * factor)))));
        }
    }

    // Border colors come from the ground art itself, so they fit whatever art is installed.
    const auto average = [&](int type) { return measure(art->ground[static_cast<size_t>(type)][0]).mean; };
    art->bank = scale(average(kBeach), 0.43f);
    const auto paletteColor = [&](uint8_t index, Rgb fallback) {
        const auto palette = assetManager.getDefaultPalette();
        if (!palette) return fallback;
        const auto c = palette->getColor(index);
        return Rgb{static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
    };
    art->shallow = paletteColor(PaletteIndex::MapShallowWater, average(kOcean));
    art->foam = paletteColor(PaletteIndex::White, {255.0f, 255.0f, 255.0f});
    art->roadLight = paletteColor(PaletteIndex::MapRoad, scale(average(1), 0.7f));
    art->roadDark = scale(art->roadLight, 0.72f);

    _art[tilePixels] = art;
    return art;
}

void LayeredMap::request(const Key& key, const GameState& gameState, const std::shared_ptr<const Art>& art,
                         bool urgent) {
    Chunk& chunk = _chunks[key];
    if (chunk.checkedRevision == _revision) return;
    chunk.checkedRevision = _revision;
    ChunkInput input = readTiles(gameState, key.x, key.y, key.playerMask, key.resources);
    if (chunk.hasRequest ? input == chunk.requested : (chunk.texture && input == chunk.painted)) return;

    const std::lock_guard lock(_mutex);
    std::erase_if(_jobs, [&](const Job& job) { return job.key == key; });
    Job job{key, input, art, _generation};
    if (urgent) _jobs.push_front(std::move(job));
    else _jobs.push_back(std::move(job));
    chunk.requested = input;
    chunk.hasRequest = true;
    _wake.notify_one();
}

void LayeredMap::collectResults(SDL_Renderer* renderer) {
    std::vector<Result> results;
    {
        const std::lock_guard lock(_mutex);
        results.swap(_results);
    }
    for (Result& result : results) {
        const auto it = _chunks.find(result.key);
        // An older job can finish after a newer request for the same place.
        if (it == _chunks.end() || !it->second.hasRequest || it->second.requested != result.input) continue;
        Chunk& chunk = it->second;
        if (chunk.texture) {
            SDL_UpdateTexture(chunk.texture, nullptr, result.image.pixels.data(), result.image.width * 4);
        } else {
            chunk.texture = HdArt::createTexture(renderer, result.image);
        }
        chunk.painted = result.input;
        chunk.hasRequest = false;
    }
}

void LayeredMap::waitForJobs() {
    std::unique_lock lock(_mutex);
    _finished.wait(lock, [this] { return _jobs.empty() && _running == 0; });
}

void LayeredMap::evict(int currentTilePixels) {
    constexpr size_t budget = 384u * 1024u * 1024u;
    const auto bytes = [](const Key& key) {
        const auto side = static_cast<size_t>(key.tilePixels * kChunkTiles);
        return side * side * 4;
    };
    size_t total = 0;
    for (const auto& [key, chunk] : _chunks) {
        if (chunk.texture) total += bytes(key);
    }
    while (total > budget) {
        auto oldest = _chunks.end();
        for (auto it = _chunks.begin(); it != _chunks.end(); ++it) {
            const Chunk& chunk = it->second;
            if (!chunk.texture || chunk.hasRequest || chunk.lastUsed == _frame) continue;
            const bool better = oldest == _chunks.end() ||
                                std::pair(it->first.tilePixels == currentTilePixels, chunk.lastUsed) <
                                    std::pair(oldest->first.tilePixels == currentTilePixels, oldest->second.lastUsed);
            if (better) oldest = it;
        }
        if (oldest == _chunks.end()) return; // everything left is on screen
        total -= bytes(oldest->first);
        SDL_DestroyTexture(oldest->second.texture);
        _chunks.erase(oldest);
    }
}

void LayeredMap::drawWater(SDL_Renderer* renderer, AssetManager& assetManager, const View& view) {
    const int tilePixels = std::clamp(static_cast<int>(std::lround(std::max(view.tileWidth, view.tileHeight))), 8, 256);
    if (!_water[0] || _waterTilePixels != tilePixels) {
        // Painted at screen size, because small ripples flicker when the texture is scaled.
        const int level = tilePixels <= 16 ? 16 : tilePixels <= 32 ? 32 : tilePixels <= 64 ? 64 : 128;
        const auto art = getArt(assetManager, level);
        if (!art) return;
        const int side = tilePixels * kTextureTiles;
        for (size_t i = 0; i < _water.size(); ++i) {
            if (_water[i]) SDL_DestroyTexture(_water[i]);
            _water[i] = HdArt::createTexture(renderer, SDLUtil::resizeImage(art->ground[kOcean][i], side, side));
        }
        _waterTilePixels = tilePixels;
    }

    const auto fill = [&](SDL_Texture* texture, float driftX, float driftY) {
        if (!texture) return;
        const float left = view.scrollX + driftX;
        const float top = view.scrollY + driftY;
        const int firstX = static_cast<int>(std::floor(left / kTextureTiles));
        const int firstY = static_cast<int>(std::floor(top / kTextureTiles));
        const auto toX = [&](int i) {
            return view.area.x + static_cast<int>(std::lround((static_cast<float>(i * kTextureTiles) - left) * view.tileWidth));
        };
        const auto toY = [&](int i) {
            return view.area.y + static_cast<int>(std::lround((static_cast<float>(i * kTextureTiles) - top) * view.tileHeight));
        };
        for (int y = firstY; toY(y) < view.area.y + view.area.h; ++y) {
            for (int x = firstX; toX(x) < view.area.x + view.area.w; ++x) {
                const SDL_Rect dst{toX(x), toY(y), toX(x + 1) - toX(x), toY(y + 1) - toY(y)};
                SDL_RenderCopy(renderer, texture, nullptr, &dst);
            }
        }
    };

    fill(_water[0], 0.0f, 0.0f);
    // A second, half-clear layer that drifts slowly makes the sea move.
    const float time = view.animateWater ? static_cast<float>(SDL_GetTicks() % 3600000u) / 1000.0f : 0.0f;
    if (_water[1]) {
        SDL_SetTextureAlphaMod(_water[1], 110);
        fill(_water[1], 0.11f * time + 0.15f * std::sin(time * 0.5f), 0.05f * time);
    }
}

bool LayeredMap::render(SDL_Renderer* renderer, AssetManager& assetManager, const GameState& gameState,
                        const View& view) {
    if (!renderer || view.area.w <= 0 || view.area.h <= 0 || view.tileWidth <= 0.0f || view.tileHeight <= 0.0f ||
        gameState.getMapWidth() == 0 || gameState.getMapHeight() == 0) {
        return false;
    }
    const float tileSize = std::max(view.tileWidth, view.tileHeight);
    int tilePixels = 16;
    while (tilePixels < 128 && static_cast<float>(tilePixels) < 0.95f * tileSize) tilePixels *= 2;
    const auto art = getArt(assetManager, tilePixels);
    if (!art) return false;
    ++_frame;

    const int mapW = gameState.getMapWidth();
    const int mapH = gameState.getMapHeight();
    const int lastX = (mapW - 1) / kChunkTiles;
    const int lastY = (mapH - 1) / kChunkTiles;
    const auto chunkOf = [](float tile) { return static_cast<int>(std::floor(tile / kChunkTiles)); };
    const int x1 = std::clamp(chunkOf(view.scrollX), 0, lastX);
    const int y1 = std::clamp(chunkOf(view.scrollY), 0, lastY);
    const int x2 = std::clamp(chunkOf(view.scrollX + static_cast<float>(view.area.w) / view.tileWidth), 0, lastX);
    const int y2 = std::clamp(chunkOf(view.scrollY + static_cast<float>(view.area.h) / view.tileHeight), 0, lastY);

    const auto keyAt = [&](int x, int y) { return Key{x, y, tilePixels, view.playerMask, view.resources}; };
    const auto standIn = [&](Key key) -> SDL_Texture* { // the same place painted at another size
        for (const int other : {64, 32, 128, 16}) {
            key.tilePixels = other;
            if (const auto it = _chunks.find(key); it != _chunks.end() && it->second.texture) {
                it->second.lastUsed = _frame;
                return it->second.texture;
            }
        }
        return nullptr;
    };

    collectResults(renderer);
    bool mustWait = view.waitForAll;
    for (int y = y1; y <= y2; ++y) {
        for (int x = x1; x <= x2; ++x) {
            const Key key = keyAt(x, y);
            request(key, gameState, art, true);
            const Chunk& chunk = _chunks[key];
            mustWait = mustWait || (!chunk.texture && !standIn(key));
        }
    }
    if (mustWait) {
        waitForJobs();
        collectResults(renderer);
    } else {
        // Paint the surroundings ahead of time, so that dragging the map does not stutter.
        for (int y = std::max(0, y1 - 1); y <= std::min(lastY, y2 + 1); ++y) {
            for (int x = std::max(0, x1 - 1); x <= std::min(lastX, x2 + 1); ++x) {
                if (x < x1 || x > x2 || y < y1 || y > y2) request(keyAt(x, y), gameState, art, false);
            }
        }
    }

    const bool hadClip = SDL_RenderIsClipEnabled(renderer) == SDL_TRUE;
    SDL_Rect oldClip{};
    SDL_RenderGetClipRect(renderer, &oldClip);
    const auto screenX = [&](int tile) {
        return view.area.x + static_cast<int>(std::lround((static_cast<float>(tile) - view.scrollX) * view.tileWidth));
    };
    const auto screenY = [&](int tile) {
        return view.area.y + static_cast<int>(std::lround((static_cast<float>(tile) - view.scrollY) * view.tileHeight));
    };
    const SDL_Rect mapArea{screenX(0), screenY(0), screenX(mapW) - screenX(0), screenY(mapH) - screenY(0)};
    SDL_Rect clip = view.area;
    if (!SDL_IntersectRect(&view.area, &mapArea, &clip) ||
        (hadClip && !SDL_IntersectRect(&clip, &oldClip, &clip))) {
        return true;
    }
    SDL_RenderSetClipRect(renderer, &clip);

    drawWater(renderer, assetManager, view);
    for (int y = y1; y <= y2; ++y) {
        for (int x = x1; x <= x2; ++x) {
            const Key key = keyAt(x, y);
            Chunk& chunk = _chunks[key];
            chunk.lastUsed = _frame;
            SDL_Texture* texture = chunk.texture ? chunk.texture : standIn(key);
            if (!texture) continue;
            const int left = screenX(x * kChunkTiles);
            const int top = screenY(y * kChunkTiles);
            const SDL_Rect dst{left, top, screenX((x + 1) * kChunkTiles) - left, screenY((y + 1) * kChunkTiles) - top};
            SDL_RenderCopy(renderer, texture, nullptr, &dst);
        }
    }

    SDL_RenderSetClipRect(renderer, hadClip ? &oldClip : nullptr);
    evict(tilePixels);
    return true;
}

} // namespace Viceroy
