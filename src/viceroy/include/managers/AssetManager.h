#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <SDL2/SDL.h>
#include "colonize/ColorCycle.h"
#include "colonize/Picture.h"
#include "colonize/SpriteSheet.h"
#include "colonize/Palette.h"
#include "colonize/MadsPack.h"
#include "rendering/HdArt.h"

namespace Viceroy {

/**
 * Cached texture with metadata.
 */
struct CachedTexture {
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
    int artMargin = 0; // original pixels by which the replacement art is larger on every side
    
    ~CachedTexture() {
        reset();
    }

    void reset() {
        if (texture) {
            HdArt::detach(texture);
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
    }
    
    // Non-copyable, movable
    CachedTexture() = default;
    CachedTexture(const CachedTexture&) = delete;
    CachedTexture& operator=(const CachedTexture&) = delete;
    CachedTexture(CachedTexture&& other) noexcept 
        : texture(other.texture), width(other.width), height(other.height), artMargin(other.artMargin) {
        other.texture = nullptr;
    }
    CachedTexture& operator=(CachedTexture&& other) noexcept {
        if (this != &other) {
            reset();
            texture = other.texture;
            width = other.width;
            height = other.height;
            artMargin = other.artMargin;
            other.texture = nullptr;
        }
        return *this;
    }
};

/**
 * Cached sprite sheet with individual sprite textures.
 */
struct CachedSpriteSheet {
    std::vector<CachedTexture> sprites;
    std::shared_ptr<Colonize::SpriteSheet> data;
    std::vector<size_t> cycledSpriteIndices;
    // Replacement art for ships on open water, with foam and wake (NNN_sea.png)
    std::unordered_map<size_t, CachedTexture> seaSprites;
    // Grey pennants of a village, drawn over it in the color of the tribe (NNN_tribe.png)
    std::unordered_map<size_t, CachedTexture> tribeSprites;
    
    SDL_Texture* getSprite(size_t index) const {
        return index < sprites.size() ? sprites[index].texture : nullptr;
    }

    /** The at-sea version of a sprite, or nullptr when there is none. */
    SDL_Texture* getSeaSprite(size_t index) const {
        const auto it = seaSprites.find(index);
        return it != seaSprites.end() ? it->second.texture : nullptr;
    }

    /** The pennants of a village sprite, or nullptr when there are none. */
    SDL_Texture* getTribeSprite(size_t index) const {
        const auto it = tribeSprites.find(index);
        return it != tribeSprites.end() ? it->second.texture : nullptr;
    }

    bool hasCycledSprite(size_t index) const {
        return std::binary_search(cycledSpriteIndices.begin(), cycledSpriteIndices.end(), index);
    }
    
    size_t getSpriteCount() const { return sprites.size(); }
    const Colonize::SpriteSheet* getSpriteData() const { return data.get(); }
    int getOverlapY() const { return data ? data->getOverlapY() : 0; }
    int getAlignment() const { return data ? data->getAlignment() : 1; }
    int getOverlapX() const { return data ? data->getOverlapX() : 0; }
};

class LayeredMap;

/**
 * Manages loading and caching of game assets.
 * Provides centralized access to textures, sprites, and other resources.
 */
class AssetManager {
public:
    AssetManager();
    ~AssetManager();
    
    // Non-copyable
    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;
    
    /**
     * Initialize the asset manager.
     * @param renderer The SDL renderer for creating textures.
     * @param assetsPath Path to the assets folder.
     */
    void initialize(SDL_Renderer* renderer, const std::string& assetsPath);
    
    /**
     * Folder with high-resolution replacement art (see docs/hd-art.md). Empty = original art only.
     */
    void setHdArtPath(const std::string& path);
    std::string getHdArtPath() const { return _hdArtEnabled ? _hdArtPath : std::string(); }

    /**
     * Switch between the high-resolution art with the layered map and the original look.
     * Screens that are already open keep the sprites they hold until they are opened again.
     */
    void setHdArtEnabled(bool enabled);

    /** The layered map renderer, or nullptr when the original tile map should be drawn. */
    LayeredMap* getLayeredMap();

    /**
     * Set the default palette for assets without embedded palettes.
     * Assets are converted to true RGB textures at load time using either
     * their embedded palette or this fallback palette.
     * @param palette The palette to use as fallback.
     */
    void setDefaultPalette(std::shared_ptr<Colonize::Palette> palette);
    
    /**
     * Get the default palette.
     */
    std::shared_ptr<Colonize::Palette> getDefaultPalette() const { return _defaultPalette; }
    
    /**
     * Load a picture file (.PIK) as a texture.
     * @param filename The picture filename (e.g., "OPENMENU.PIK").
     * @return Shared pointer to the cached texture, or nullptr if loading failed.
     */
    std::shared_ptr<const CachedTexture> loadPicture(const std::string& filename);

    /**
     * Load a picture that exists only as replacement art (hd/pictures/NAME.png), such as the
     * separate title of the main menu. Width and height give its frame in original pixels.
     * @return nullptr when the file is missing or replacement art is off.
     */
    std::shared_ptr<const CachedTexture> loadHdOverlay(const std::string& name, int width, int height);

    /**
     * The texture to repeat over an area for a sprite: the large board of the replacement art
     * (hd/pictures/WOOD.png) for WOODTILE.SS, otherwise the sprite itself.
     * @return nullptr when there is no such sprite.
     */
    SDL_Texture* getTile(const std::string& sheetFile, size_t spriteIndex);
    
    /**
     * Load a sprite sheet file (.SS).
     * @param filename The sprite sheet filename (e.g., "CURSOR.SS").
     * @return Shared pointer to the cached sprite sheet, or nullptr if loading failed.
     */
    std::shared_ptr<const CachedSpriteSheet> loadSpriteSheet(const std::string& filename);
    
    /**
     * Get a previously loaded picture texture.
     * @param filename The picture filename.
     * @return Shared pointer to the cached texture, or nullptr if not loaded.
     */
    std::shared_ptr<const CachedTexture> getPicture(const std::string& filename) const;
    
    /**
     * Get a previously loaded sprite sheet.
     * @param filename The sprite sheet filename.
     * @return Shared pointer to the cached sprite sheet, or nullptr if not loaded.
     */
    std::shared_ptr<const CachedSpriteSheet> getSpriteSheet(const std::string& filename) const;
    
    /**
     * Unload a specific picture from cache.
     */
    void unloadPicture(const std::string& filename);
    
    /**
     * Unload a specific sprite sheet from cache.
     */
    void unloadSpriteSheet(const std::string& filename);
    
    /**
     * Clear all cached assets.
     */
    void clearCache();

    /**
     * Apply nearest or linear scaling filter across cached asset textures.
     */
    void setTextureScaleMode(bool linear);
    
    /**
     * Get the full path for an asset filename.
     */
    std::string getFullPath(const std::string& filename) const;

    /**
     * MS-DOS Colonization map water color cycling (CYCLE.DAT / indices 120..127).
     */
    const Colonize::ColorCycle& getWaterColorCycle() const { return _waterColorCycle; }
    uint64_t getWaterColorCycleGeneration() const { return _waterColorCycle.getGeneration(); }
    bool isWaterCycleIndex(uint8_t paletteIndex) const { return _waterColorCycle.isIndexCycled(paletteIndex); }
    Colonize::Palette getEffectiveMapPalette(const Colonize::Palette* baseSheetPalette = nullptr) const;
    bool updateWaterColorCycle(float deltaTime, bool enabled);

private:
    static bool isWaterCycledSpriteSheet(const std::string& filename);
    void refreshCycledMapSprites();

    SDL_Renderer* _renderer = nullptr;
    std::string _assetsPath;
    std::string _hdArtPath;
    bool _hdArtEnabled = false;
    std::unique_ptr<LayeredMap> _layeredMap;
    std::shared_ptr<Colonize::Palette> _defaultPalette;
    Colonize::ColorCycle _waterColorCycle;
    uint64_t _appliedWaterCycleGeneration = 0;
    
    // Cached assets
    std::unordered_map<std::string, std::shared_ptr<CachedTexture>> _pictures;
    std::unordered_map<std::string, std::shared_ptr<CachedSpriteSheet>> _spriteSheets;
};

} // namespace Viceroy
