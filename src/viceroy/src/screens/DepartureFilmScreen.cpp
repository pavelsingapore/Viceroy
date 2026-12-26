#include "screens/DepartureFilmScreen.h"
#include "AssetManager.h"
#include "colonize/GameData.h"
#include "colonize/TextParser.h"
#include "rendering/HdArt.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <unordered_map>

namespace Viceroy {

namespace {
constexpr float kFrameSeconds = 4.5f;
constexpr float kFadeSeconds = 1.0f;
constexpr float kSkipGraceSeconds = 0.5f; // the click that started the game must not skip the film
constexpr int kCaptionWidth = 310;        // @width of @BUILD1..10
constexpr int kCaptionY = 30;             // @y of @BUILD1..10

Uint8 toAlpha(float amount) {
    return static_cast<Uint8>(std::lround(std::clamp(amount, 0.0f, 1.0f) * 255.0f));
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
} // namespace

DepartureFilmScreen::DepartureFilmScreen(std::unique_ptr<Screen> nextScreen, Colonize::Nation nation,
                                         Colonize::Difficulty difficulty, std::string leaderName)
    : _nextScreen(std::move(nextScreen)),
      _nation(nation),
      _difficulty(difficulty),
      _leaderName(std::move(leaderName)) {
}

DepartureFilmScreen::~DepartureFilmScreen() = default;

std::string DepartureFilmScreen::getFrameFilename(int frame) {
    char name[16];
    std::snprintf(name, sizeof(name), "LEVN%04d.PIK", std::clamp(frame, 0, kFrameCount - 1) + 1);
    return name;
}

std::array<std::string, DepartureFilmScreen::kFrameCount> DepartureFilmScreen::buildCaptions(
    const Colonize::GameData& gameData, Colonize::Nation nation,
    Colonize::Difficulty difficulty, const std::string& leaderName) {
    const int nationIndex = static_cast<int>(nation);
    const auto& text = gameData.getGameText();

    // As in VICEROY.EXE 0x4c0d: frames 2 to 4 set the names, later frames keep them.
    std::unordered_map<int, std::string> names;
    std::array<std::string, kFrameCount> captions;
    for (int frame = 0; frame < kFrameCount; ++frame) {
        if (frame == 1) {
            const auto* level = gameData.getDifficultyLevel(static_cast<int>(difficulty));
            names[0] = level ? level->name : "";
            names[1] = leaderName;
        } else if (frame == 2) {
            const auto* country = gameData.getCountryByIndex(nationIndex);
            names[0] = country ? country->homePort : "";
        } else if (frame == 3) {
            const auto* country = gameData.getCountryByIndex(nationIndex);
            names[0] = country ? country->name : "";
            const auto* rulers = text.getEntry("MYLEADER");
            if (rulers && nationIndex >= 0 && nationIndex < static_cast<int>(rulers->lines.size())) {
                names[1] = rulers->lines[static_cast<size_t>(nationIndex)].getPlainText();
            }
        }

        const auto* entry = text.getEntry("BUILD" + std::to_string(frame + 1));
        if (!entry) {
            continue;
        }
        std::string& caption = captions[static_cast<size_t>(frame)];
        for (const auto& line : entry->lines) {
            const std::string plain = Colonize::TextUtils::stripFormatting(line.getPlainText());
            if (plain.empty()) {
                continue;
            }
            if (!caption.empty()) {
                caption += ' ';
            }
            caption += plain;
        }
        caption = Colonize::TextUtils::formatText(caption, names);
    }
    return captions;
}

void DepartureFilmScreen::onEnter() {
    _frame = 0;
    _frameTime = 0.0f;
    _totalTime = 0.0f;
    _finished = false;
    if (getGameData()) {
        _captions = buildCaptions(*getGameData(), _nation, _difficulty, _leaderName);
    }
    if (_assetManager) {
        _picture = _assetManager->loadPicture(getFrameFilename(0));
    }
    if (_picture) {
        playMusic(MusicTrack::OpeningVoyage);
    }
}

void DepartureFilmScreen::onExit() {
    if (_picture) {
        stopMusic();
    }
    _picture = nullptr;
    _previousPicture = nullptr;
    if (_assetManager) {
        for (int frame = 0; frame < kFrameCount; ++frame) {
            _assetManager->unloadPicture(getFrameFilename(frame));
        }
    }
}

ScreenResult DepartureFilmScreen::finish() {
    if (_finished) {
        return ScreenResult::Continue;
    }
    _finished = true;
    if (!_nextScreen) {
        return ScreenResult::PopScreen;
    }
    setRootScreen(std::move(_nextScreen));
    return ScreenResult::SetRootScreen;
}

ScreenResult DepartureFilmScreen::handleEvent(const SDL_Event& event) {
    if (_totalTime < kSkipGraceSeconds) {
        return ScreenResult::Continue;
    }
    if (event.type == SDL_MOUSEBUTTONDOWN ||
        (event.type == SDL_KEYDOWN && event.key.repeat == 0 && !isModifierKey(event.key.keysym.sym))) {
        return finish();
    }
    return ScreenResult::Continue;
}

ScreenResult DepartureFilmScreen::update(float deltaTime) {
    if (_finished) {
        return ScreenResult::Continue;
    }
    if (!_picture) {
        return finish(); // the pictures are missing: go straight to the game
    }

    _totalTime += deltaTime;
    _frameTime += deltaTime;

    if (_previousPicture && _frameTime >= kFadeSeconds) {
        // The pictures are large, so only the ones on screen and the next one stay in memory.
        _previousPicture = nullptr;
        _assetManager->unloadPicture(getFrameFilename(_frame - 1));
    }
    if (_frame + 1 < kFrameCount && _frameTime >= kFadeSeconds) {
        // Load ahead while the picture stands still, so that the cross-fade does not stutter.
        _assetManager->loadPicture(getFrameFilename(_frame + 1));
    }

    if (_frameTime < kFrameSeconds) {
        return ScreenResult::Continue;
    }
    if (_frame + 1 >= kFrameCount) {
        return finish();
    }
    auto next = _assetManager->loadPicture(getFrameFilename(_frame + 1));
    if (!next) {
        return finish();
    }
    _previousPicture = std::move(_picture);
    _picture = std::move(next);
    ++_frame;
    _frameTime = 0.0f;
    return ScreenResult::Continue;
}

void DepartureFilmScreen::renderFrame(SDL_Renderer* renderer, const CachedTexture& picture, Uint8 alpha) const {
    if (!picture.texture || picture.width <= 0 || alpha == 0) {
        return;
    }
    // Fill the width. A wide window cuts off sky, never the harbor.
    int screenW = 0, screenH = 0;
    getScreenSize(renderer, screenW, screenH);
    const int height = static_cast<int>(std::lround(static_cast<double>(screenW) * picture.height / picture.width));
    const SDL_Rect target{0, height > screenH ? screenH - height : (screenH - height) / 2, screenW, height};

    SDL_SetTextureBlendMode(picture.texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(picture.texture, alpha);
    HdArt::renderCopy(renderer, picture.texture, nullptr, &target);
    SDL_SetTextureAlphaMod(picture.texture, 255);
}

void DepartureFilmScreen::renderCaption(SDL_Renderer* renderer, const std::string& caption, Uint8 alpha) {
    alpha = static_cast<Uint8>(alpha / 15 * 15); // few steps, as each one is a texture in the text cache
    if (caption.empty() || alpha == 0 || !_fontManager) {
        return;
    }
    std::vector<std::string> lines;
    std::istringstream words(caption);
    std::string word;
    while (words >> word) {
        if (!lines.empty() && measureText(lines.back() + " " + word) <= kCaptionWidth) {
            lines.back() += " " + word;
        } else {
            lines.push_back(word);
        }
    }

    int screenW = 0, screenH = 0;
    getScreenSize(renderer, screenW, screenH);
    const float scale = std::min(static_cast<float>(screenW) / 320.0f, static_cast<float>(screenH) / 200.0f);
    const int lineHeight = Viceroy::getLineHeight(_fontManager.get()) + 2;
    const int shadowOffset = std::max(1, static_cast<int>(std::lround(scale * 0.5f)));

    SDL_Color white = getColor(PaletteIndex::White);
    SDL_Color black = getColor(PaletteIndex::Black);
    white.a = alpha;
    black.a = static_cast<Uint8>(alpha * alpha / 255); // fainter than the letters, or fading text turns dark
    int y = static_cast<int>(kCaptionY * scale);
    for (const std::string& line : lines) {
        const int x = (screenW - static_cast<int>(static_cast<float>(measureText(line)) * scale)) / 2;
        Viceroy::drawText(renderer, _fontManager.get(), _textCache.get(), line, x + shadowOffset, y + shadowOffset,
                          black, FontType::Normal, TextAlign::Left, scale, scale);
        Viceroy::drawText(renderer, _fontManager.get(), _textCache.get(), line, x, y,
                          white, FontType::Normal, TextAlign::Left, scale, scale);
        y += static_cast<int>(static_cast<float>(lineHeight) * scale);
    }
}

void DepartureFilmScreen::render(SDL_Renderer* renderer) {
    assert(renderer != nullptr && "DepartureFilmScreen::render called with null renderer");
    setRenderer(renderer);
    int screenW = 0, screenH = 0;
    getScreenSize(renderer, screenW, screenH);
    const SDL_Color black = getColor(PaletteIndex::Black);
    SDL_SetRenderDrawColor(renderer, black.r, black.g, black.b, 255);
    const SDL_Rect whole{0, 0, screenW, screenH};
    SDL_RenderFillRect(renderer, &whole);
    if (!_picture) {
        return;
    }

    if (_previousPicture) {
        renderFrame(renderer, *_previousPicture, 255);
    }
    renderFrame(renderer, *_picture, toAlpha(_frameTime / kFadeSeconds));

    // The old caption is gone before the new one appears, so they never overlap.
    const float halfFade = kFadeSeconds / 2.0f;
    if (_previousPicture && _frameTime < halfFade) {
        renderCaption(renderer, _captions[static_cast<size_t>(_frame - 1)], toAlpha(1.0f - _frameTime / halfFade));
    } else {
        renderCaption(renderer, _captions[static_cast<size_t>(_frame)], toAlpha((_frameTime - halfFade) / halfFade));
    }
}

} // namespace Viceroy
