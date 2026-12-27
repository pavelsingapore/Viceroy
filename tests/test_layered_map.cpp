// The layered map must look different but say the same: the middle of every tile has to
// show that tile's own terrain, whatever lies around it. Needs no game files.

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "ImageUtils.h"
#include "rendering/HdArt.h"
#include "rendering/LayeredMap.h"

using Viceroy::LayeredMap;

namespace {

constexpr int kTiles = LayeredMap::kChunkTiles;

LayeredMap::Tile& at(LayeredMap::ChunkInput& input, int x, int y) {
    return input[static_cast<size_t>((y + LayeredMap::kMargin) * LayeredMap::kInputTiles + x + LayeredMap::kMargin)];
}

const uint8_t* center(const SDLUtil::RgbaImage& image, int tilePixels, int x, int y) {
    return image.at(x * tilePixels + tilePixels / 2, y * tilePixels + tilePixels / 2);
}

uint32_t nextRandom(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

void testTileCentersShowTheirTerrain() {
    uint32_t random = 1492;
    for (const int tilePixels : {16, 32, 64}) {
        const auto art = Viceroy::makeFlatMapArt(tilePixels);
        for (int round = 0; round < 40; ++round) {
            LayeredMap::ChunkInput input{};
            for (auto& tile : input) {
                tile.ground = static_cast<int8_t>(nextRandom(random) % 2 ? nextRandom(random) % 10 : 10 + nextRandom(random) % 2);
            }
            const auto image = Viceroy::paintMapChunk(*art, input, round % 7, round % 9);
            assert(image.width == tilePixels * kTiles && image.height == tilePixels * kTiles);
            for (int y = 0; y < kTiles; ++y) {
                for (int x = 0; x < kTiles; ++x) {
                    const auto& tile = at(input, x, y);
                    const uint8_t* pixel = center(image, tilePixels, x, y);
                    if (tile.isLand()) {
                        assert(pixel[3] == 255);
                        // Nearest ground level is the tile's own
                        assert(std::abs(pixel[0] - 20 * tile.ground) < 10 || tile.ground == 0);
                    } else {
                        assert(pixel[3] < 255); // never land; the sea below shows through, even under surf
                    }
                }
            }
        }
    }
    std::cout << "  tile centers show their own terrain\n";
}

/** The walls of a settlement stand on dry ground even where its tile is the only land. */
void testSettlementsStandOnLand() {
    constexpr int tilePixels = 64;
    const auto art = Viceroy::makeFlatMapArt(tilePixels);
    for (int round = 0; round < 20; ++round) {
        LayeredMap::ChunkInput input{};
        for (auto& tile : input) tile.ground = 10;
        auto& home = input[static_cast<size_t>((LayeredMap::kMargin + 3) * LayeredMap::kInputTiles + LayeredMap::kMargin + 3)];
        home.ground = 4;
        home.settlement = 1;
        const auto image = Viceroy::paintMapChunk(*art, input, round, 2 * round);
        for (const float x : {-0.10f, 0.2f, 0.5f, 0.8f, 1.10f}) {
            for (const float y : {0.45f, 0.7f, 0.95f}) {
                assert(image.at(static_cast<int>((3.0f + x) * tilePixels), static_cast<int>((3.0f + y) * tilePixels))[3] == 255);
            }
        }
        for (const auto& [x, y] : {std::pair{2, 3}, {4, 3}, {3, 2}, {3, 4}}) { // the sea around it stays sea
            assert(center(image, tilePixels, x, y)[3] < 255);
        }
    }
    std::cout << "  settlements stand on land\n";
}

void testUnexploredTilesStayHidden() {
    uint32_t random = 77;
    const auto art = Viceroy::makeFlatMapArt(32);
    for (int round = 0; round < 40; ++round) {
        LayeredMap::ChunkInput input{};
        for (auto& tile : input) {
            tile.ground = static_cast<int8_t>(nextRandom(random) % 12);
            tile.hidden = nextRandom(random) % 2;
        }
        const auto image = Viceroy::paintMapChunk(*art, input, round, round);
        for (int y = 0; y < kTiles; ++y) {
            for (int x = 0; x < kTiles; ++x) {
                const uint8_t* pixel = center(image, 32, x, y);
                const bool showsFog = pixel[3] == 255 && pixel[0] >= 235; // "unexplored" is gray 240
                assert(showsFog == (at(input, x, y).hidden != 0));
            }
        }
    }
    std::cout << "  unexplored tiles stay hidden, explored tiles stay visible\n";
}

void testChunksJoinWithoutSeam() {
    constexpr int tilePixels = 32;
    const auto art = Viceroy::makeFlatMapArt(tilePixels);
    uint32_t random = 5;
    // One strip of map, painted as two neighbouring chunks
    constexpr int wide = kTiles * 2 + 2 * LayeredMap::kMargin;
    std::vector<int8_t> ground(static_cast<size_t>(wide) * LayeredMap::kInputTiles);
    for (auto& g : ground) g = nextRandom(random) % 2 ? 4 : 10;
    LayeredMap::ChunkInput left{};
    LayeredMap::ChunkInput right{};
    for (int y = 0; y < LayeredMap::kInputTiles; ++y) {
        for (int x = 0; x < LayeredMap::kInputTiles; ++x) {
            const size_t i = static_cast<size_t>(y * LayeredMap::kInputTiles + x);
            left[i].ground = ground[static_cast<size_t>(y * wide + x)];
            right[i].ground = ground[static_cast<size_t>(y * wide + x + kTiles)];
        }
    }
    const auto a = Viceroy::paintMapChunk(*art, left, 0, 0);
    const auto b = Viceroy::paintMapChunk(*art, right, 1, 0);
    int jumps = 0;
    int insideJumps = 0;
    for (int y = 0; y < a.height; ++y) {
        jumps += std::abs(a.at(a.width - 1, y)[3] - b.at(0, y)[3]) > 100;
        insideJumps += std::abs(a.at(a.width / 2 - 1, y)[3] - a.at(a.width / 2, y)[3]) > 100;
    }
    assert(jumps <= insideJumps + 6);
    std::cout << "  chunks join without a seam\n";
}

void testResize() {
    SDLUtil::RgbaImage image;
    image.width = 4;
    image.height = 4;
    image.pixels.assign(64, 0);
    for (int y = 0; y < 4; ++y) { // left half opaque red, right half clear green
        for (int x = 0; x < 4; ++x) {
            uint8_t* p = image.at(x, y);
            p[0] = x < 2 ? 200 : 0;
            p[1] = x < 2 ? 0 : 255;
            p[3] = x < 2 ? 255 : 0;
        }
    }
    const auto one = SDLUtil::resizeImage(image, 1, 1);
    assert(one.at(0, 0)[0] == 200 && one.at(0, 0)[1] == 0); // clear pixels do not tint the edge
    assert(std::abs(one.at(0, 0)[3] - 128) <= 1);
    const auto same = SDLUtil::resizeImage(image, 4, 4);
    assert(same.pixels == image.pixels);
    const auto big = SDLUtil::resizeImageNearest(image, 16, 16);
    assert(big.at(7, 9)[3] == 255 && big.at(8, 9)[3] == 0);
    std::cout << "  resizing keeps colors clean\n";
}

void testReplacementKeepsOriginalSize() {
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);
    SDLUtil::RgbaImage small;
    small.width = small.height = 16;
    small.pixels.assign(16 * 16 * 4, 255);
    SDLUtil::RgbaImage large;
    large.width = large.height = 128;
    large.pixels.assign(128 * 128 * 4, 255);
    for (int y = 0; y < 128; ++y) { // left half blue, right half red
        for (int x = 0; x < 128; ++x) {
            large.at(x, y)[x < 64 ? 0 : 2] = 0;
            large.at(x, y)[1] = 0;
        }
    }
    SDL_Texture* texture = Viceroy::HdArt::createTexture(renderer, small);
    assert(texture);
    Viceroy::HdArt::attach(renderer, texture, large);
    assert(Viceroy::HdArt::isAttached(texture));
    int w = 0;
    int h = 0;
    SDL_QueryTexture(texture, nullptr, nullptr, &w, &h);
    assert(w == 16 && h == 16); // layout code still measures the original

    const SDL_Rect dst{0, 0, 64, 64};
    const SDL_Rect rightHalf{8, 0, 8, 16}; // source rectangles stay in original pixels
    Viceroy::HdArt::renderCopy(renderer, texture, &rightHalf, &dst);
    SDL_RenderPresent(renderer);
    const auto* pixel = static_cast<const uint8_t*>(surface->pixels) + 32 * surface->pitch + 32 * 4;
    assert(pixel[0] == 255 && pixel[2] == 0);

    SDL_SetTextureColorMod(texture, 0, 0, 0); // shadows
    Viceroy::HdArt::renderCopy(renderer, texture, nullptr, &dst);
    SDL_RenderPresent(renderer);
    assert(pixel[0] == 0 && pixel[2] == 0);

    Viceroy::HdArt::detach(texture);
    assert(!Viceroy::HdArt::isAttached(texture));
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
    std::cout << "  replacement art keeps the original size and effects\n";
}

} // namespace

int main(int, char**) {
    std::cout << "Layered map tests\n";
    testTileCentersShowTheirTerrain();
    testSettlementsStandOnLand();
    testUnexploredTilesStayHidden();
    testChunksJoinWithoutSeam();
    testResize();
    testReplacementKeepsOriginalSize();
    std::cout << "All layered map tests passed\n";
    return 0;
}
