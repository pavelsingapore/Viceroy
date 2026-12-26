#include "ImageUtils.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace SDLUtil {

namespace {

struct Tap {
    int first = 0;
    std::vector<float> weights;
};

// Source pixels and weights that make up each destination pixel along one axis.
std::vector<Tap> buildTaps(int from, int to) {
    std::vector<Tap> taps(static_cast<size_t>(to));
    const double ratio = static_cast<double>(from) / static_cast<double>(to);
    for (int i = 0; i < to; ++i) {
        Tap& tap = taps[static_cast<size_t>(i)];
        if (ratio > 1.0) {
            const double begin = i * ratio;
            const double end = begin + ratio;
            tap.first = std::min(static_cast<int>(begin), from - 1);
            const int last = std::min(static_cast<int>(std::ceil(end - 1e-9)), from);
            for (int s = tap.first; s < last; ++s) {
                const double covered = std::min(end, s + 1.0) - std::max(begin, static_cast<double>(s));
                tap.weights.push_back(static_cast<float>(covered / ratio));
            }
        } else {
            const double center = (i + 0.5) * ratio - 0.5;
            const int left = static_cast<int>(std::floor(center));
            const float t = static_cast<float>(center - left);
            tap.first = std::clamp(left, 0, from - 1);
            const int right = std::clamp(left + 1, 0, from - 1);
            if (right == tap.first) {
                tap.weights = {1.0f};
            } else {
                tap.weights = {1.0f - t, t};
            }
        }
    }
    return taps;
}

} // namespace

std::optional<RgbaImage> loadPng(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    int width = 0;
    int height = 0;
    int channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> data(
        stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()),
                              &width, &height, &channels, 4),
        stbi_image_free);
    if (!data || width <= 0 || height <= 0) {
        return std::nullopt;
    }
    RgbaImage image;
    image.width = width;
    image.height = height;
    image.pixels.assign(data.get(), data.get() + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    return image;
}

RgbaImage resizeImage(const RgbaImage& source, int width, int height) {
    if (source.empty() || width <= 0 || height <= 0) {
        return {};
    }
    if (source.width == width && source.height == height) {
        return source;
    }

    const auto tapsX = buildTaps(source.width, width);
    const auto tapsY = buildTaps(source.height, height);

    // Horizontal pass into premultiplied floats, then vertical pass.
    std::vector<float> rows(static_cast<size_t>(width) * static_cast<size_t>(source.height) * 4, 0.0f);
    for (int y = 0; y < source.height; ++y) {
        const uint8_t* in = source.at(0, y);
        float* out = rows.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 4;
        for (int x = 0; x < width; ++x, out += 4) {
            const Tap& tap = tapsX[static_cast<size_t>(x)];
            const uint8_t* p = in + static_cast<size_t>(tap.first) * 4;
            for (const float weight : tap.weights) {
                const float alpha = weight * static_cast<float>(p[3]);
                out[0] += static_cast<float>(p[0]) * alpha;
                out[1] += static_cast<float>(p[1]) * alpha;
                out[2] += static_cast<float>(p[2]) * alpha;
                out[3] += alpha;
                p += 4;
            }
        }
    }

    RgbaImage result;
    result.width = width;
    result.height = height;
    result.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    std::vector<float> line(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        std::fill(line.begin(), line.end(), 0.0f);
        const Tap& tap = tapsY[static_cast<size_t>(y)];
        for (size_t k = 0; k < tap.weights.size(); ++k) {
            const float weight = tap.weights[k];
            const float* in = rows.data() + (static_cast<size_t>(tap.first) + k) * static_cast<size_t>(width) * 4;
            for (size_t i = 0; i < line.size(); ++i) {
                line[i] += in[i] * weight;
            }
        }
        uint8_t* out = result.at(0, y);
        for (int x = 0; x < width; ++x, out += 4) {
            const float* p = line.data() + static_cast<size_t>(x) * 4;
            const float alpha = p[3];
            for (int c = 0; c < 3; ++c) {
                out[c] = alpha > 0.0f ? static_cast<uint8_t>(std::clamp(p[c] / alpha + 0.5f, 0.0f, 255.0f)) : 0;
            }
            out[3] = static_cast<uint8_t>(std::clamp(alpha + 0.5f, 0.0f, 255.0f));
        }
    }
    return result;
}

RgbaImage resizeImageNearest(const RgbaImage& source, int width, int height) {
    if (source.empty() || width <= 0 || height <= 0) {
        return {};
    }
    RgbaImage result;
    result.width = width;
    result.height = height;
    result.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    for (int y = 0; y < height; ++y) {
        const int sy = static_cast<int>((static_cast<int64_t>(y) * 2 + 1) * source.height / (2 * height));
        for (int x = 0; x < width; ++x) {
            const int sx = static_cast<int>((static_cast<int64_t>(x) * 2 + 1) * source.width / (2 * width));
            std::copy_n(source.at(sx, sy), 4, result.at(x, y));
        }
    }
    return result;
}

} // namespace SDLUtil
