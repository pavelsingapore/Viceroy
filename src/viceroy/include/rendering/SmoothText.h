#pragma once

#include <SDL2/SDL.h>

#include <optional>
#include <string>
#include <vector>

#include "ImageUtils.h"
#include "colonize/Font.h"

namespace Viceroy {

/**
 * Text drawn from an outline font at screen resolution, in place of the enlarged pixel fonts.
 *
 * The letters are slightly smaller than in the pixel fonts and stay on the middle of their lines.
 * A string is never wider than in its pixel font, so it fits wherever the original did. Code that
 * places text must take widths from measure(), or from the helpers built on it.
 */
namespace SmoothText {

/** Load the outline font. Without one, the game keeps the pixel fonts. */
bool loadFont(const std::string& path);

/** Load a second, old-style face for the map and the tutorial. Without one, they use the main font. */
bool loadBookFont(const std::string& path);

/** Draw everything written in this pixel font with the book face. The font must stay in place. */
void useBookFace(const Colonize::Font& font);

/** Follows the High-Resolution Art option. */
void setEnabled(bool enabled);

bool isActive();

/** The three colors a pixel font can use. */
struct Colors {
    SDL_Color text{255, 255, 255, 255};
    SDL_Color highlight{0, 0, 0, 0};
    SDL_Color shadow{0, 0, 0, 0};
};

struct Rendered {
    SDLUtil::RgbaImage image;
    int offsetX = 0; // Where the image goes, relative to the top left corner of the text
    int offsetY = 0;
    int width = 0;   // measure() and the line height of the pixel font, on screen
    int height = 0;
    float capCenterY = 0.0f; // Middle of the capitals, below the top of the text
};

/** Width of a text in original pixels, as it will be drawn: smooth, or in the pixel font. */
int measure(const Colonize::Font& font, const std::string& text);

/**
 * Render one line of text. Nothing when smooth text is off or the text has nothing to draw.
 * @param hotkeyColors Colors of the characters marked in `hotkeys` (same length as `text`).
 */
std::optional<Rendered> render(const Colonize::Font& font, const std::string& text, const Colors& colors,
                               float scaleX, float scaleY,
                               const std::vector<bool>& hotkeys = {}, const Colors& hotkeyColors = {});

} // namespace SmoothText

} // namespace Viceroy
