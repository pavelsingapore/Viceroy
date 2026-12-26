// Exports every sprite and picture of the original game as PNG, using the file
// layout that the HD art loader reads (see docs/hd-art.md).
//
// Usage: export_art <game data folder> <output folder>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "colonize/MadsPack.h"
#include "colonize/Palette.h"
#include "colonize/Picture.h"
#include "colonize/SpriteSheet.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"

namespace fs = std::filesystem;

namespace {

bool writePng(const fs::path& path, const std::vector<uint8_t>& pixels, int width, int height,
              const Colonize::Palette& palette, bool transparentGray, bool transparentZero) {
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
        return false;
    }
    const auto mask = palette.getColor(255);
    const bool hasNonBlackMask = mask.r != 0 || mask.g != 0 || mask.b != 0;
    std::vector<uint8_t> rgba;
    rgba.reserve(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    for (size_t i = 0; i < static_cast<size_t>(width) * static_cast<size_t>(height); ++i) {
        const auto c = palette.getColor(pixels[i]);
        const bool isMask = pixels[i] == 255 ||
                            (hasNonBlackMask && c.r == mask.r && c.g == mask.g && c.b == mask.b);
        const bool clear = (transparentGray && isMask) || (transparentZero && pixels[i] == 0);
        rgba.insert(rgba.end(), {c.r, c.g, c.b, static_cast<uint8_t>(clear ? 0 : 255)});
    }
    fs::create_directories(path.parent_path());
    return stbi_write_png(path.string().c_str(), width, height, 4, rgba.data(), width * 4) != 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: export_art <game data folder> <output folder>\n";
        return 1;
    }
    const fs::path data = argv[1];
    const fs::path out = argv[2];

    std::optional<Colonize::Palette> fallback;
    if (std::ifstream pal(data / "VICEROY.PAL", std::ios::binary); pal) {
        fallback.emplace(pal);
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(data)) {
        files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    int written = 0;
    for (const auto& path : files) {
        const std::string name = path.filename().string();
        const std::string ext = path.extension().string();
        if (ext != ".SS" && ext != ".PIK") {
            continue;
        }
        try {
            std::ifstream file(path, std::ios::binary);
            Colonize::MadsPack pack(file);
            if (ext == ".PIK") {
                Colonize::Picture picture(pack);
                const Colonize::Palette* palette = picture.hasPalette() ? &picture.getPalette()
                                                                         : (fallback ? &*fallback : nullptr);
                if (palette && writePng(out / "pictures" / (path.stem().string() + ".png"), picture.getPixels(),
                                        picture.getWidth(), picture.getHeight(), *palette,
                                        false, name == "OPENBORD.PIK")) {
                    ++written;
                }
                continue;
            }
            Colonize::SpriteSheet sheet(pack);
            const Colonize::Palette* palette = sheet.hasPalette() ? &sheet.getPalette()
                                                                   : (fallback ? &*fallback : nullptr);
            if (!palette) {
                continue;
            }
            const bool transparentGray = name != "TERRAIN.SS" && name != "WOODTILE.SS";
            for (size_t i = 0; i < sheet.getSpriteCount(); ++i) {
                const auto& sprite = sheet.getSprite(i);
                char number[16];
                std::snprintf(number, sizeof(number), "%03zu.png", i);
                if (writePng(out / "sprites" / path.stem() / number, sprite.getPixels(),
                             sprite.getWidth(), sprite.getHeight(), *palette, transparentGray, false)) {
                    ++written;
                }
            }
        } catch (const std::exception& e) {
            std::cerr << name << ": " << e.what() << "\n";
        }
    }
    std::cout << written << " images written to " << out.string() << "\n";
    return 0;
}
