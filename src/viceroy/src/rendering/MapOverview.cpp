#include "rendering/MapOverview.h"

#include "PaletteConstants.h"
#include "Screen.h"
#include "colonize/Map.h"
#include "game/FogOfWarSystem.h"
#include "game/GameState.h"
#include "rendering/HdArt.h"
#include "rendering/TileRenderer.h"

#include <algorithm>
#include <cmath>

namespace Viceroy::MapOverview {

namespace {

constexpr int kMaxSmoothTiles = 256 * 256; // Larger maps are shrunk anyway
constexpr int kKnownAreaMargin = 2;
constexpr int kKnownAreaMinSize = 24; // Keeps a few known tiles from filling the whole picture

bool isKnown(const GameState& gameState, int x, int y) {
    const int human = gameState.getHumanPlayerIndex();
    return human < 0 || FogOfWarSystem::isTileVisible(gameState, human, x, y);
}

} // namespace

SDL_Color getTerrainColor(const Screen& screen, const GameState& gameState, int tileX, int tileY) {
    const int mapWidth = gameState.getMapWidth();
    const int mapHeight = gameState.getMapHeight();

    if (tileX < 0 || tileX >= mapWidth || tileY < 0 || tileY >= mapHeight) {
        return screen.getColor(PaletteIndex::Black);
    }

    // 1. Base terrain byte from GameState layer 0
    const uint8_t terrainByte = gameState.getTile(0, tileX, tileY).full;

    // 2. Arctic check (map borders or Sea=0x18 with type 0)
    if (TileRenderer::isArcticTile(terrainByte, tileY, mapHeight)) {
        return screen.getColor(PaletteIndex::MiniMapArctic);
    }

    // 3. Water check
    const bool isWater = (terrainByte & Colonize::TerrainFeature::Sea) == Colonize::TerrainFeature::Sea;
    if (isWater) {
        const int seaType = terrainByte & Colonize::TerrainFeature::TerrainTypeMask;
        if (seaType == 2) {
            return screen.getColor(PaletteIndex::MiniMapSeaLane);
        }
        return screen.getColor(PaletteIndex::MiniMapOcean);
    }

    // 4. Land features
    const bool hasMajorRiver = (terrainByte & Colonize::TerrainFeature::MajorRiver) == Colonize::TerrainFeature::MajorRiver;
    const bool hasRiver = (terrainByte & Colonize::TerrainFeature::River) != 0;
    const bool hasMountain = (terrainByte & Colonize::TerrainFeature::Mountain) != 0 && !hasMajorRiver;
    const bool hasHills = (terrainByte & Colonize::TerrainFeature::Hills) != 0;
    const bool hasForest = (terrainByte & Colonize::TerrainFeature::LightForest) != 0 ||
                           (terrainByte & Colonize::TerrainFeature::HeavyForest) != 0;

    const int baseTile = terrainByte & Colonize::TerrainFeature::TerrainTypeMask;

    if (hasMountain) {
        return screen.getColor(PaletteIndex::MiniMapMountain);
    }
    if (hasHills) {
        return screen.getColor(PaletteIndex::MiniMapHills);
    }
    if (hasForest && baseTile != 1) { // Exclude desert cacti
        return screen.getColor(PaletteIndex::MiniMapForest);
    }
    if (hasMajorRiver || hasRiver) {
        return screen.getColor(PaletteIndex::MiniMapRiver);
    }

    // 5. Base land terrain type
    switch (baseTile) {
        case 0: return screen.getColor(PaletteIndex::MiniMapTundra);
        case 1: return screen.getColor(PaletteIndex::MiniMapDesert);
        case 2: return screen.getColor(PaletteIndex::MiniMapPlains);
        case 3: return screen.getColor(PaletteIndex::MiniMapPrairie);
        case 4: return screen.getColor(PaletteIndex::MiniMapGrassland);
        case 5: return screen.getColor(PaletteIndex::MiniMapSavannah);
        case 6: return screen.getColor(PaletteIndex::MiniMapMarsh);
        case 7: return screen.getColor(PaletteIndex::MiniMapSwamp);
        default: return screen.getColor(PaletteIndex::MiniMapGrassland);
    }
}

SDL_Color getNationColor(const Screen& screen, int nation) {
    switch (nation & 0x03) {
        case 0: return screen.getColor(PaletteIndex::NationEngland);
        case 1: return screen.getColor(PaletteIndex::NationFrance);
        case 2: return screen.getColor(PaletteIndex::NationSpain);
        default: return screen.getColor(PaletteIndex::NationNetherlands);
    }
}

SDLUtil::RgbaImage smoothWithMarks(const SDLUtil::RgbaImage& ground, const std::vector<Mark>& marks) {
    SDLUtil::RgbaImage image = HdArt::smoothOriginal(ground);

    const float cell = static_cast<float>(image.width) / static_cast<float>(ground.width);
    const float radius = 0.62f * cell;
    for (const Mark& mark : marks) {
        const float centerX = (static_cast<float>(mark.x) + 0.5f) * cell;
        const float centerY = (static_cast<float>(mark.y) + 0.5f) * cell;
        const int reach = static_cast<int>(std::ceil(radius + 1.0f));
        const int fromX = std::max(0, static_cast<int>(centerX) - reach);
        const int toX = std::min(image.width - 1, static_cast<int>(centerX) + reach);
        const int fromY = std::max(0, static_cast<int>(centerY) - reach);
        const int toY = std::min(image.height - 1, static_cast<int>(centerY) + reach);
        for (int y = fromY; y <= toY; ++y) {
            for (int x = fromX; x <= toX; ++x) {
                const float distance = std::hypot(static_cast<float>(x) + 0.5f - centerX, static_cast<float>(y) + 0.5f - centerY);
                const float cover = std::clamp(radius + 0.5f - distance, 0.0f, 1.0f);
                uint8_t* pixel = image.at(x, y);
                const uint8_t color[3] = {mark.color.r, mark.color.g, mark.color.b};
                for (int c = 0; c < 3; ++c) {
                    pixel[c] = static_cast<uint8_t>(static_cast<float>(pixel[c]) * (1.0f - cover) + static_cast<float>(color[c]) * cover + 0.5f);
                }
            }
        }
    }
    return image;
}

SDL_Texture* createTexture(SDL_Renderer* renderer, const Screen& screen, const GameState& gameState, bool smooth) {
    const int width = gameState.getMapWidth();
    const int height = gameState.getMapHeight();
    if (!renderer || width <= 0 || height <= 0) {
        return nullptr;
    }

    SDLUtil::RgbaImage ground;
    ground.width = width;
    ground.height = height;
    ground.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    const auto setPixel = [&ground](int x, int y, SDL_Color color) {
        uint8_t* pixel = ground.at(x, y);
        pixel[0] = color.r;
        pixel[1] = color.g;
        pixel[2] = color.b;
        pixel[3] = 255;
    };
    const SDL_Color unknown = screen.getColor(PaletteIndex::Black);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            setPixel(x, y, isKnown(gameState, x, y) ? getTerrainColor(screen, gameState, x, y) : unknown);
        }
    }

    std::vector<Mark> marks;
    for (const auto& colony : gameState.getColonies()) {
        if (colony.population > 0 && colony.x < width && colony.y < height &&
            isKnown(gameState, colony.x, colony.y)) {
            marks.push_back(Mark{colony.x, colony.y, getNationColor(screen, colony.nation)});
        }
    }

    if (smooth && width * height <= kMaxSmoothTiles) {
        return HdArt::createTexture(renderer, smoothWithMarks(ground, marks));
    }
    for (const Mark& mark : marks) {
        setPixel(mark.x, mark.y, mark.color);
    }
    SDL_Texture* texture = HdArt::createTexture(renderer, ground);
    if (texture) {
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
    }
    return texture;
}

SDL_Rect getKnownArea(const GameState& gameState) {
    const int width = gameState.getMapWidth();
    const int height = gameState.getMapHeight();
    int left = width;
    int top = height;
    int right = -1;
    int bottom = -1;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (isKnown(gameState, x, y)) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    if (right < 0) {
        return SDL_Rect{0, 0, width, height};
    }

    const auto widen = [](int from, int to, int limit, int& outStart, int& outSize) {
        outSize = std::min(limit, std::max(to - from + 1 + 2 * kKnownAreaMargin, kKnownAreaMinSize));
        outStart = std::clamp((from + to + 1 - outSize) / 2, 0, limit - outSize);
    };
    SDL_Rect area{};
    widen(left, right, width, area.x, area.w);
    widen(top, bottom, height, area.y, area.h);
    return area;
}

} // namespace Viceroy::MapOverview
