#include "rendering/SmoothText.h"

#include "TestFixturePaths.h"
#include "colonize/Font.h"
#include "colonize/MadsPack.h"

#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>

using namespace Viceroy;

namespace {

Colonize::Font loadFont(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    assert(stream);
    return Colonize::Font(Colonize::MadsPack(stream));
}

/** First and last image column with something visible, relative to the start of the text. */
std::pair<int, int> inkRange(const SmoothText::Rendered& rendered) {
    int first = rendered.image.width;
    int last = -1;
    for (int y = 0; y < rendered.image.height; ++y) {
        for (int x = 0; x < rendered.image.width; ++x) {
            if (rendered.image.at(x, y)[3] > 64) {
                first = std::min(first, x);
                last = std::max(last, x);
            }
        }
    }
    return {first + rendered.offsetX, last + rendered.offsetX};
}

} // namespace

int main() {
    const std::filesystem::path assets = ViceroyTest::getAssetsDir();
    const SmoothText::Colors colors{SDL_Color{255, 255, 255, 255}, {}, SDL_Color{0, 0, 0, 255}};
    const Colonize::Font intro = loadFont(assets / "FONTINTR.FF");

    // Without a font file the game keeps its pixel fonts
    assert(!SmoothText::loadFont("no-such-font.ttf"));
    assert(!SmoothText::isActive());
    assert(!SmoothText::render(intro, "Colony", colors, 3.0f, 3.0f));

    assert(SmoothText::loadFont("fonts/AlegreyaSans-Bold.ttf"));
    assert(SmoothText::isActive());

    // Text is never wider than in the pixel font, so buttons and lists still fit
    for (const char* file : {"FONTINTR.FF", "FONTTINY.FF", "FONTSMAL.FF"}) {
        const Colonize::Font font = loadFont(assets / file);
        for (const float scale : {1.0f, 2.25f, 3.0f, 6.0f}) {
            for (const std::string text : {"COLONIZOPEDIA", "Gold: 150608$", "Master Tobacco Planters", "13/14", "iiiiii", "WWWW"}) {
                const auto rendered = SmoothText::render(font, text, colors, scale, scale);
                assert(rendered);
                assert(rendered->width == static_cast<int>(SmoothText::measure(font, text) * scale));
                assert(SmoothText::measure(font, text) <= font.measureTextWidth(text));
                const auto [first, last] = inkRange(*rendered);
                assert(first >= -scale - 1.0f);
                assert(last <= rendered->width + scale + 1.0f);
            }
        }
    }

    // The map and the tutorial have a face of their own, and it falls back to the main one
    const Colonize::Font mapFont = loadFont(assets / "FONTINTR.FF");
    SmoothText::useBookFace(mapFont);
    const std::string colony = "Fort Orange";
    assert(SmoothText::measure(mapFont, colony) == SmoothText::measure(intro, colony));
    assert(SmoothText::loadBookFont("fonts/Caudex-Bold.ttf"));
    const auto onMap = SmoothText::render(mapFont, colony, colors, 3.0f, 3.0f);
    const auto elsewhere = SmoothText::render(intro, colony, colors, 3.0f, 3.0f);
    assert(onMap && elsewhere && onMap->image.pixels != elsewhere->image.pixels);

    // Nothing to draw, or several lines: left to the pixel font
    assert(!SmoothText::render(intro, "", colors, 3.0f, 3.0f));
    assert(!SmoothText::render(intro, "two\nlines", colors, 3.0f, 3.0f));

    // Follows the High-Resolution Art option
    SmoothText::setEnabled(false);
    assert(!SmoothText::isActive());
    assert(SmoothText::measure(intro, "Colony") == intro.measureTextWidth("Colony"));

    std::cout << "Smooth text tests passed" << std::endl;
    return 0;
}
