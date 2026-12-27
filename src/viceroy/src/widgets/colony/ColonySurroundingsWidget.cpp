#include "widgets/colony/ColonySurroundingsWidget.h"
#include "AssetManager.h"
#include "PaletteConstants.h"
#include "colonize/GameData.h"
#include "colonize/SpriteIndex.h"
#include "models/Colony.h"
#include "game/NativeSystem.h"
#include "rendering/EntityRenderer.h"
#include "rendering/LayeredMap.h"
#include "rendering/RenderUtils.h"
#include "rendering/SettlementRenderer.h"
#include "rendering/TileRenderer.h"
#include "screens/ColonyScreen.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Viceroy {

namespace {

// Top left corner of a square; the wood panel has room for 5x5 of them, as in VICEROY.EXE (0x264a8)
int cellX(int dx) { return 248 + dx * 24; }
int cellY(int dy) { return 56 + dy * 24; }

} // namespace

ColonySurroundingsWidget::ColonySurroundingsWidget(ColonyScreen &screen)
    : _screen(screen) {}

void ColonySurroundingsWidget::render(SDL_Renderer *renderer,
                                      const Colonize::ColonyData &colony,
                                      const Colony &colonyModel, float scaleX,
                                      float scaleY) {
  // 1. WOODTILE.SS tiled background (199..319, 7..127)
  _screen.fillTiledRect(SDL_Rect{199, 7, 121, 121}, "WOODTILE.SS", 0);

  // 2. Centered 72x72 mini-map box (224..295, 32..103) with 1px black outline
  // (223, 31, 74, 74)
  const SDL_Color blackCol = _screen.getColor(PaletteIndex::Black);
  const SDL_Color greenBorder = _screen.getColor(PaletteIndex::SelectionGreen);

  // The colony and its eight neighbors, then the outer squares of a large town hall
  std::vector<SDL_Point> cells;
  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      cells.push_back(SDL_Point{dx, dy});
    }
  }
  for (int t = Colonize::ColonyData::kInnerWorkTiles; t < Colony::getWorkTileCount(colony); ++t) {
    SDL_Point cell{0, 0};
    Colony::getOffsetFromTileIndex(t, cell.x, cell.y);
    cells.push_back(cell);
    drawStrokedRect(renderer, blackCol, 1, cellX(cell.x) - 1, cellY(cell.y) - 1, 26, 26, scaleX, scaleY);
  }
  drawStrokedRect(renderer, blackCol, 1, 223, 31, 74, 74, scaleX, scaleY);

  LayeredMap *layeredMap = (_screen._gameState && _screen._assetManager)
                               ? _screen._assetManager->getLayeredMap()
                               : nullptr;
  // The 3x3 squares in the middle in one piece, every outer square on its own
  for (size_t i = 0; layeredMap && i < cells.size(); i = (i == 0) ? 9 : i + 1) {
    const int size = (i == 0) ? 72 : 24;
    const int left = static_cast<int>(std::lround(cellX(cells[i].x) * scaleX));
    const int top = static_cast<int>(std::lround(cellY(cells[i].y) * scaleY));
    LayeredMap::View view;
    view.area = SDL_Rect{left, top,
                         static_cast<int>(std::lround((cellX(cells[i].x) + size) * scaleX)) - left,
                         static_cast<int>(std::lround((cellY(cells[i].y) + size) * scaleY)) - top};
    view.scrollX = static_cast<float>(colony.x + cells[i].x);
    view.scrollY = static_cast<float>(colony.y + cells[i].y);
    view.tileWidth = 24.0f * scaleX;
    view.tileHeight = 24.0f * scaleY;
    view.resources = false; // drawn smaller below, as on the original screen
    view.animateWater = _screen._gameState->isWaterColorCyclingEnabled();
    layeredMap->invalidate();
    if (!layeredMap->render(renderer, *_screen._assetManager,
                            *_screen._gameState, view)) {
      layeredMap = nullptr;
    }
  }

  // Pass 1: Render all map tiles (terrain, blending, shorelines, features,
  // improvements, Indian totems)
  for (const auto &[dx, dy] : cells) {
    const int tx = colony.x + dx;
    const int ty = colony.y + dy;
    const int px = cellX(dx);
    const int py = cellY(dy);

    SDL_Rect tileDst{static_cast<int>(std::lround(px * scaleX)),
                     static_cast<int>(std::lround(py * scaleY)),
                     static_cast<int>(std::lround(24.0f * scaleX)),
                     static_cast<int>(std::lround(24.0f * scaleY))};

    // Render map tile with full authentic rendering pipeline (base, blending,
    // shorelines, features, improvements, prime resources, roads)
    if (_screen._gameState && _screen._assetManager && tx >= 0 &&
        tx < _screen._gameState->getMapWidth() && ty >= 0 &&
        ty < _screen._gameState->getMapHeight()) {
      if (!layeredMap) {
        TileRenderer::renderTile(renderer, *_screen._assetManager,
                                 *_screen._gameState, _screen._terrainBlender,
                                 tx, ty, tileDst, true, true, true, 24);
      } else if (const int resource = TileRenderer::getResourceSpriteIndex(
                     *_screen._gameState, tx, ty);
                 resource >= 0) {
        const SDL_Rect dst = TileRenderer::computeResourceDestRect(tileDst, 24);
        if (auto phys = _screen._assetManager->loadSpriteSheet("PHYS0.SS")) {
          if (SDL_Texture *tex = phys->getSprite(static_cast<size_t>(resource))) {
            HdArt::renderCopy(renderer, tex, nullptr, &dst);
          }
        }
      }
    }

    // Indian land: Native Totem Pole icon on unworked Indian-claimed tiles
    // using exact MS-DOS VICEROY.EXE rules (0x26479..0x264af, 0x0a846..0x0a97b).
    if (_screen._gameState && (dx != 0 || dy != 0)) {
      int offsetIdx = Colony::getTileIndexFromOffset(dx, dy);
      if (!colonyModel.isTileWorked(offsetIdx) &&
          !NativeSystem::isTileBlockedForColonyTotem(*_screen._gameState,
                                                     colony, tx, ty) &&
          NativeSystem::getIndianLandClaimTribe(*_screen._gameState, colony,
                                                tx, ty) >= 0) {
        _screen.drawSprite(renderer, "ICONS.SS", 108, px + 8, py + 4, scaleX,
                           scaleY);
      }
    }
  }

  // Pass 2: Center Tile (Colony settlement & center yields)
  {
    const int px = 224 + 1 * 24;
    const int py = 32 + 1 * 24;

    // 1. Render authentic colony settlement building / stockade sprite
    // (ICONS.SS) scaled to 24x24 tile (1.5x)
    int stockadeLevel = colony.buildings.stockade;
    auto iconsSS =
        _screen._iconsSheet
            ? _screen._iconsSheet
            : (_screen._assetManager
                   ? _screen._assetManager->loadSpriteSheet("ICONS.SS")
                   : nullptr);
    if (iconsSS) {
      ColonyRenderOptions opts;
      opts.zoomFactor = 1.5f;
      opts.scaleX = scaleX;
      opts.scaleY = scaleY;
      opts.centerOverCell = true;
      opts.cellW = 24;
      opts.cellH = 24;
      SettlementRenderer::renderColony(renderer, *iconsSS,
                                       static_cast<uint8_t>(stockadeLevel),
                                       colony.nation, px, py, opts);
    }

    // 2. Render center tile production yields using exact MS-DOS layout (0x2652e..0x2657a)
    const bool showLabelsOrNumbers =
        _screen.isAlwaysShowingNumbers() ||
        (_screen._gameState && _screen._gameState->isColonyLabelsOnCargoAndTerrainEnabled());
    auto centerYields = colonyModel.calculateCenterTileYield();
    for (size_t i = 0; i < centerYields.size(); ++i) {
      int yieldCount = centerYields[i].count;
      size_t yieldSprite = centerYields[i].spriteIndex;
      if (yieldCount > 0) {
        const int drawY = (i == 0) ? py : (py + 13);
        _screen.drawDosResourceIcons(renderer, "ICONS.SS", yieldSprite,
                                     yieldCount, px, drawY, 24, 16,
                                     showLabelsOrNumbers, scaleX,
                                     scaleY);
      }
    }
  }

  // Pass 3: Surrounding worked tiles (workers, and resource icons/numbers drawn
  // AFTER the colony is drawn)
  const bool showSurroundingNumbers =
      _screen.isAlwaysShowingNumbers() ||
      (_screen._gameState && _screen._gameState->isColonyLabelsOnCargoAndTerrainEnabled());
  for (const auto &[dx, dy] : cells) {
    if (dx == 0 && dy == 0)
      continue;

    const int px = cellX(dx);
    const int py = cellY(dy);

    int offsetIdx = Colony::getTileIndexFromOffset(dx, dy);
    if (colonyModel.isTileWorked(offsetIdx)) {
      auto tileYield = colonyModel.calculateWorkedTileYield(offsetIdx);
      int yieldCount = tileYield.count;
      size_t yieldSprite = tileYield.spriteIndex;

      // 1. Resource icons and numbers drawn AFTER the center colony
      // settlement using exact MS-DOS layout (0x265cd..0x265f0)
      if (yieldCount > 0) {
        const int centerWidth = (yieldCount <= 2) ? 24 : 16;
        _screen.drawDosResourceIcons(renderer, "ICONS.SS", yieldSprite,
                                     yieldCount, px, py, 24, centerWidth,
                                     showSurroundingNumbers, scaleX,
                                     scaleY);
      }

      // 2. Colonist worker sprite drawn ABOVE the resource icons, with feet
      // inside tile (py + 6 grounding feet at py + 21), with 2px drop shadow
      int citizenIdx = colonyModel.getWorkerCitizenIndex(offsetIdx);
      int workerSprite = 100;
      if (citizenIdx >= 0 && citizenIdx < 32) {
        workerSprite =
            _screen.getCitizenSpriteIndex(colony.profession[citizenIdx]);
      }
      int workerX = (dy == -1) ? (px + 13) : (px + 14);
      int workerY = py + 6;
      _screen.drawSpriteShadow(renderer, "ICONS.SS", workerSprite, workerX,
                               workerY, 2, scaleX, scaleY);

      // 3. Bright green border around worked tile ONLY if the corresponding
      // colonist is active and selected
      if (_screen._focusTarget != ColonyScreen::FocusTarget::None &&
          _screen._activeUnitType == ColonyScreen::ActiveUnitType::Citizen &&
          citizenIdx >= 0 && citizenIdx == _screen._selectedCitizenIndex) {
        SDL_Color rectColor =
            (_screen._focusTarget == ColonyScreen::FocusTarget::MiniMapTile)
                ? _screen.getFlashColor()
                : greenBorder;
        _screen.drawStrokedRect(SDL_Rect{px, py, 24, 24}, rectColor, 1, true);
      }
    }
  }
}

} // namespace Viceroy
