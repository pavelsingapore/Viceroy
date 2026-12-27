#include "screens/TurnReportScreen.h"

#include "PaletteConstants.h"
#include "managers/AssetManager.h"
#include "rendering/LabelManager.h"

#include <algorithm>
#include <sstream>

namespace Viceroy {

namespace {

constexpr int kListTop = 28;
constexpr int kRowHeight = 13;
constexpr int kRowsPerPage = 11;
constexpr int kPlaceX = 9;
constexpr int kIconCenterX = 98;
constexpr int kTextX = 108;
constexpr int kTextWidth = 202;
constexpr SDL_Rect kContinueButton{137, 182, 46, 13};
constexpr Uint32 kIgnoreKeysMs = 300; // Space also skips the moves of the other nations

// @VICEROY_TURNREPORT in LABELS.TXT.EXT
constexpr const char* kSection = "VICEROY_TURNREPORT";
constexpr size_t kLabelTitle = 0;
constexpr size_t kLabelNoNews = 1;
constexpr size_t kLabelElsewhere = 2;
constexpr size_t kLabelContinue = 3;

bool pointInRect(int x, int y, const SDL_Rect& rect) {
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

} // namespace

TurnReportScreen::TurnReportScreen(const GameState& gameState, const Colonize::GameData* gameData,
                                   TurnReport report, Callbacks callbacks)
    : _gameState(gameState)
    , _gameData(gameData)
    , _report(std::move(report))
    , _callbacks(std::move(callbacks)) {
}

std::string TurnReportScreen::getLabel(const std::string& section, size_t index, const std::string& fallback) const {
    if (getLabelManager()) {
        const std::string label = getLabelManager()->getLabel(section, index);
        if (!label.empty()) {
            return label;
        }
    }
    return fallback;
}

void TurnReportScreen::onEnter() {
    Screen::onEnter();
    if (_assetManager) {
        _assetManager->loadSpriteSheet("ICONS.SS");
    }
    _openedAt = SDL_GetTicks();
    layOutRows();
}

void TurnReportScreen::onPopped() {
    if (_callbacks.onClosed) {
        _callbacks.onClosed();
    }
}

void TurnReportScreen::layOutRows() {
    _rows.clear();
    for (size_t i = 0; i < _report.entries.size(); ++i) {
        Row row;
        row.entry = i;
        row.startsEntry = true;
        row.startsPlace = i == 0 || _report.entries[i].place != _report.entries[i - 1].place;

        std::istringstream words(_report.entries[i].text);
        std::string word;
        while (words >> word) {
            const std::string longer = row.text.empty() ? word : row.text + " " + word;
            if (!row.text.empty() && measureText(longer, FontType::Tiny) > kTextWidth) {
                _rows.push_back(row);
                row.startsEntry = false;
                row.startsPlace = false;
                row.text = word;
            } else {
                row.text = longer;
            }
        }
        _rows.push_back(std::move(row));
    }
}

int TurnReportScreen::getPageCount() const {
    return std::max(1, (static_cast<int>(_rows.size()) + kRowsPerPage - 1) / kRowsPerPage);
}

int TurnReportScreen::rowAt(int virtualX, int virtualY) const {
    if (virtualX < 4 || virtualX >= 316 || virtualY < kListTop || virtualY >= kListTop + kRowsPerPage * kRowHeight) {
        return -1;
    }
    const int row = _currentPage * kRowsPerPage + (virtualY - kListTop) / kRowHeight;
    return row < static_cast<int>(_rows.size()) ? row : -1;
}

void TurnReportScreen::turnPage(int delta) {
    _currentPage = std::clamp(_currentPage + delta, 0, getPageCount() - 1);
    _hoveredRow = -1;
}

ScreenResult TurnReportScreen::openRow(const Row& row) {
    const auto& entry = _report.entries[row.entry];
    switch (entry.target) {
        case TurnReportEntry::Target::Colony:
        case TurnReportEntry::Target::Europe:
            if (_callbacks.onOpenPlace) {
                _callbacks.onOpenPlace(entry);
            }
            return ScreenResult::Continue;
        case TurnReportEntry::Target::Map:
            if (_callbacks.onShowOnMap) {
                _callbacks.onShowOnMap(entry.tileX, entry.tileY);
            }
            return ScreenResult::PopScreen;
        case TurnReportEntry::Target::None:
            break;
    }
    return ScreenResult::Continue;
}

ScreenResult TurnReportScreen::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_KEYDOWN) {
        switch (event.key.keysym.sym) {
            case SDLK_SPACE:
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                if (event.key.repeat || SDL_GetTicks() - _openedAt < kIgnoreKeysMs) {
                    return ScreenResult::Continue;
                }
                if (_currentPage + 1 < getPageCount()) {
                    turnPage(1);
                    return ScreenResult::Continue;
                }
                return ScreenResult::PopScreen;
            case SDLK_ESCAPE:
                return ScreenResult::PopScreen;
            case SDLK_RIGHT:
            case SDLK_DOWN:
            case SDLK_PAGEDOWN:
                turnPage(1);
                return ScreenResult::Continue;
            case SDLK_LEFT:
            case SDLK_UP:
            case SDLK_PAGEUP:
                turnPage(-1);
                return ScreenResult::Continue;
            default:
                return ScreenResult::Continue;
        }
    }
    if (event.type == SDL_MOUSEWHEEL && event.wheel.y != 0) {
        turnPage(event.wheel.y > 0 ? -1 : 1);
        return ScreenResult::Continue;
    }

    const auto toVirtual = [](int pixel, float scale) {
        return (scale > 0.0f) ? static_cast<int>(static_cast<float>(pixel) / scale) : pixel;
    };
    if (event.type == SDL_MOUSEMOTION) {
        _hoveredRow = rowAt(toVirtual(event.motion.x, getScaleX()), toVirtual(event.motion.y, getScaleY()));
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        const int x = toVirtual(event.button.x, getScaleX());
        const int y = toVirtual(event.button.y, getScaleY());
        if (isOnCloseButton(x, y) || pointInRect(x, y, kContinueButton)) {
            return ScreenResult::PopScreen;
        }
        if (getPageCount() > 1 && isOnPageButton(x, y)) {
            _currentPage = (_currentPage + 1) % getPageCount();
            _hoveredRow = -1;
            return ScreenResult::Continue;
        }
        const int row = rowAt(x, y);
        if (row >= 0) {
            return openRow(_rows[static_cast<size_t>(row)]);
        }
    }
    return ScreenResult::Continue;
}

void TurnReportScreen::render(SDL_Renderer* renderer) {
    Screen::render(renderer);

    const SDL_Color white = getColor(PaletteIndex::White);
    const SDL_Color yellow = getColor(PaletteIndex::BrightYellow);
    const SDL_Color warning = getColor(PaletteIndex::NationNetherlands);
    const SDL_Color gold = getColor(PaletteIndex::GoldEmphasis);
    const SDL_Color line = getColor(PaletteIndex::BrownHighlight);

    fillTiledRect(SDL_Rect{0, 0, 320, 200}, "WOODTILE.SS", 0);
    drawTitleBar(getLabel(kSection, kLabelTitle));
    drawContentFrame();

    const std::string season = _gameData ? _gameData->getSeasonName(_report.isAutumn ? 1 : 0) : "";
    drawTextVirtual(season + " " + std::to_string(_report.year), kPlaceX, 13, yellow, FontType::Tiny, TextAlign::Left);
    drawTextVirtual(getLabel("CTITLE", 1) + " " + std::to_string(_report.gold) + "   " + getLabel("CTITLE", 9) + " " +
                        std::to_string(_report.taxPercent) + "%",
                    311, 13, yellow, FontType::Tiny, TextAlign::Right);
    drawLineVirtual(6, kListTop - 4, 314, kListTop - 4, line);

    if (_rows.empty()) {
        drawTextVirtual(getLabel(kSection, kLabelNoNews), 160, 90, white, FontType::Tiny, TextAlign::Center);
    }

    const int first = _currentPage * kRowsPerPage;
    const int last = std::min(first + kRowsPerPage, static_cast<int>(_rows.size()));
    for (int i = first; i < last; ++i) {
        const Row& row = _rows[static_cast<size_t>(i)];
        const auto& entry = _report.entries[row.entry];
        const int y = kListTop + (i - first) * kRowHeight;

        const bool isHovered = _hoveredRow >= 0 && _rows[static_cast<size_t>(_hoveredRow)].entry == row.entry &&
                               entry.target != TurnReportEntry::Target::None;
        if (isHovered) {
            drawFilledRect(SDL_Rect{5, y, 310, kRowHeight}, getColor(PaletteIndex::BrownSelection), true);
        }
        if (row.startsPlace && i > first) {
            drawLineVirtual(6, y, 314, y, line);
        }
        if (row.startsPlace || i == first) { // The name again at the top of a page
            drawTextVirtual(entry.place.empty() ? getLabel(kSection, kLabelElsewhere) : entry.place, kPlaceX, y + 4,
                            gold, FontType::Tiny, TextAlign::Left);
        }
        if (row.startsEntry) {
            drawIconCentered(entry.iconSprite, static_cast<float>(kIconCenterX),
                             static_cast<float>(y) + kRowHeight * 0.5f + 0.5f, 12.0f);
        }
        drawTextVirtual(row.text, kTextX, y + 4, entry.isWarning ? warning : white, FontType::Tiny, TextAlign::Left);
    }

    drawPageButton(getLabel(kSection, kLabelContinue), kContinueButton);
    if (getPageCount() > 1) {
        drawTextVirtual(std::to_string(_currentPage + 1) + " / " + std::to_string(getPageCount()), 268, 188, white,
                        FontType::Tiny, TextAlign::Center);
        drawPageButton(getLabel("MISC", 109));
    }
}

} // namespace Viceroy
