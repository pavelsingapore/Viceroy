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
 * The pixel fonts stay in charge of the layout: a string is fitted to exactly the width it has
 * in the pixel font, on the same baseline and with the same capital height. Code that measures,
 * wraps or aligns text needs no changes.
 */
namespace SmoothText {

/** Load the outline font. Without one, the game keeps the pixel fonts. */
bool loadFont(const std::string& path);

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
    int width = 0;   // Size the same text has in the pixel font, on screen
    int height = 0;
    float capCenterY = 0.0f; // Middle of the capitals, below the top of the text
};

/**
 * Render one line of text. Nothing when smooth text is off or the text has nothing to draw.
 * @param hotkeyColors Colors of the characters marked in `hotkeys` (same length as `text`).
 */
std::optional<Rendered> render(const Colonize::Font& font, const std::string& text, const Colors& colors,
                               float scaleX, float scaleY,
                               const std::vector<bool>& hotkeys = {}, const Colors& hotkeyColors = {});

} // namespace SmoothText

} // namespace Viceroy
