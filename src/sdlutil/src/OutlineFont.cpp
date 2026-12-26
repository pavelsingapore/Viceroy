#include "OutlineFont.h"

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
};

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
    return font;
}

int OutlineFont::advance(int character, int next) const {
    int width = 0;
    int bearing = 0;
    stbtt_GetCodepointHMetrics(&_data->info, character, &width, &bearing);
    return next ? width + stbtt_GetCodepointKernAdvance(&_data->info, character, next) : width;
}

OutlineFont::Glyph OutlineFont::rasterize(int character, float scaleX, float scaleY, float shiftX) const {
    Glyph glyph;
    int right = 0;
    int bottom = 0;
    stbtt_GetCodepointBitmapBoxSubpixel(&_data->info, character, scaleX, scaleY, shiftX, 0.0f,
                                        &glyph.left, &glyph.top, &right, &bottom);
    glyph.width = right - glyph.left;
    glyph.height = bottom - glyph.top;
    if (glyph.width <= 0 || glyph.height <= 0) {
        glyph.width = glyph.height = 0;
        return glyph;
    }
    glyph.coverage.resize(static_cast<size_t>(glyph.width) * static_cast<size_t>(glyph.height));
    stbtt_MakeCodepointBitmapSubpixel(&_data->info, glyph.coverage.data(), glyph.width, glyph.height, glyph.width,
                                      scaleX, scaleY, shiftX, 0.0f, character);
    return glyph;
}

} // namespace SDLUtil
