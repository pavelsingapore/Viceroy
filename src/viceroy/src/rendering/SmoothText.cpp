#include "rendering/SmoothText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <memory>

#include "OutlineFont.h"

namespace Viceroy::SmoothText {

namespace {

constexpr uint8_t kPixelText = 0x0F;
constexpr uint8_t kPixelHighlight = 0x07;
constexpr uint8_t kPixelShadow = 0x08;

// Size of the letters compared with the pixel fonts.
constexpr float kLetterSize = 0.88f;

// How far a string may be widened or narrowed before the space between letters changes instead.
constexpr float kMaxWiden = 1.06f;
constexpr float kMaxNarrow = 0.78f;

// The green of most texts is hard to read at small sizes on dark wood, so smooth letters are lighter.
constexpr SDL_Color kPixelFontGreen{85, 149, 52, 255};
constexpr SDL_Color kSmoothGreen{128, 192, 84, 255};

std::unique_ptr<SDLUtil::OutlineFont> g_font;
std::unique_ptr<SDLUtil::OutlineFont> g_bookFont;
std::vector<const Colonize::Font*> g_bookFaceUsers;
bool g_enabled = true;

const SDLUtil::OutlineFont& outlineFor(const Colonize::Font& font) {
    const bool isBookText = std::find(g_bookFaceUsers.begin(), g_bookFaceUsers.end(), &font) != g_bookFaceUsers.end();
    return (isBookText && g_bookFont) ? *g_bookFont : *g_font;
}

/** What the glyphs of a pixel font tell about its size and coloring. */
struct PixelFontStyle {
    int capTop = 0;
    int baseline = 0;
    bool capitalsOnly = false; // Lowercase letters look like capitals
    uint8_t bodyPixel = kPixelText;
    bool hasHighlight = false;
    bool hasShadow = false;
};

PixelFontStyle inspect(const Colonize::Font& font) {
    PixelFontStyle style;
    std::array<int, 256> count{};
    for (int c = '!'; c <= '~'; ++c) {
        for (const uint8_t pixel : font.getCharacterPixels(static_cast<char>(c))) {
            ++count[pixel];
        }
    }
    for (const uint8_t pixel : {kPixelHighlight, kPixelShadow}) {
        if (count[pixel] > count[style.bodyPixel]) {
            style.bodyPixel = pixel;
        }
    }
    style.hasHighlight = style.bodyPixel == kPixelText && count[kPixelHighlight] > 0;
    style.hasShadow = style.bodyPixel != kPixelShadow && count[kPixelShadow] > 0;

    // Capital height from an H. Its highlights and shadows may reach one row further down.
    const auto& pixels = font.getCharacterPixels('H');
    const int width = font.getCharPixelWidth('H');
    int top = -1;
    int bottom = -1;
    for (size_t i = 0; width > 0 && i < pixels.size(); ++i) {
        if (pixels[i] == style.bodyPixel) {
            const int row = static_cast<int>(i) / width;
            top = (top < 0) ? row : top;
            bottom = row + 1;
        }
    }
    style.capTop = std::max(0, top);
    style.baseline = (bottom > style.capTop) ? bottom : std::max(1, static_cast<int>(font.getMaxHeight()) - 1);
    style.capitalsOnly = font.getCharacterPixels('a') == font.getCharacterPixels('A') &&
                         font.getCharacterPixels('g') == font.getCharacterPixels('G');
    return style;
}

int characterWidth(const Colonize::Font& font, char c) {
    return (c == ' ') ? font.measureTextWidth(" ") : font.getCharWidth(c);
}

int shownCharacter(const PixelFontStyle& style, char c) {
    return style.capitalsOnly ? std::toupper(static_cast<unsigned char>(c)) : c;
}

/** Distance to the next character as a share of the capital height. */
float relativeAdvance(const SDLUtil::OutlineFont& outline, int character, int next) {
    if (character == '$') {
        return 0.9f;
    }
    return static_cast<float>(outline.advance(character, next == '$' ? 0 : next)) /
           static_cast<float>(outline.capHeight());
}

int measureWith(const Colonize::Font& font, const PixelFontStyle& style, const std::string& text) {
    const SDLUtil::OutlineFont& outline = outlineFor(font);
    int pixelWidth = 0;
    float natural = 0.0f;
    int previous = 0;
    for (const char raw : text) {
        const char c = static_cast<char>(raw & 0x7F);
        const int width = characterWidth(font, c);
        if (width <= 0) {
            continue;
        }
        pixelWidth += width;
        const int character = shownCharacter(style, c);
        natural += previous ? relativeAdvance(outline, previous, character) : 0.0f;
        previous = character;
    }
    if (!previous) {
        return pixelWidth;
    }
    natural += relativeAdvance(outline, previous, 0);
    const float capHeight = static_cast<float>(style.baseline - style.capTop) * kLetterSize;
    return std::clamp(static_cast<int>(std::lround(natural * capHeight)), 1, pixelWidth);
}

/** The pixel fonts hold a coin in place of the dollar sign: a ring with a dot. */
SDLUtil::OutlineFont::Glyph makeCoin(float centerX, float capHeight) {
    const float radius = std::max(1.5f, capHeight * 0.36f);
    const float stroke = std::max(1.0f, capHeight * 0.13f);
    const float centerY = -capHeight * 0.5f;
    SDLUtil::OutlineFont::Glyph glyph;
    glyph.left = static_cast<int>(std::floor(centerX - radius - 1.0f));
    glyph.top = static_cast<int>(std::floor(centerY - radius - 1.0f));
    glyph.width = static_cast<int>(std::ceil(centerX + radius + 1.0f)) - glyph.left;
    glyph.height = static_cast<int>(std::ceil(centerY + radius + 1.0f)) - glyph.top;
    glyph.coverage.resize(static_cast<size_t>(glyph.width) * static_cast<size_t>(glyph.height));
    for (int y = 0; y < glyph.height; ++y) {
        for (int x = 0; x < glyph.width; ++x) {
            const float distance = std::hypot(glyph.left + x + 0.5f - centerX, glyph.top + y + 0.5f - centerY);
            const float ring = std::abs(distance - (radius - stroke * 0.5f)) - stroke * 0.5f;
            const float dot = distance - stroke * 0.6f;
            glyph.coverage[static_cast<size_t>(y) * glyph.width + x] = static_cast<uint8_t>(
                std::lround(255.0f * std::clamp(0.5f - std::min(ring, dot), 0.0f, 1.0f)));
        }
    }
    return glyph;
}

void blend(uint8_t* pixel, SDL_Color color, uint8_t coverage) {
    const float alpha = (coverage / 255.0f) * (color.a / 255.0f);
    if (alpha <= 0.0f) {
        return;
    }
    const float under = (pixel[3] / 255.0f) * (1.0f - alpha);
    const float total = alpha + under;
    const auto mix = [&](uint8_t below, uint8_t above) {
        return static_cast<uint8_t>(std::lround((above * alpha + below * under) / total));
    };
    pixel[0] = mix(pixel[0], color.r);
    pixel[1] = mix(pixel[1], color.g);
    pixel[2] = mix(pixel[2], color.b);
    pixel[3] = static_cast<uint8_t>(std::lround(255.0f * std::min(1.0f, total)));
}

SDL_Color mixColors(SDL_Color from, SDL_Color to, float share) {
    const auto mix = [&](uint8_t a, uint8_t b) { return static_cast<uint8_t>(std::lround(a + (b - a) * share)); };
    return SDL_Color{mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b), from.a};
}

bool sameColor(SDL_Color a, SDL_Color b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

SDL_Color readable(SDL_Color color) {
    return sameColor(color, kPixelFontGreen) ? kSmoothGreen : color;
}

} // namespace

bool loadFont(const std::string& path) {
    g_font = SDLUtil::OutlineFont::load(path);
    return g_font != nullptr;
}

bool loadBookFont(const std::string& path) {
    g_bookFont = SDLUtil::OutlineFont::load(path);
    return g_bookFont != nullptr;
}

void useBookFace(const Colonize::Font& font) {
    g_bookFaceUsers.push_back(&font);
}

void setEnabled(bool enabled) {
    g_enabled = enabled;
}

bool isActive() {
    return g_enabled && g_font != nullptr;
}

int measure(const Colonize::Font& font, const std::string& text) {
    if (!isActive() || text.empty() || text.find('\n') != std::string::npos) {
        return font.measureTextWidth(text);
    }
    return measureWith(font, inspect(font), text);
}

std::optional<Rendered> render(const Colonize::Font& font, const std::string& text, const Colors& colors,
                               float scaleX, float scaleY,
                               const std::vector<bool>& hotkeys, const Colors& hotkeyColors) {
    if (!isActive() || text.empty() || scaleX <= 0.0f || scaleY <= 0.0f ||
        text.find('\n') != std::string::npos) {
        return std::nullopt;
    }

    const SDLUtil::OutlineFont& outline = outlineFor(font);
    const PixelFontStyle style = inspect(font);
    const float middle = static_cast<float>(style.capTop + style.baseline) * 0.5f * scaleY;
    const int capPixels = std::max(1, static_cast<int>(std::lround(
        static_cast<float>(style.baseline - style.capTop) * scaleY * kLetterSize)));
    const int capTop = static_cast<int>(std::lround(middle - static_cast<float>(capPixels) * 0.5f));
    const int baseline = capTop + capPixels;
    const float capHeight = static_cast<float>(baseline - capTop);
    const float unitY = capHeight / static_cast<float>(outline.capHeight());
    const float unitX = unitY * scaleX / scaleY;

    // Characters the pixel font does not have take no space and are not drawn.
    struct Item {
        int character;
        SDL_Color body;
        SDL_Color highlight;
        SDL_Color shadow;
    };
    std::vector<Item> items;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = static_cast<char>(text[i] & 0x7F);
        if (characterWidth(font, c) <= 0) {
            continue;
        }
        const Colors& own = (i < hotkeys.size() && hotkeys[i]) ? hotkeyColors : colors;
        const SDL_Color body = style.bodyPixel == kPixelHighlight ? own.highlight
                             : style.bodyPixel == kPixelShadow    ? own.shadow
                                                                  : own.text;
        items.push_back(Item{shownCharacter(style, c), readable(body.a ? body : own.text), own.highlight, own.shadow});
    }
    if (items.empty()) {
        return std::nullopt;
    }

    const auto advanceOf = [&](size_t i) {
        const int next = (i + 1 < items.size()) ? items[i + 1].character : 0;
        return relativeAdvance(outline, items[i].character, next) * capHeight * scaleX / scaleY;
    };
    float natural = 0.0f;
    for (size_t i = 0; i < items.size(); ++i) {
        natural += advanceOf(i);
    }
    const float target = static_cast<float>(measureWith(font, style, text)) * scaleX;
    const float stretch = natural > 0.0f ? std::clamp(target / natural, kMaxNarrow, kMaxWiden) : 1.0f;
    const float tracking = (target - natural * stretch) / static_cast<float>(items.size());

    const bool drawShadow = style.hasShadow;
    const int shadowX = std::max(1, static_cast<int>(std::lround(scaleX * 0.5f)));
    const int shadowY = std::max(1, static_cast<int>(std::lround(scaleY * 0.5f)));
    const int padX = static_cast<int>(std::ceil(capHeight * 0.4f)) + shadowX;
    const int padY = static_cast<int>(std::ceil(capHeight * 0.6f)) + shadowY;

    Rendered out;
    out.offsetX = -padX;
    out.offsetY = capTop - padY;
    out.width = static_cast<int>(target);
    out.height = static_cast<int>(font.getMaxHeight() * scaleY);
    out.capCenterY = static_cast<float>(capTop + baseline) * 0.5f;
    out.image.width = static_cast<int>(std::ceil(target)) + padX * 2;
    out.image.height = baseline - capTop + padY * 2;
    out.image.pixels.assign(static_cast<size_t>(out.image.width) * static_cast<size_t>(out.image.height) * 4, 0);

    struct Placed {
        SDLUtil::OutlineFont::Glyph glyph;
        int penX;
        const Item* item;
    };
    std::vector<Placed> placed;
    float pen = static_cast<float>(padX) + tracking * 0.5f;
    for (size_t i = 0; i < items.size(); ++i) {
        const float width = advanceOf(i) * stretch;
        const int whole = static_cast<int>(std::floor(pen));
        const float rest = pen - static_cast<float>(whole);
        if (items[i].character == '$') {
            placed.push_back(Placed{makeCoin(rest + width * 0.5f, capHeight), whole, &items[i]});
        } else if (items[i].character != ' ') {
            placed.push_back(Placed{outline.rasterize(items[i].character, unitX * stretch, unitY, rest), whole, &items[i]});
        }
        pen += width + tracking;
    }

    const int baselineInImage = baseline - out.offsetY;
    const auto paint = [&](const Placed& p, int dx, int dy, auto&& colorAt) {
        for (int y = 0; y < p.glyph.height; ++y) {
            const int row = baselineInImage + p.glyph.top + y + dy;
            if (row < 0 || row >= out.image.height) {
                continue;
            }
            for (int x = 0; x < p.glyph.width; ++x) {
                const int column = p.penX + p.glyph.left + x + dx;
                const uint8_t coverage = p.glyph.coverage[static_cast<size_t>(y) * p.glyph.width + x];
                if (coverage && column >= 0 && column < out.image.width) {
                    blend(out.image.at(column, row), colorAt(row), coverage);
                }
            }
        }
    };

    if (drawShadow) {
        for (const Placed& p : placed) {
            if (!sameColor(p.item->shadow, p.item->body)) {
                paint(p, shadowX, shadowY, [&](int) { return p.item->shadow; });
            }
        }
    }
    for (const Placed& p : placed) {
        const bool shaded = style.hasHighlight && p.item->highlight.a > 0;
        paint(p, 0, 0, [&](int row) {
            if (!shaded) {
                return p.item->body;
            }
            // The pixel fonts end their strokes in the highlight color; here it fades in towards the baseline.
            const float depth = static_cast<float>(row - (capTop - out.offsetY)) / capHeight;
            return mixColors(p.item->body, p.item->highlight, std::clamp((depth - 0.55f) / 0.45f, 0.0f, 1.0f) * 0.6f);
        });
    }
    return out;
}

} // namespace Viceroy::SmoothText
