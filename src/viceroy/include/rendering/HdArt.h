#pragma once

#include <SDL2/SDL.h>

#include <optional>
#include <string>

#include "ImageUtils.h"

namespace Viceroy {

/**
 * High-resolution replacement art.
 *
 * A game texture always keeps its original size, so layout code that measures it stays
 * correct. A larger version can be attached to it, and `renderCopy` then draws that
 * version instead, choosing the stored size closest to the size on screen.
 */
namespace HdArt {

/**
 * Drop-in replacement for SDL_RenderCopy. `src` is given in original pixels. Color,
 * alpha and blend settings made on `texture` apply to the replacement as well.
 */
int renderCopy(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_Rect* dst);

/** Attach `image` as the high-resolution version of `texture`. */
void attach(SDL_Renderer* renderer, SDL_Texture* texture, const SDLUtil::RgbaImage& image);

/** Forget the high-resolution version. Call before destroying a texture. */
void detach(SDL_Texture* texture);

bool isAttached(SDL_Texture* texture);

/** Create a static, linearly filtered, alpha-blended texture. */
SDL_Texture* createTexture(SDL_Renderer* renderer, const SDLUtil::RgbaImage& image);

/** Largest enlargement of the original size worth keeping in memory on this display. */
int maxUsefulScale(SDL_Renderer* renderer);

/** `<root>/pictures/NAME.png` for NAME.PIK. */
std::optional<SDLUtil::RgbaImage> loadPicture(const std::string& root, const std::string& pictureFile);

/** `<root>/sprites/SHEET/NNN<suffix>.png` for sprite NNN (from 000) of SHEET.SS. */
std::optional<SDLUtil::RgbaImage> loadSprite(const std::string& root, const std::string& sheetFile, size_t index,
                                             const std::string& suffix = "");

/** `<root>/map/NAME_V.png`, variants count from 1. */
std::optional<SDLUtil::RgbaImage> loadMapArt(const std::string& root, const std::string& name, int variant);

} // namespace HdArt
} // namespace Viceroy
