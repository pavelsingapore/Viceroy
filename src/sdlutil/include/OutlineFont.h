#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace SDLUtil {

/** A TrueType font. Sizes are given in pixels per font unit, separately for each axis. */
class OutlineFont {
public:
    /** Read a font file. Returns nothing when the file is missing or damaged. */
    static std::unique_ptr<OutlineFont> load(const std::string& path);
    ~OutlineFont();

    OutlineFont(const OutlineFont&) = delete;
    OutlineFont& operator=(const OutlineFont&) = delete;

    /** Height of a capital H in font units. */
    int capHeight() const { return _capHeight; }

    /** Distance to the next character in font units, kerning included. `next` may be 0. */
    int advance(int character, int next) const;

    struct Glyph {
        int left = 0; // Position of the coverage relative to the pen, in whole pixels
        int top = 0;  // Relative to the baseline, negative above it
        int width = 0;
        int height = 0;
        std::vector<uint8_t> coverage;
    };

    /** Rasterize a character whose pen stands `shiftX` (0 to 1) right of a pixel edge. */
    Glyph rasterize(int character, float scaleX, float scaleY, float shiftX) const;

private:
    OutlineFont();

    struct Data;
    std::unique_ptr<Data> _data;
    int _capHeight = 0;
};

} // namespace SDLUtil
