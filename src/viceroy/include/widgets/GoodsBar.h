#pragma once

#include <SDL2/SDL.h>

namespace Viceroy::GoodsBar {

// Row of 16 goods cells along the bottom of the Colony and Europe screens, across the full 320 pixels.
constexpr int kCellCount = 16;
constexpr int kCellWidth = 20;
constexpr int kY = 179;
constexpr int kHeight = 21;

/** Cell with its borders. Neighbouring cells share a border column. */
constexpr SDL_Rect cellRect(int index) {
    return SDL_Rect{index * kCellWidth, kY, index < kCellCount - 1 ? kCellWidth + 1 : kCellWidth, kHeight};
}

/** Middle of a cell, halfway between its borders. */
constexpr float cellCenter(int index) {
    const SDL_Rect cell = cellRect(index);
    return static_cast<float>(cell.x) + static_cast<float>(cell.w) * 0.5f;
}

/** Cell under a point in 320x200 space, or -1. */
constexpr int cellAt(int vx, int vy) {
    return (vx >= 0 && vx < kCellCount * kCellWidth && vy >= kY && vy < kY + kHeight) ? vx / kCellWidth : -1;
}

/**
 * Draw the empty cells. The original pictures hold 16 cells of 19 pixels and an exit button,
 * so each cell is widened by one pixel and the last one covers the button.
 * @param sourceY Top of the cells in the picture.
 */
void renderCells(SDL_Renderer* renderer, SDL_Texture* picture, int sourceY, float scaleX, float scaleY);

} // namespace Viceroy::GoodsBar
