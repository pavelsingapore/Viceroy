#include "rendering/Fireworks.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Viceroy {

namespace {

constexpr float kDrag = 1.9f;       // how fast the air stops the sparks
constexpr float kGravity = 9.0f;    // original pixels per second, squared
constexpr float kHorizon = 120.0f;  // rockets come from behind the roofs
constexpr size_t kMaxShells = 7;

constexpr std::array<SDL_Color, 7> kColors{{
    {255, 214, 120, 255}, // gold
    {255, 90, 70, 255},   // red
    {120, 170, 255, 255}, // blue
    {255, 250, 235, 255}, // white
    {255, 150, 220, 255}, // pink
    {130, 240, 150, 255}, // green
    {190, 130, 255, 255}, // violet
}};

/** Collects soft round dots and draws them in one call. */
class DotBatch {
public:
    void add(float x, float y, float radius, SDL_Color color, float light) {
        light = std::clamp(light, 0.0f, 1.0f);
        if (light < 0.01f) return;
        const SDL_Color center{color.r, color.g, color.b, static_cast<Uint8>(std::lround(light * 255.0f))};
        const SDL_Color edge{color.r, color.g, color.b, 0};
        const int first = static_cast<int>(_vertices.size());
        _vertices.push_back({{x, y}, center, {}});
        for (int i = 0; i < kSides; ++i) {
            const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(kSides);
            _vertices.push_back({{x + std::cos(angle) * radius, y + std::sin(angle) * radius}, edge, {}});
        }
        for (int i = 0; i < kSides; ++i) {
            _indices.insert(_indices.end(), {first, first + 1 + i, first + 1 + (i + 1) % kSides});
        }
    }

    void draw(SDL_Renderer* renderer) const {
        if (_vertices.empty()) return;
        SDL_BlendMode before = SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(renderer, &before);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        SDL_RenderGeometry(renderer, nullptr, _vertices.data(), static_cast<int>(_vertices.size()),
                           _indices.data(), static_cast<int>(_indices.size()));
        SDL_SetRenderDrawBlendMode(renderer, before);
    }

private:
    static constexpr int kSides = 8;
    std::vector<SDL_Vertex> _vertices;
    std::vector<int> _indices;
};

bool isSky(const uint8_t* pixel) {
    const int r = pixel[0], g = pixel[1], b = pixel[2];
    return b > g + 18 && b > r + 18 && r < 130;
}

} // namespace

Fireworks::Fireworks(uint32_t seed) : _random(seed) {
}

void Fireworks::launch() {
    const auto between = [this](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(_random);
    };
    Shell shell;
    shell.burst = static_cast<Burst>(std::uniform_int_distribution<int>(0, 4)(_random));
    shell.x = between(50.0f, 268.0f);
    shell.y = between(10.0f, 52.0f);
    shell.fromX = shell.x + between(-14.0f, 14.0f);
    shell.rise = between(0.8f, 1.2f);
    std::uniform_int_distribution<size_t> pick(0, kColors.size() - 1);
    shell.colors = {kColors[pick(_random)], kColors[pick(_random)]};

    int count = 80;
    float speed = between(48.0f, 74.0f);
    float life = 1.7f;
    if (shell.burst == Burst::Ring) {
        count = 44;
    } else if (shell.burst == Burst::Willow) {
        count = 60;
        life = 3.0f;
        shell.colors[0] = kColors[0];
    } else if (shell.burst == Burst::Crackle) {
        count = 100;
        life = 2.2f;
    }
    const float tilt = between(0.35f, 1.0f);
    const float turn = between(0.0f, std::numbers::pi_v<float>);
    for (int i = 0; i < count; ++i) {
        Spark spark;
        const float angle = 2.0f * std::numbers::pi_v<float> * (static_cast<float>(i) + between(-0.3f, 0.3f)) /
                            static_cast<float>(count);
        if (shell.burst == Burst::Ring) {
            // A flat ring, seen from the side
            const float along = std::cos(angle) * speed;
            const float across = std::sin(angle) * speed * tilt;
            spark.velocityX = along * std::cos(turn) - across * std::sin(turn);
            spark.velocityY = along * std::sin(turn) + across * std::cos(turn);
        } else {
            // Evenly over a sphere, seen from the front
            const float height = between(-1.0f, 1.0f);
            const float reach = std::sqrt(1.0f - height * height) * speed * between(0.92f, 1.0f);
            spark.velocityX = std::cos(angle) * reach;
            spark.velocityY = std::sin(angle) * reach;
        }
        spark.life = life * between(0.75f, 1.0f);
        spark.twinkle = between(0.0f, 2.0f * std::numbers::pi_v<float>);
        spark.second = shell.burst == Burst::TwoColors && i % 2 == 1;
        if (spark.second) {
            spark.velocityX *= 0.55f;
            spark.velocityY *= 0.55f;
        }
        shell.duration = std::max(shell.duration, spark.life);
        shell.sparks.push_back(spark);
    }
    _shells.push_back(std::move(shell));
}

int Fireworks::update(float deltaTime) {
    _untilNext -= deltaTime;
    if (_untilNext <= 0.0f) {
        _untilNext = std::uniform_real_distribution<float>(0.35f, 1.3f)(_random);
        if (_shells.size() < kMaxShells) launch();
    }
    int bursts = 0;
    for (Shell& shell : _shells) {
        const bool rising = shell.age < shell.rise;
        shell.age += deltaTime;
        if (rising && shell.age >= shell.rise) ++bursts;
    }
    std::erase_if(_shells, [](const Shell& shell) { return shell.age > shell.rise + shell.duration; });
    return bursts;
}

void Fireworks::render(SDL_Renderer* renderer, const SDL_Rect& view) const {
    const float scale = static_cast<float>(view.w) / 320.0f;
    const auto screenX = [&](float x) { return static_cast<float>(view.x) + x * scale; };
    const auto screenY = [&](float y) { return static_cast<float>(view.y) + y * scale; };
    DotBatch dots;
    for (const Shell& shell : _shells) {
        if (shell.age < shell.rise) {
            constexpr int kTrail = 9;
            for (int i = 0; i < kTrail; ++i) {
                const float t = shell.age / shell.rise - 0.018f * static_cast<float>(i);
                if (t < 0.0f) break;
                const float eased = 1.0f - (1.0f - t) * (1.0f - t);
                dots.add(screenX(std::lerp(shell.fromX, shell.x, t)), screenY(std::lerp(kHorizon, shell.y, eased)),
                         0.8f * scale, kColors[0], 0.7f * (1.0f - static_cast<float>(i) / kTrail));
            }
            continue;
        }

        const float age = shell.age - shell.rise;
        // The flash lights up the sky around it
        dots.add(screenX(shell.x), screenY(shell.y), 46.0f * scale, shell.colors[0], 0.30f * std::exp(-age * 3.2f));
        dots.add(screenX(shell.x), screenY(shell.y), 7.0f * scale, SDL_Color{255, 255, 255, 255}, std::exp(-age * 11.0f));

        const bool willow = shell.burst == Burst::Willow;
        const int trail = willow ? 13 : 7;
        const float step = willow ? 0.05f : 0.028f;
        for (const Spark& spark : shell.sparks) {
            if (age >= spark.life) continue;
            const float left = 1.0f - age / spark.life;
            float light = std::min(1.0f, left * 1.8f);
            if (shell.burst == Burst::Crackle && left < 0.6f) {
                light *= std::sin(age * 42.0f + spark.twinkle) > 0.1f ? 1.3f : 0.12f;
            }
            const SDL_Color color = shell.colors[spark.second ? 1 : 0];
            for (int i = 0; i < trail; ++i) {
                const float t = age - step * static_cast<float>(i);
                if (t < 0.0f) break;
                const float way = (1.0f - std::exp(-kDrag * t)) / kDrag;
                const float fall = kGravity * (willow ? 1.5f : 1.0f) * t * t * 0.5f;
                const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(trail);
                dots.add(screenX(shell.x + spark.velocityX * way), screenY(shell.y + spark.velocityY * way + fall),
                         (i == 0 ? 0.95f : 0.65f) * scale, color, light * fade * (i == 0 ? 1.0f : 0.6f));
            }
            dots.add(screenX(shell.x + spark.velocityX * (1.0f - std::exp(-kDrag * age)) / kDrag),
                     screenY(shell.y + spark.velocityY * (1.0f - std::exp(-kDrag * age)) / kDrag +
                             kGravity * (willow ? 1.5f : 1.0f) * age * age * 0.5f),
                     0.5f * scale, SDL_Color{255, 255, 255, 255}, light * 0.8f);
        }
    }
    dots.draw(renderer);
}

SDLUtil::RgbaImage Fireworks::cutOutSky(const SDLUtil::RgbaImage& picture) {
    SDLUtil::RgbaImage result = picture;
    if (picture.empty()) return result;
    const int width = picture.width, height = picture.height;
    const auto index = [width](int x, int y) { return static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x); };
    std::vector<uint8_t> sky(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    std::vector<SDL_Point> open;
    const auto visit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= width || y >= height || sky[index(x, y)] || !isSky(picture.at(x, y))) return;
        sky[index(x, y)] = 1;
        open.push_back(SDL_Point{x, y});
    };
    for (int x = 0; x < width; ++x) visit(x, 0);
    while (!open.empty()) {
        const SDL_Point at = open.back();
        open.pop_back();
        visit(at.x - 1, at.y);
        visit(at.x + 1, at.y);
        visit(at.x, at.y - 1);
        visit(at.x, at.y + 1);
    }
    // The mean of the neighbourhood makes a soft edge
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int open9 = 0, all = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (x + dx < 0 || y + dy < 0 || x + dx >= width || y + dy >= height) continue;
                    ++all;
                    open9 += sky[index(x + dx, y + dy)];
                }
            }
            result.at(x, y)[3] = static_cast<uint8_t>(255 - 255 * open9 / all);
        }
    }
    return result;
}

} // namespace Viceroy
