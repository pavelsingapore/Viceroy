#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace SDLUtil {

/** Straight-alpha RGBA image, 4 bytes per pixel, rows packed. */
struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;

    bool empty() const { return width <= 0 || height <= 0; }
    const uint8_t* at(int x, int y) const {
        return pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4;
    }
    uint8_t* at(int x, int y) {
        return pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4;
    }
};

/** Read a PNG file. Returns nothing when the file is missing or damaged. */
std::optional<RgbaImage> loadPng(const std::string& path);

/**
 * Resize with area averaging (shrinking) or linear interpolation (enlarging).
 * Colors are weighted by alpha, so transparent edges do not pick up a fringe.
 */
RgbaImage resizeImage(const RgbaImage& source, int width, int height);

/** Enlarge or shrink by picking the nearest source pixel, keeping hard pixel edges. */
RgbaImage resizeImageNearest(const RgbaImage& source, int width, int height);

} // namespace SDLUtil
