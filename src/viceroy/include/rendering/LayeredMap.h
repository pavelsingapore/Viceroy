#pragma once

#include <SDL2/SDL.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "ImageUtils.h"

namespace Viceroy {

class AssetManager;
class GameState;

/**
 * Draws the terrain map in layers instead of 16x16 tiles.
 *
 * Large repeating ground textures fill the land and the sea. Tile shapes only decide where
 * one ground ends and the next begins, as a soft and slightly irregular border. Rivers and
 * roads are drawn as curves, and forests, hills, mountains and resources lie on top as
 * transparent sprites. The renderer reads the map and never changes it.
 *
 * The map is painted in square chunks on worker threads. A finished chunk is one texture
 * that is transparent where there is water, so the moving sea below shows through.
 */
class LayeredMap {
public:
    static constexpr int kChunkTiles = 8;

    LayeredMap();
    ~LayeredMap();
    LayeredMap(const LayeredMap&) = delete;
    LayeredMap& operator=(const LayeredMap&) = delete;

    struct View {
        SDL_Rect area{};          // where to draw, in screen pixels
        float scrollX = 0.0f;     // map tile at the left edge of `area`
        float scrollY = 0.0f;     // map tile at the top edge of `area`
        float tileWidth = 16.0f;  // screen pixels per tile
        float tileHeight = 16.0f;
        uint8_t playerMask = 0;   // hide tiles this player has not explored; 0 shows everything
        bool resources = true;    // draw prime resources and rumours
        bool animateWater = true;
        bool waitForAll = false;  // finish every visible chunk before returning
    };

    /** Draw the visible part of the map. Leaves the clip rectangle as it was. */
    bool render(SDL_Renderer* renderer, AssetManager& assetManager, const GameState& gameState, const View& view);

    /** The map may have changed: check the visible chunks again on the next draw. */
    void invalidate() { ++_revision; }

    /** Drop all painted chunks and loaded art. */
    void clear();

    /** Everything about one tile that affects how it is painted. */
    struct Tile {
        int8_t ground = 0;         // TERRAIN.SS index: 0-9 land, 10 ocean, 11 sea lane
        uint8_t hidden = 0;
        uint8_t riverWidth = 0;    // 0 none, 1 small, 2 major
        uint8_t riverLinks = 0;    // PhysConnection bits
        uint8_t riverMouths = 0;   // PhysConnection bits that lead into the sea
        uint8_t roadHub = 0;
        uint8_t roadLinks = 0;     // bit n = PhysRoad::North + n
        uint8_t settlement = 0;    // 1 below a colony or a native village
        int16_t forest = -1;       // PHYS0.SS indices, -1 for none
        int16_t relief = -1;
        int16_t improvement = -1;
        int16_t resource = -1;
        bool operator==(const Tile&) const = default;
        bool isLand() const { return ground < 10; }
    };
    static constexpr int kMargin = 3; // tiles around the chunk that can affect it
    static constexpr int kInputTiles = kChunkTiles + 2 * kMargin;
    using ChunkInput = std::array<Tile, kInputTiles * kInputTiles>;

    static ChunkInput readTiles(const GameState& gameState, int chunkX, int chunkY,
                                uint8_t playerMask, bool resources);

    struct Art; // ground textures and sprites prepared for one chunk resolution

private:
    struct Key {
        int x = 0;
        int y = 0;
        int tilePixels = 0;
        uint8_t playerMask = 0;
        bool resources = true;
        auto operator<=>(const Key&) const = default;
    };
    struct Chunk {
        SDL_Texture* texture = nullptr;
        ChunkInput painted{};
        ChunkInput requested{};
        bool hasRequest = false;
        uint64_t checkedRevision = 0;
        uint64_t lastUsed = 0;
    };
    struct Job {
        Key key;
        ChunkInput input{};
        std::shared_ptr<const Art> art;
        uint64_t generation = 0;
    };
    struct Result {
        Key key;
        ChunkInput input{};
        SDLUtil::RgbaImage image;
        uint64_t generation = 0;
    };

    std::shared_ptr<const Art> getArt(AssetManager& assetManager, int tilePixels);
    void request(const Key& key, const GameState& gameState, const std::shared_ptr<const Art>& art, bool urgent);
    void collectResults(SDL_Renderer* renderer);
    void waitForJobs();
    void evict(int currentTilePixels);
    void drawWater(SDL_Renderer* renderer, AssetManager& assetManager, const View& view);
    void workerLoop();

    std::map<Key, Chunk> _chunks;
    std::map<int, std::shared_ptr<const Art>> _art;
    std::array<SDL_Texture*, 2> _water{};
    int _waterTilePixels = 0;
    uint64_t _revision = 1;
    uint64_t _frame = 0;

    std::vector<std::thread> _workers;
    std::mutex _mutex;
    std::condition_variable _wake;
    std::condition_variable _finished;
    std::deque<Job> _jobs;
    std::vector<Result> _results;
    int _running = 0;
    bool _stopping = false;
    uint64_t _generation = 1;
};

/** Art without pictures: ground type n is plain gray of level 20 * n. For tests. */
std::shared_ptr<const LayeredMap::Art> makeFlatMapArt(int tilePixels);

/** Paint one chunk. Pure function: safe on any thread. */
SDLUtil::RgbaImage paintMapChunk(const LayeredMap::Art& art, const LayeredMap::ChunkInput& input,
                                 int chunkX, int chunkY);

} // namespace Viceroy
