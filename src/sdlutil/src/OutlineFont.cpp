#include "OutlineFont.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace SDLUtil {

struct OutlineFont::Data {
    std::vector<unsigned char> file;
    stbtt_fontinfo info{};
    std::array<int, 10> liningDigits{}; // Glyphs of 0-9 as tall as capitals; 0 where the font has none

    int glyphFor(int character) const {
        if (character >= '0' && character <= '9' && liningDigits[static_cast<size_t>(character - '0')] > 0) {
            return liningDigits[static_cast<size_t>(character - '0')];
        }
        return stbtt_FindGlyphIndex(&info, character);
    }
};

namespace {

/** Bounds-checked big-endian reads from a font file. */
class FontReader {
public:
    explicit FontReader(const std::vector<unsigned char>& bytes) : _bytes(bytes) {}

    size_t u16(size_t at) const {
        return at + 2 <= _bytes.size() ? (static_cast<size_t>(_bytes[at]) << 8) | _bytes[at + 1] : 0;
    }
    size_t u32(size_t at) const { return (u16(at) << 16) | u16(at + 2); }
    bool hasTag(size_t at, const char* tag) const {
        return at + 4 <= _bytes.size() && std::memcmp(_bytes.data() + at, tag, 4) == 0;
    }

private:
    const std::vector<unsigned char>& _bytes;
};

/** Position of a glyph in an OpenType coverage table, or -1. */
int coverageIndex(const FontReader& font, size_t table, size_t glyph) {
    const size_t format = font.u16(table);
    const size_t count = font.u16(table + 2);
    for (size_t i = 0; i < count; ++i) {
        if (format == 1) {
            if (font.u16(table + 4 + i * 2) == glyph) {
                return static_cast<int>(i);
            }
        } else if (format == 2) {
            const size_t range = table + 4 + i * 6;
            const size_t first = font.u16(range);
            if (glyph >= first && glyph <= font.u16(range + 2)) {
                return static_cast<int>(font.u16(range + 4) + glyph - first);
            }
        }
    }
    return -1;
}

/** The glyph that a single substitution lookup puts in place of another, or 0. */
int substitute(const FontReader& font, size_t lookup, size_t glyph) {
    constexpr size_t kSingleSubstitution = 1;
    if (font.u16(lookup) != kSingleSubstitution) {
        return 0;
    }
    const size_t count = font.u16(lookup + 4);
    for (size_t i = 0; i < count; ++i) {
        const size_t table = lookup + font.u16(lookup + 6 + i * 2);
        const int index = coverageIndex(font, table + font.u16(table + 2), glyph);
        if (index < 0) {
            continue;
        }
        if (font.u16(table) == 1) {
            return static_cast<int>((glyph + font.u16(table + 4)) & 0xFFFF);
        }
        if (static_cast<size_t>(index) < font.u16(table + 4)) {
            return static_cast<int>(font.u16(table + 6 + static_cast<size_t>(index) * 2));
        }
    }
    return 0;
}

/**
 * Fonts with old-style digits often hold a second set as tall as the capitals (OpenType feature "lnum").
 * In a game full of numbers those read better: an old-style 0 looks like the letter o.
 */
std::array<int, 10> findLiningDigits(const std::vector<unsigned char>& file, size_t fontOffset,
                                     const stbtt_fontinfo& info) {
    std::array<int, 10> digits{};
    const FontReader font(file);
    size_t gsub = 0;
    const size_t tables = font.u16(fontOffset + 4);
    for (size_t i = 0; i < tables; ++i) {
        const size_t record = fontOffset + 12 + i * 16;
        if (font.hasTag(record, "GSUB")) {
            gsub = font.u32(record + 8);
        }
    }
    if (gsub == 0) {
        return digits;
    }
    const size_t features = gsub + font.u16(gsub + 6);
    const size_t lookups = gsub + font.u16(gsub + 8);
    const size_t featureCount = font.u16(features);
    for (size_t i = 0; i < featureCount; ++i) {
        const size_t record = features + 2 + i * 6;
        if (!font.hasTag(record, "lnum")) {
            continue;
        }
        const size_t feature = features + font.u16(record + 4);
        const size_t lookupCount = font.u16(feature + 2);
        for (size_t k = 0; k < lookupCount; ++k) {
            const size_t lookup = lookups + font.u16(lookups + 2 + font.u16(feature + 4 + k * 2) * 2);
            for (size_t digit = 0; digit < digits.size(); ++digit) {
                const int plain = stbtt_FindGlyphIndex(&info, static_cast<int>('0' + digit));
                const int lining = substitute(font, lookup, static_cast<size_t>(plain));
                if (lining > 0 && lining < info.numGlyphs) {
                    digits[digit] = lining;
                }
            }
        }
        break;
    }
    return digits;
}

} // namespace

OutlineFont::OutlineFont() : _data(std::make_unique<Data>()) {}
OutlineFont::~OutlineFont() = default;

std::unique_ptr<OutlineFont> OutlineFont::load(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return nullptr;
    }
    std::unique_ptr<OutlineFont> font(new OutlineFont());
    Data& data = *font->_data;
    data.file.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    if (data.file.size() < 12) {
        return nullptr;
    }
    const int offset = stbtt_GetFontOffsetForIndex(data.file.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&data.info, data.file.data(), offset)) {
        return nullptr;
    }
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (!stbtt_GetCodepointBox(&data.info, 'H', &x0, &y0, &x1, &y1) || y1 <= 0) {
        return nullptr;
    }
    font->_capHeight = y1;
    data.liningDigits = findLiningDigits(data.file, static_cast<size_t>(offset), data.info);
    return font;
}

int OutlineFont::advance(int character, int next) const {
    int width = 0;
    int bearing = 0;
    const int glyph = _data->glyphFor(character);
    stbtt_GetGlyphHMetrics(&_data->info, glyph, &width, &bearing);
    return next ? width + stbtt_GetGlyphKernAdvance(&_data->info, glyph, _data->glyphFor(next)) : width;
}

OutlineFont::Glyph OutlineFont::rasterize(int character, float scaleX, float scaleY, float shiftX) const {
    Glyph glyph;
    int right = 0;
    int bottom = 0;
    const int index = _data->glyphFor(character);
    stbtt_GetGlyphBitmapBoxSubpixel(&_data->info, index, scaleX, scaleY, shiftX, 0.0f,
                                    &glyph.left, &glyph.top, &right, &bottom);
    glyph.width = right - glyph.left;
    glyph.height = bottom - glyph.top;
    if (glyph.width <= 0 || glyph.height <= 0) {
        glyph.width = glyph.height = 0;
        return glyph;
    }
    glyph.coverage.resize(static_cast<size_t>(glyph.width) * static_cast<size_t>(glyph.height));
    stbtt_MakeGlyphBitmapSubpixel(&_data->info, glyph.coverage.data(), glyph.width, glyph.height, glyph.width,
                                  scaleX, scaleY, shiftX, 0.0f, index);
    return glyph;
}

} // namespace SDLUtil
