#pragma once

#include "ImageUtils.h"

#include <SDL2/SDL.h>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace Viceroy {

/**
 * Fireworks made of moving sparks, for the night sky of the celebration film. Rockets rise and burst at random
 * places; every spark follows a formula of its age, so its trail needs no memory of earlier frames.
 * Positions are in the 320x200 picture.
 */
class Fireworks {
public:
    enum class Burst { Ball, Ring, Willow, Crackle, TwoColors };

    explicit Fireworks(uint32_t seed = std::random_device{}());

    /** Returns how many rockets burst during this step, for the sound. */
    int update(float deltaTime);

    /** Adds the light of all sparks to what is already drawn in `view`. */
    void render(SDL_Renderer* renderer, const SDL_Rect& view) const;

    size_t getShellCount() const { return _shells.size(); }

    /**
     * The picture without its night sky: everything blue that is connected to the upper edge becomes
     * transparent. Drawn over the sparks, it keeps them behind roofs, tower and trees.
     */
    static SDLUtil::RgbaImage cutOutSky(const SDLUtil::RgbaImage& picture);

private:
    struct Spark {
        float velocityX = 0.0f;
        float velocityY = 0.0f;
        float life = 1.0f; // seconds
        float twinkle = 0.0f;
        bool second = false; // wears the second color
    };
    struct Shell {
        Burst burst = Burst::Ball;
        float fromX = 0.0f;
        float x = 0.0f;
        float y = 0.0f;
        float rise = 1.0f; // seconds until the burst
        float age = 0.0f;
        float duration = 0.0f; // of the burst
        std::array<SDL_Color, 2> colors{};
        std::vector<Spark> sparks;
    };

    void launch();

    std::mt19937 _random;
    std::vector<Shell> _shells;
    float _untilNext = 0.4f;
};

} // namespace Viceroy
