#include "widgets/GoodsBar.h"
#include "rendering/HdArt.h"
#include <cmath>

namespace Viceroy::GoodsBar {

void renderCells(SDL_Renderer* renderer, SDL_Texture* picture, int sourceY, float scaleX, float scaleY) {
    constexpr int kSourceCellWidth = 19;
    constexpr int kHalf = kCellWidth / 2;

    const auto copy = [&](int sourceX, int x) {
        const int left = static_cast<int>(std::lround(x * scaleX));
        const int right = static_cast<int>(std::lround((x + kHalf) * scaleX));
        const int top = static_cast<int>(std::lround(kY * scaleY));
        const int bottom = static_cast<int>(std::lround((kY + kHeight) * scaleY));
        const SDL_Rect source{sourceX, sourceY, kHalf, kHeight};
        const SDL_Rect target{left, top, right - left, bottom - top};
        HdArt::renderCopy(renderer, picture, &source, &target);
    };

    for (int i = 0; i < kCellCount; ++i) {
        const int sourceX = i * kSourceCellWidth;
        const int x = i * kCellWidth;
        // The halves overlap in the plain middle of the source cell; only the last cell ends with a border.
        const int rightHalf = (i < kCellCount - 1) ? kSourceCellWidth - kHalf : kSourceCellWidth + 1 - kHalf;
        copy(sourceX, x);
        copy(sourceX + rightHalf, x + kHalf);
    }
}

} // namespace Viceroy::GoodsBar
