#include "screens/EconomicAdviserScreen.h"
#include "managers/AssetManager.h"
#include "models/Colony.h"
#include <algorithm>
#include <cstdio>

namespace Viceroy {

EconomicAdviserScreen::EconomicAdviserScreen(const GameState &gameState,
                                             const Colonize::GameData *gameData)
    : _gameState(gameState), _gameData(gameData) {}

std::string EconomicAdviserScreen::getLabel(size_t index,
                                            const std::string &fallback) const {
  if (getLabelManager()) {
    std::string s = getLabelManager()->getLabel("MISC", index);
    if (!s.empty())
      return s;
  }
  if (_gameData) {
    const auto *entry = _gameData->getLabels().getEntry("MISC");
    if (entry && index < entry->lines.size()) {
      return entry->lines[index].getPlainText();
    }
  }
  return fallback;
}

int EconomicAdviserScreen::calculateTotalBuildingUpkeep() const {
  int totalUpkeep = 0;
  const auto humanNation = _gameState.getHumanNation();
  const uint8_t nationIdx = static_cast<uint8_t>(humanNation);

  for (const auto &col : _gameState.getColonies()) {
    if (col.nation != nationIdx)
      continue;

    // Custom House upkeep = 15
    if (Colony::getBuildingTier(col.buildings.customHouse) > 0)
      totalUpkeep += 15;
    // Fort = 10, Fortress = 15
    const int stockadeTier = Colony::getBuildingTier(col.buildings.stockade);
    if (stockadeTier >= 3)
      totalUpkeep += 15;
    else if (stockadeTier == 2)
      totalUpkeep += 10;
    // Magazine = 10, Arsenal = 15
    const int armoryTier = Colony::getBuildingTier(col.buildings.armory);
    if (armoryTier >= 3)
      totalUpkeep += 15;
    else if (armoryTier == 2)
      totalUpkeep += 10;
    // Drydock = 10, Shipyard = 15
    const int docksTier = Colony::getBuildingTier(col.buildings.docks);
    if (docksTier >= 3)
      totalUpkeep += 15;
    else if (docksTier == 2)
      totalUpkeep += 10;
    // Large Town Hall = 10, Colonial Assembly = 15, Capitol = 20
    const int government = Colony::getGovernmentBuilding(col, _gameState);
    if (government >= 30)
      totalUpkeep += 20;
    else if (government == 11)
      totalUpkeep += 15;
    else if (government == 10)
      totalUpkeep += 10;
    // College = 10, University = 15
    const int schoolTier = Colony::getBuildingTier(col.buildings.schoolhouse);
    if (schoolTier >= 3)
      totalUpkeep += 15;
    else if (schoolTier == 2)
      totalUpkeep += 10;
    // Newspaper = 10
    if (Colony::getBuildingTier(col.buildings.printingPress) >= 2)
      totalUpkeep += 10;
    // Textile Mill = 15
    if (Colony::getBuildingTier(col.buildings.weaversHouse) >= 3)
      totalUpkeep += 15;
    // Cigar Factory = 15
    if (Colony::getBuildingTier(col.buildings.tobacconistsHouse) >= 3)
      totalUpkeep += 15;
    // Rum Factory = 15
    if (Colony::getBuildingTier(col.buildings.rumDistillersHouse) >= 3)
      totalUpkeep += 15;
    // Fur Factory = 15
    if (Colony::getBuildingTier(col.buildings.furTradersHouse) >= 3)
      totalUpkeep += 15;
    // Lumber Mill = 10
    if (Colony::getBuildingTier(col.buildings.carpentersShop) >= 2)
      totalUpkeep += 10;
    // Cathedral = 15
    if (Colony::getBuildingTier(col.buildings.church) >= 2)
      totalUpkeep += 15;
    // Iron Works = 15
    if (Colony::getBuildingTier(col.buildings.blacksmithsHouse) >= 3)
      totalUpkeep += 15;
  }
  return totalUpkeep;
}

void EconomicAdviserScreen::onEnter() {
  Screen::onEnter();
  setBackgroundPicture("REPORT5.PIK");
  if (_assetManager) {
    _assetManager->loadSpriteSheet("ICONS.SS");
  }
}

ScreenResult EconomicAdviserScreen::handleEvent(const SDL_Event &event) {
  if (event.type == SDL_KEYDOWN) {
    SDL_Keycode key = event.key.keysym.sym;
    if (key == SDLK_ESCAPE || key == SDLK_F5) {
      return ScreenResult::PopScreen;
    }
    if (key == SDLK_SPACE || key == SDLK_RETURN || key == SDLK_KP_ENTER) {
      if (_currentPage == 0) {
        _currentPage = 1;
        return ScreenResult::Continue;
      }
      return ScreenResult::PopScreen;
    }
    if (key == SDLK_RIGHT || key == SDLK_PAGEDOWN || key == SDLK_DOWN) {
      _currentPage = 1;
      return ScreenResult::Continue;
    }
    if (key == SDLK_LEFT || key == SDLK_PAGEUP || key == SDLK_UP) {
      _currentPage = 0;
      return ScreenResult::Continue;
    }
  } else if (event.type == SDL_MOUSEBUTTONDOWN &&
             event.button.button == SDL_BUTTON_LEFT) {
    float sx = getScaleX();
    float sy = getScaleY();
    int vx =
        (sx > 0.0f) ? static_cast<int>(event.button.x / sx) : event.button.x;
    int vy =
        (sy > 0.0f) ? static_cast<int>(event.button.y / sy) : event.button.y;
    if (isOnCloseButton(vx, vy)) {
      return ScreenResult::PopScreen;
    }
    if (isOnPageButton(vx, vy)) {
      _currentPage = (_currentPage == 0) ? 1 : 0;
      return ScreenResult::Continue;
    }
  }
  return ScreenResult::Continue;
}

void EconomicAdviserScreen::render(SDL_Renderer *renderer) {
  Screen::render(renderer);

  const SDL_Color brightYellow = getColor(PaletteIndex::BrightYellow);
  const SDL_Color lightBeige = getColor(PaletteIndex::LightBeige);
  const SDL_Color textRed = getColor(PaletteIndex::DeficitRed);
  const SDL_Color darkRed = getColor(PaletteIndex::DarkRed);

  const auto humanNation = _gameState.getHumanNation();

  // Common Title: ECONOMIC ADVISER REPORT (LABELS.TXT 50)
  drawTitleBar(getLabel(50, "ECONOMIC ADVISER REPORT"));

  if (_currentPage == 0) {
    // ====================================================================
    // Page 1: European Trade (matching DOS Screenshot 3)
    // ====================================================================
    drawTextVirtual(getLabel(206, "European Trade"), 160, 13, brightYellow, FontType::Tiny,
                    TextAlign::Center);

    // Dark red grid lines
    SDL_SetRenderDrawColor(renderer, darkRed.r, darkRed.g, darkRed.b, 255);

    // Header & table rows
    int tableTop = 23;
    int rowH = 9;
    int colX[5] = {76, 120, 178, 236, 308};

    // Horizontal grid lines
    drawLineVirtual(12, tableTop, 308, tableTop, darkRed);
    drawLineVirtual(12, tableTop + 10, 308, tableTop + 10, darkRed);
    for (int i = 0; i < 16; ++i) {
      int ly = tableTop + 10 + (i + 1) * rowH;
      drawLineVirtual(12, ly, 308, ly, darkRed);
    }

    // Vertical grid lines
    for (int c = 0; c < 5; ++c) {
      drawLineVirtual(colX[c], tableTop, colX[c], tableTop + 10 + 16 * rowH,
                      darkRed);
    }

    // Column headers
    drawTextVirtual(getLabel(58, "Tons"), 98, tableTop + 2, brightYellow, FontType::Tiny,
                    TextAlign::Center);
    drawTextVirtual(getLabel(59, "Gold"), 149, tableTop + 2, brightYellow, FontType::Tiny,
                    TextAlign::Center);
    drawTextVirtual(getLabel(203, "Bid Price"), 207, tableTop + 2, brightYellow,
                    FontType::Tiny, TextAlign::Center);
    drawTextVirtual(getLabel(204, "Ask Price"), 272, tableTop + 2, brightYellow,
                    FontType::Tiny, TextAlign::Center);

    static const char *kDefaultCargoNames[16] = {
        "Food",  "Sugar",       "Tobacco", "Cotton", "Furs",   "Lumber",
        "Ore",   "Silver",      "Horses",  "Rum",    "Cigars", "Cloth",
        "Coats", "Trade Goods", "Tools",   "Muskets"};

    for (int i = 0; i < 16; ++i) {
      int ry = tableTop + 11 + i * rowH;
      std::string name = kDefaultCargoNames[i];
      if (_gameData) {
        if (const auto *c = _gameData->getCargoByIndex(i))
          name = c->name;
      }
      drawTextVirtual(name, 14, ry + 1, brightYellow, FontType::Tiny,
                      TextAlign::Left);

      auto cargo = static_cast<Colonize::CargoType>(i);
      const bool boycotted = _gameState.isCargoBoycotted(humanNation, cargo);
      const int32_t tradedTons = _gameState.getTradeTons(humanNation, cargo);
      const int bidPrice = _gameState.getEuroPrice(humanNation, cargo);
      const int askPrice = bidPrice + 1;

      // Tons & Gold
      if (boycotted) {
        drawTextVirtual("50", 98, ry + 1, textRed, FontType::Tiny,
                        TextAlign::Center);
        drawTextVirtual("1000", 149, ry + 1, textRed, FontType::Tiny,
                        TextAlign::Center);
      } else if (tradedTons != 0) {
        const SDL_Color tradeCol = (tradedTons > 0) ? lightBeige : textRed;
        drawTextVirtual(std::to_string(tradedTons), 98, ry + 1, tradeCol,
                        FontType::Tiny, TextAlign::Center);
        drawTextVirtual(std::to_string(tradedTons * bidPrice) + "g", 149,
                        ry + 1, tradeCol, FontType::Tiny, TextAlign::Center);
      } else {
        drawTextVirtual("0", 98, ry + 1, lightBeige, FontType::Tiny,
                        TextAlign::Center);
        drawTextVirtual("0g", 149, ry + 1, lightBeige, FontType::Tiny,
                        TextAlign::Center);
      }

      // Bid & Ask Prices
      drawTextVirtual(std::to_string(std::max(1, bidPrice)) + "g", 207, ry + 1,
                      lightBeige, FontType::Tiny, TextAlign::Center);
      drawTextVirtual(std::to_string(std::max(2, askPrice)) + "g", 272, ry + 1,
                      lightBeige, FontType::Tiny, TextAlign::Center);
    }
  } else {
    // ====================================================================
    // Page 2: Cargo in Port (matching DOS Screenshot 4)
    // ====================================================================
    drawTextVirtual(getLabel(207, "Cargo in Port"), 160, 13, brightYellow, FontType::Tiny,
                    TextAlign::Center);

    int tableTop = 23;
    int headerH = 14;
    int rowH = 10;
    int colX0 = 76;
    float colW = 14.5f;

    // Draw horizontal grid lines
    drawLineVirtual(12, tableTop, 308, tableTop, darkRed);
    drawLineVirtual(12, tableTop + headerH, 308, tableTop + headerH, darkRed);

    // Header commodity icons (ICONS.SS sprites 22..37)
    for (int c = 0; c < 16; ++c) {
      int cx = static_cast<int>(colX0 + c * colW);
      drawIconCentered(static_cast<size_t>(22 + c), colX0 + (c + 0.5f) * colW,
                       tableTop + headerH * 0.5f, 12.0f);
      drawLineVirtual(cx, tableTop, cx, tableTop + headerH + 10 * rowH,
                      darkRed);
    }
    drawLineVirtual(static_cast<int>(colX0 + 16 * colW), tableTop,
                    static_cast<int>(colX0 + 16 * colW),
                    tableTop + headerH + 10 * rowH, darkRed);

    // Colony rows
    uint8_t natIdx = static_cast<uint8_t>(humanNation);
    int r = 0;
    for (const auto &col : _gameState.getColonies()) {
      if (col.nation != natIdx || r >= 10)
        continue;

      int ry = tableTop + headerH + r * rowH;
      drawLineVirtual(12, ry + rowH, 308, ry + rowH, darkRed);

      // Colony name
      drawTextVirtual(col.name, 14, ry + 1, brightYellow, FontType::Tiny,
                      TextAlign::Left);

      // Cargo quantities
      for (int c = 0; c < 16; ++c) {
        int cx = static_cast<int>(colX0 + c * colW + colW / 2);
        uint16_t qty = col.stock[c];
        SDL_Color qtyCol =
            (qty >= 100) ? getColor(PaletteIndex::StockYellow) : lightBeige;
        drawTextVirtual(std::to_string(qty), cx, ry + 1, qtyCol, FontType::Tiny,
                        TextAlign::Center);
      }
      r++;
    }

    // Draw remaining empty grid rows if few colonies
    for (; r < 10; ++r) {
      int ry = tableTop + headerH + r * rowH;
      drawLineVirtual(12, ry + rowH, 308, ry + rowH, darkRed);
    }
  }

  drawPageButton(_currentPage == 0 ? getLabel(109, "More") : "Back");
}

} // namespace Viceroy
