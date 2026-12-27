#include "AssetManager.h"
#include "TextureUtils.h"
#include "rendering/LayeredMap.h"
#include <algorithm>
#include <fstream>
#include <future>
#include <iostream>
#include <optional>
#include <thread>
#include <unordered_set>

namespace Viceroy {

AssetManager::AssetManager() = default;

AssetManager::~AssetManager() {
    _layeredMap.reset();
    clearCache();
}

void AssetManager::initialize(SDL_Renderer* renderer, const std::string& assetsPath) {
    _renderer = renderer;
    _assetsPath = assetsPath;
    
    // Ensure path ends with separator
    if (!_assetsPath.empty() && _assetsPath.back() != '/') {
        _assetsPath += '/';
    }

    // Load CYCLE.DAT if available, keeping cycling disabled (phase 0) until ticked
    _waterColorCycle = Colonize::ColorCycle{};
    _waterColorCycle.loadFromFile(getFullPath("CYCLE.DAT"));
    _waterColorCycle.setEnabled(false);
    _appliedWaterCycleGeneration = _waterColorCycle.getGeneration();
}

void AssetManager::setHdArtPath(const std::string& path) {
    if (path != _hdArtPath) {
        _hdArtPath = path;
        clearCache();
    }
}

void AssetManager::setHdArtEnabled(bool enabled) {
    if (enabled != _hdArtEnabled) {
        _hdArtEnabled = enabled;
        clearCache();
    }
}

LayeredMap* AssetManager::getLayeredMap() {
    if (!_hdArtEnabled || !_renderer) {
        return nullptr;
    }
    if (!_layeredMap) {
        _layeredMap = std::make_unique<LayeredMap>();
    }
    return _layeredMap.get();
}

void AssetManager::setDefaultPalette(std::shared_ptr<Colonize::Palette> palette) {
    _defaultPalette = palette;
}

// One board for everything made of wood, as large as the original screen (320x200).
static const std::string kWoodBoard = "WOOD";

/** The pixels of a texture that was just made from original art. */
static SDLUtil::RgbaImage toImage(const std::vector<uint8_t>& pixels, int width, int height, const Colonize::Palette& palette,
                                  bool useTransparency, bool transparentGray) {
    SDLUtil::RgbaImage image;
    SDL_Surface* raw = SDLUtil::createSurfaceFromIndexedPixels(pixels, width, height, palette, 0, useTransparency, transparentGray);
    SDL_Surface* surface = raw ? SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0) : nullptr;
    if (raw) SDL_FreeSurface(raw);
    if (!surface) return image;
    image.width = width;
    image.height = height;
    for (int y = 0; y < height; ++y) {
        const auto* row = static_cast<const uint8_t*>(surface->pixels) + static_cast<ptrdiff_t>(y) * surface->pitch;
        image.pixels.insert(image.pixels.end(), row, row + static_cast<ptrdiff_t>(width) * 4);
    }
    SDL_FreeSurface(surface);
    return image;
}

/** Original pixels by which film art at 16 or 8 times the original size is larger on every side. */
static int filmArtMargin(const SDLUtil::RgbaImage& art, int width, int height) {
    for (const int scale : {16, 8}) {
        const int margin = (art.width / scale - width) / 2;
        if (margin >= 0 && art.width == scale * (width + 2 * margin) && art.height == scale * (height + 2 * margin)) {
            return margin;
        }
    }
    return 0;
}

/** The king and the banners of the throne room (ThroneRoomScreen). KING.SS belongs to the dialogs. */
static bool isThroneRoomSheet(const std::string& filename) {
    static const std::unordered_set<std::string> kSheets = {
        "KING1.SS",   "KINGLOSE.SS", "KINGWIN.SS", "ENGLND1.SS", "ENGLND2.SS", "FRANCE1.SS",
        "FRANCE2.SS", "SPAIN1.SS",   "SPAIN2.SS",  "DUTCH1.SS",  "DUTCH2.SS"};
    return kSheets.contains(filename);
}

/** The films and the signature have hundreds of small frames; without art of their own they are smoothed. */
static bool isFilmSheet(const std::string& filename) {
    return filename.starts_with("OPEN") || filename.starts_with("CLOS-") || filename.starts_with("DEC-") ||
           filename.starts_with("MPS") || isThroneRoomSheet(filename);
}

std::string AssetManager::getFullPath(const std::string& filename) const {
    return _assetsPath + filename;
}

std::shared_ptr<const CachedTexture> AssetManager::loadPicture(const std::string& filename) {
    // Check if already loaded
    auto it = _pictures.find(filename);
    if (it != _pictures.end()) {
        return it->second;
    }
    
    if (!_renderer) {
        std::cerr << "AssetManager: Renderer not initialized" << std::endl;
        return nullptr;
    }
    
    std::string fullPath = getFullPath(filename);
    std::ifstream file(fullPath, std::ios::binary);
    if (!file) {
        std::cerr << "AssetManager: Could not open " << fullPath << std::endl;
        return nullptr;
    }
    
    try {
        Colonize::MadsPack pack(file);
        Colonize::Picture picture(pack);
        
        int width = picture.getWidth();
        int height = picture.getHeight();
        const auto& pixels = picture.getPixels();
        
        // Get palette (prefer embedded, fall back to default)
        const Colonize::Palette* palette = nullptr;
        if (picture.hasPalette()) {
            palette = &picture.getPalette();
        } else if (_defaultPalette) {
            palette = _defaultPalette.get();
        }
        
        if (!palette) {
            std::cerr << "AssetManager: No palette available for " << filename << std::endl;
            return nullptr;
        }
        
        // Create true RGB texture (converted from indexed at load time)
        bool useTrans = (filename == "OPENBORD.PIK");
        SDL_Texture* texture = SDLUtil::createTextureFromIndexedPixels(
            _renderer, pixels, width, height, *palette, 0, useTrans
        );
        if (!texture) {
            return nullptr;
        }
        
        // Cache it
        auto cached = std::make_shared<CachedTexture>();
        cached->texture = texture;
        cached->width = width;
        cached->height = height;
        auto hd = HdArt::loadPicture(getHdArtPath(), filename);
        if (!hd && (filename == "WOODPANL.PIK" || filename == "WOODPAN2.PIK")) {
            hd = HdArt::loadPicture(getHdArtPath(), kWoodBoard); // plain wood in the original
        }
        if (hd) {
            HdArt::attach(_renderer, texture, *hd);
        } else if (!getHdArtPath().empty()) {
            HdArt::attach(_renderer, texture, HdArt::smoothOriginal(toImage(pixels, width, height, *palette, useTrans, false)));
        }
        
        _pictures[filename] = cached;
        return cached;
        
    } catch (const std::exception& e) {
        std::cerr << "AssetManager: Error loading " << filename << ": " << e.what() << std::endl;
        return nullptr;
    }
}

std::shared_ptr<const CachedTexture> AssetManager::loadHdOverlay(const std::string& name, int width, int height) {
    const auto it = _pictures.find(name);
    if (it != _pictures.end()) {
        return it->second;
    }
    auto& entry = _pictures[name]; // stays empty when there is no file, so the disk is asked only once
    const auto hd = _renderer ? HdArt::loadPicture(getHdArtPath(), name) : std::nullopt;
    if (!hd) {
        return nullptr;
    }
    // Nothing in the original art to fall back on, so the base texture is only a transparent frame.
    const std::vector<uint32_t> clear(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    SDL_Texture* texture = SDL_CreateTexture(_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height);
    if (!texture) {
        return nullptr;
    }
    SDL_UpdateTexture(texture, nullptr, clear.data(), width * 4);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    HdArt::attach(_renderer, texture, *hd);

    auto cached = std::make_shared<CachedTexture>();
    cached->texture = texture;
    cached->width = width;
    cached->height = height;
    entry = cached;
    return cached;
}

SDL_Texture* AssetManager::getTile(const std::string& sheetFile, size_t spriteIndex) {
    if (sheetFile == "WOODTILE.SS") {
        if (const auto board = loadHdOverlay(kWoodBoard, 320, 200)) {
            return board->texture;
        }
    }
    const auto sheet = loadSpriteSheet(sheetFile);
    return sheet && spriteIndex < sheet->getSpriteCount() ? sheet->getSprite(spriteIndex) : nullptr;
}

// Ships float, so they cast no shadow on the ground.
static bool isShipIcon(size_t index) {
    return (index >= 5 && index <= 7) || index == 14 || index == 15 || index == 127;
}

std::shared_ptr<const CachedSpriteSheet> AssetManager::loadSpriteSheet(const std::string& filename) {
    // Check if already loaded
    auto it = _spriteSheets.find(filename);
    if (it != _spriteSheets.end()) {
        return it->second;
    }
    
    if (!_renderer) {
        std::cerr << "AssetManager: Renderer not initialized" << std::endl;
        return nullptr;
    }
    
    std::string fullPath = getFullPath(filename);
    std::ifstream file(fullPath, std::ios::binary);
    if (!file) {
        std::cerr << "AssetManager: Could not open " << fullPath << std::endl;
        return nullptr;
    }
    
    try {
        Colonize::MadsPack pack(file);
        auto spriteSheetData = std::make_shared<Colonize::SpriteSheet>(pack);
        
        // Get palette (prefer embedded, fall back to default)
        const Colonize::Palette* palette = nullptr;
        if (spriteSheetData->hasPalette()) {
            palette = &spriteSheetData->getPalette();
        } else if (_defaultPalette) {
            palette = _defaultPalette.get();
        }
        
        if (!palette) {
            std::cerr << "AssetManager: No palette available for " << filename << std::endl;
            return nullptr;
        }
        
        // Create textures for each sprite
        auto cached = std::make_shared<CachedSpriteSheet>();
        cached->data = spriteSheetData;
        cached->sprites.reserve(spriteSheetData->getSpriteCount());
        const bool transparentGray = (filename != "TERRAIN.SS" && filename != "WOODTILE.SS");
        const bool trackWaterCycle = isWaterCycledSpriteSheet(filename) && _waterColorCycle.hasActiveBands();
        Colonize::Palette effectivePalette = trackWaterCycle ? getEffectiveMapPalette(palette) : *palette;

        // Films have many large frames. Reading some at a time in parallel keeps the wait and the memory small.
        const size_t batch = isFilmSheet(filename) ? std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8) : 1;
        std::vector<std::future<std::optional<SDLUtil::RgbaImage>>> art;

        for (size_t i = 0; i < spriteSheetData->getSpriteCount(); ++i) {
            if (i % batch == 0) {
                art.clear();
                for (size_t k = i; k < std::min(i + batch, spriteSheetData->getSpriteCount()); ++k) {
                    art.push_back(std::async(batch > 1 ? std::launch::async : std::launch::deferred, [this, &filename, k] {
                        return HdArt::loadSprite(getHdArtPath(), filename, k);
                    }));
                }
            }
            const auto& sprite = spriteSheetData->getSprite(i);
            int width = sprite.getWidth();
            int height = sprite.getHeight();
            const auto& pixels = sprite.getPixels();

            if (trackWaterCycle) {
                for (uint8_t px : pixels) {
                    if (_waterColorCycle.isIndexCycled(px)) {
                        cached->cycledSpriteIndices.push_back(i);
                        break;
                    }
                }
            }
            
            // Create RGB texture with transparent gray/255 mask (index 0 is opaque black)
            SDL_Texture* texture = SDLUtil::createTextureFromIndexedPixels(
                _renderer, pixels, width, height, effectivePalette, 0, false, transparentGray
            );
            CachedTexture spriteTexture;
            spriteTexture.texture = texture;
            spriteTexture.width = width;
            spriteTexture.height = height;
            if (texture) {
                if (const auto hd = art[i % batch].get()) {
                    HdArt::attach(_renderer, texture, *hd);
                    if (isFilmSheet(filename)) spriteTexture.artMargin = filmArtMargin(*hd, width, height);
                    if (filename == "ICONS.SS" && !isShipIcon(i)) HdArt::attachShadow(_renderer, texture, *hd);
                } else if (isFilmSheet(filename) && !getHdArtPath().empty()) {
                    auto original = toImage(pixels, width, height, effectivePalette, false, transparentGray);
                    const bool fireworks = filename == "CLOS-FWK.SS";
                    if (fireworks) {
                        // These frames carry scraps of the original night sky, which show on a repainted one.
                        for (size_t p = 0; p + 3 < original.pixels.size(); p += 4) {
                            uint8_t* px = &original.pixels[p];
                            if (std::max(px[0], px[1]) < 96) px[3] = 0;
                        }
                    }
                    const bool ink = filename.starts_with("DEC-");
                    if (ink) {
                        // Pen strokes mixed with scraps of the original paper: the darker, the more ink.
                        for (size_t p = 0; p + 3 < original.pixels.size(); p += 4) {
                            uint8_t* px = &original.pixels[p];
                            const int light = (px[0] + px[1] + px[2]) / 3;
                            px[3] = px[3] == 0 ? 0 : static_cast<uint8_t>(std::clamp((165 - light) * 255 / 75, 0, 255));
                            px[0] = 38, px[1] = 30, px[2] = 22;
                        }
                    }
                    HdArt::attach(_renderer, texture, HdArt::smoothOriginal(original, !fireworks && !ink));
                }
            }
            cached->sprites.push_back(std::move(spriteTexture));

            const auto loadVersion = [&](const char* suffix, std::unordered_map<size_t, CachedTexture>& versions) {
                const auto art = HdArt::loadSprite(getHdArtPath(), filename, i, suffix);
                if (!art) return;
                CachedTexture version;
                version.texture = HdArt::createTexture(_renderer, SDLUtil::resizeImage(*art, width, height));
                version.width = width;
                version.height = height;
                if (version.texture) {
                    HdArt::attach(_renderer, version.texture, *art);
                    versions.emplace(i, std::move(version));
                }
            };
            loadVersion("_sea", cached->seaSprites);
            loadVersion("_tribe", cached->tribeSprites);
        }
        
        _spriteSheets[filename] = cached;
        return cached;
        
    } catch (const std::exception& e) {
        std::cerr << "AssetManager: Error loading " << filename << ": " << e.what() << std::endl;
        return nullptr;
    }
}

std::shared_ptr<const CachedTexture> AssetManager::getPicture(const std::string& filename) const {
    auto it = _pictures.find(filename);
    return it != _pictures.end() ? it->second : nullptr;
}

std::shared_ptr<const CachedSpriteSheet> AssetManager::getSpriteSheet(const std::string& filename) const {
    auto it = _spriteSheets.find(filename);
    return it != _spriteSheets.end() ? it->second : nullptr;
}

void AssetManager::unloadPicture(const std::string& filename) {
    _pictures.erase(filename);
}

void AssetManager::unloadSpriteSheet(const std::string& filename) {
    _spriteSheets.erase(filename);
}

void AssetManager::clearCache() {
    _pictures.clear();
    _spriteSheets.clear();
    if (_layeredMap) {
        _layeredMap->clear();
    }
}

bool AssetManager::isWaterCycledSpriteSheet(const std::string& filename) {
    return filename == "TERRAIN.SS" || filename == "PHYS0.SS";
}

Colonize::Palette AssetManager::getEffectiveMapPalette(const Colonize::Palette* baseSheetPalette) const {
    const Colonize::Palette* base = baseSheetPalette ? baseSheetPalette : _defaultPalette.get();
    if (!base) {
        return Colonize::Palette(std::vector<uint8_t>(768, 0));
    }
    if (!_waterColorCycle.hasActiveBands()) {
        return *base;
    }
    return _waterColorCycle.applyToPalette(*base, _defaultPalette.get());
}

bool AssetManager::updateWaterColorCycle(float deltaTime, bool enabled) {
    _waterColorCycle.setEnabled(enabled);
    _waterColorCycle.update(deltaTime);
    if (_waterColorCycle.getGeneration() != _appliedWaterCycleGeneration) {
        _appliedWaterCycleGeneration = _waterColorCycle.getGeneration();
        refreshCycledMapSprites();
        return true;
    }
    return false;
}

void AssetManager::refreshCycledMapSprites() {
    if (!_renderer || !_waterColorCycle.hasActiveBands()) {
        return;
    }

    for (const char* name : {"TERRAIN.SS", "PHYS0.SS"}) {
        auto it = _spriteSheets.find(name);
        if (it == _spriteSheets.end() || !it->second || !it->second->data) {
            continue;
        }
        auto& sheet = it->second;
        if (sheet->cycledSpriteIndices.empty()) {
            continue;
        }

        const Colonize::Palette* basePal = sheet->data->hasPalette()
            ? &sheet->data->getPalette()
            : _defaultPalette.get();
        if (!basePal) {
            continue;
        }

        const Colonize::Palette effectivePal = getEffectiveMapPalette(basePal);
        const bool transparentGray = (std::string(name) != "TERRAIN.SS" && std::string(name) != "WOODTILE.SS");

        for (size_t i : sheet->cycledSpriteIndices) {
            if (i >= sheet->sprites.size() || i >= sheet->data->getSpriteCount()) {
                continue;
            }
            if (HdArt::isAttached(sheet->sprites[i].texture)) {
                continue; // Replacement art has no palette to cycle
            }
            const auto& sprite = sheet->data->getSprite(i);
            SDL_Texture* tex = SDLUtil::createTextureFromIndexedPixels(
                _renderer, sprite.getPixels(), sprite.getWidth(), sprite.getHeight(),
                effectivePal, 0, false, transparentGray
            );
            if (tex) {
                CachedTexture updated;
                updated.texture = tex;
                updated.width = sprite.getWidth();
                updated.height = sprite.getHeight();
                sheet->sprites[i] = std::move(updated);
            }
        }
    }
}

void AssetManager::setTextureScaleMode(bool linear) {
#if SDL_VERSION_ATLEAST(2, 0, 12)
    const SDL_ScaleMode mode = linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
    for (auto& [_, pic] : _pictures) {
        if (pic && pic->texture) {
            SDL_SetTextureScaleMode(pic->texture, mode);
        }
    }
    for (auto& [_, sheet] : _spriteSheets) {
        if (!sheet) {
            continue;
        }
        for (auto& spr : sheet->sprites) {
            if (spr.texture) {
                SDL_SetTextureScaleMode(spr.texture, mode);
            }
        }
    }
#else
    (void)linear;
#endif
}

} // namespace Viceroy
