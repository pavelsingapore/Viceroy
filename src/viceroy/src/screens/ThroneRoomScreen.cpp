#include "screens/ThroneRoomScreen.h"
#include "AssetManager.h"
#include "colonize/GameData.h"
#include "colonize/TextParser.h"
#include "rendering/HdArt.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <sstream>
#include <utility>

namespace Viceroy {

namespace {
constexpr float kFadeSeconds = 0.6f;
constexpr float kSkipGraceSeconds = 0.5f; // the click that led here must not close the scene

/** Place of the words on the scroll: @x, @y and @width of the text entries, a little further from the left edge. */
SDL_Rect getScrollArea(ThroneRoomScene scene) {
    switch (scene) {
        case ThroneRoomScene::Commission: return SDL_Rect{233, 21, 76, 0};
        case ThroneRoomScene::KingLoses: return SDL_Rect{235, 31, 68, 0};
        case ThroneRoomScene::KingWins: return SDL_Rect{202, 125, 90, 0};
    }
    return SDL_Rect{};
}

bool isModifierKey(SDL_Keycode key) {
    switch (key) {
        case SDLK_LSHIFT: case SDLK_RSHIFT: case SDLK_LCTRL: case SDLK_RCTRL:
        case SDLK_LALT: case SDLK_RALT: case SDLK_LGUI: case SDLK_RGUI:
            return true;
        default:
            return false;
    }
}

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (size_t pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
        text.replace(pos, from.size(), to);
    }
}
} // namespace

ThroneRoomScreen::ThroneRoomScreen(ThroneRoomScene scene, Colonize::Nation nation,
                                   std::unique_ptr<Screen> nextScreen, std::function<void()> onFinished)
    : _scene(scene),
      _nation(nation),
      _nextScreen(std::move(nextScreen)),
      _onFinished(std::move(onFinished)) {
}

ThroneRoomScreen::~ThroneRoomScreen() = default;

std::string ThroneRoomScreen::getBackgroundFilename(ThroneRoomScene scene) {
    return scene == ThroneRoomScene::KingWins ? "KINGLSS2.PIK" : "KINGLSS1.PIK";
}

std::string ThroneRoomScreen::getKingFilename(ThroneRoomScene scene) {
    switch (scene) {
        case ThroneRoomScene::Commission: return "KING1.SS";
        case ThroneRoomScene::KingLoses: return "KINGLOSE.SS";
        case ThroneRoomScene::KingWins: return "KINGWIN.SS";
    }
    return "";
}

std::string ThroneRoomScreen::getBannerFilename(ThroneRoomScene scene, Colonize::Nation nation) {
    std::string name;
    switch (nation) {
        case Colonize::Nation::English: name = "ENGLND"; break;
        case Colonize::Nation::French: name = "FRANCE"; break;
        case Colonize::Nation::Spanish: name = "SPAIN"; break;
        case Colonize::Nation::Dutch: name = "DUTCH"; break;
        default: return "";
    }
    return name + (scene == ThroneRoomScene::KingWins ? "2.SS" : "1.SS");
}

std::string ThroneRoomScreen::getTextName(ThroneRoomScene scene, Colonize::Nation nation) {
    switch (scene) {
        case ThroneRoomScene::Commission: return nation == Colonize::Nation::Dutch ? "VICEROY2" : "VICEROY";
        case ThroneRoomScene::KingLoses: return "KINGLOSE";
        case ThroneRoomScene::KingWins: return "KINGWIN";
    }
    return "";
}

std::vector<ThroneRoomScreen::Paragraph> ThroneRoomScreen::buildParagraphs(
    const Colonize::GameData& gameData, ThroneRoomScene scene, Colonize::Nation nation) {
    std::vector<Paragraph> paragraphs;
    const auto* entry = gameData.getGameText().getEntry(getTextName(scene, nation));
    if (!entry) {
        return paragraphs;
    }
    const auto* country = gameData.getCountryByIndex(static_cast<int>(nation));
    const std::string countryName = country ? country->name : "";
    bool continues = false; // lines without a ^ belong to the paragraph above
    for (const auto& line : entry->lines) {
        std::string text = Colonize::TextUtils::stripFormatting(line.getPlainText());
        replaceAll(text, "%COUNTRY", countryName);
        replaceAll(text, "%STRING0", countryName);
        const bool centered = line.centered || line.newParagraph;
        if (!centered && !text.empty() && continues) {
            paragraphs.back().text += " " + text;
            continue;
        }
        continues = !centered && !text.empty();
        paragraphs.push_back({std::move(text), centered});
    }
    while (!paragraphs.empty() && paragraphs.back().text.empty()) paragraphs.pop_back();
    return paragraphs;
}

void ThroneRoomScreen::onEnter() {
    _time = 0.0f;
    _finished = false;
    if (getGameData()) {
        _paragraphs = buildParagraphs(*getGameData(), _scene, _nation);
    }
    if (_assetManager) {
        // Load everything now, so that the fade does not stutter.
        _assetManager->loadPicture(getBackgroundFilename(_scene));
        for (const std::string& sheet : {getBannerFilename(_scene, _nation), getKingFilename(_scene)}) {
            if (!sheet.empty()) _assetManager->loadSpriteSheet(sheet);
        }
    }
    playEventMusic(MusicTrack::KingAudience);
}

void ThroneRoomScreen::onExit() {
    stopMusic();
    if (_assetManager) {
        _assetManager->unloadPicture(getBackgroundFilename(_scene));
    }
}

ScreenResult ThroneRoomScreen::finish() {
    if (_finished) {
        return ScreenResult::Continue;
    }
    _finished = true;
    if (_nextScreen) {
        setRootScreen(std::move(_nextScreen));
        return ScreenResult::SetRootScreen;
    }
    if (getScreenManager()) {
        // Close first: what follows may open a screen of its own.
        const auto onFinished = std::move(_onFinished);
        getScreenManager()->popScreen();
        if (onFinished) onFinished();
        return ScreenResult::Continue;
    }
    return ScreenResult::PopScreen;
}

ScreenResult ThroneRoomScreen::handleEvent(const SDL_Event& event) {
    if (_time < kSkipGraceSeconds) {
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN ||
        (event.type == SDL_KEYDOWN && event.key.repeat == 0 && !isModifierKey(event.key.keysym.sym))) {
        return finish();
    }
    return ScreenResult::Continue;
}

ScreenResult ThroneRoomScreen::update(float deltaTime) {
    if (_finished) {
        return ScreenResult::Continue;
    }
    _time += deltaTime;
    if (!_assetManager || !_assetManager->loadPicture(getBackgroundFilename(_scene))) {
        return finish(); // the picture is missing: go straight on
    }
    return ScreenResult::Continue;
}

void ThroneRoomScreen::renderSprite(SDL_Renderer* renderer, const std::string& filename,
                                    const SDL_Rect& view, float scale) const {
    const auto sheet = filename.empty() ? nullptr : _assetManager->loadSpriteSheet(filename);
    if (!sheet || !sheet->getSpriteData() || !sheet->getSprite(0)) {
        return;
    }
    const auto& sprite = sheet->getSpriteData()->getSprite(0);
    const int margin = sheet->sprites[0].artMargin;
    const auto edge = [scale](int position) { return static_cast<int>(std::lround(static_cast<float>(position) * scale)); };
    const int x = sprite.getAnchorX() - sprite.getWidth() / 2 - margin;
    const int y = sprite.getAnchorY() - sprite.getHeight() + 1 - margin;
    const SDL_Rect target{view.x + edge(x), view.y + edge(y),
                          edge(sprite.getWidth() + 2 * margin), edge(sprite.getHeight() + 2 * margin)};
    HdArt::renderCopy(renderer, sheet->getSprite(0), nullptr, &target);
}

void ThroneRoomScreen::renderText(SDL_Renderer* renderer, const SDL_Rect& view, float scale) {
    if (!_fontManager) {
        return;
    }
    const SDL_Rect area = getScrollArea(_scene);
    const int lineHeight = Viceroy::getLineHeight(_fontManager.get(), FontType::King) + 1;
    const SDL_Color ink = getColor(PaletteIndex::Black);
    int y = area.y;
    const auto drawLine = [&](const std::string& line, bool centered) {
        const int indent = centered ? (area.w - measureText(line, FontType::King)) / 2 : 0;
        Viceroy::drawText(renderer, _fontManager.get(), _textCache.get(), line,
                          view.x + static_cast<int>(static_cast<float>(area.x + indent) * scale),
                          view.y + static_cast<int>(static_cast<float>(y) * scale),
                          ink, FontType::King, TextAlign::Left, scale, scale);
        y += lineHeight;
    };
    for (const Paragraph& paragraph : _paragraphs) {
        if (paragraph.text.empty()) {
            y += lineHeight;
            continue;
        }
        std::istringstream words(paragraph.text);
        std::string word, line;
        while (words >> word) {
            if (!line.empty() && measureText(line + " " + word, FontType::King) > area.w) {
                drawLine(line, paragraph.centered);
                line.clear();
            }
            line += (line.empty() ? "" : " ") + word;
        }
        drawLine(line, paragraph.centered);
    }
}

void ThroneRoomScreen::render(SDL_Renderer* renderer) {
    assert(renderer != nullptr && "ThroneRoomScreen::render called with null renderer");
    setRenderer(renderer);
    int screenW = 0, screenH = 0;
    getScreenSize(renderer, screenW, screenH);
    const SDL_Rect whole{0, 0, screenW, screenH};
    const SDL_Color black = getColor(PaletteIndex::Black);
    SDL_SetRenderDrawColor(renderer, black.r, black.g, black.b, 255);
    SDL_RenderFillRect(renderer, &whole);

    const auto background = _assetManager ? _assetManager->loadPicture(getBackgroundFilename(_scene)) : nullptr;
    if (!background || !background->texture) {
        return;
    }
    const float scale = std::min(static_cast<float>(screenW) / 320.0f, static_cast<float>(screenH) / 200.0f);
    const int viewW = static_cast<int>(std::lround(320.0f * scale));
    const int viewH = static_cast<int>(std::lround(200.0f * scale));
    const SDL_Rect view{(screenW - viewW) / 2, (screenH - viewH) / 2, viewW, viewH};
    HdArt::renderCopy(renderer, background->texture, nullptr, &view);

    renderSprite(renderer, getBannerFilename(_scene, _nation), view, scale);
    renderSprite(renderer, getKingFilename(_scene), view, scale);
    renderText(renderer, view, scale);

    if (_time < kFadeSeconds) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, black.r, black.g, black.b,
                               static_cast<Uint8>(std::lround(255.0f * (1.0f - _time / kFadeSeconds))));
        SDL_RenderFillRect(renderer, &whole);
    }
}

} // namespace Viceroy
