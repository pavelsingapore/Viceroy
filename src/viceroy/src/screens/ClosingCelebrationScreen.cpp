#include "screens/ClosingCelebrationScreen.h"
#include "AssetManager.h"

namespace Viceroy {

ClosingCelebrationScreen::ClosingCelebrationScreen(std::function<void()> onFinished)
    : _onFinished(std::move(onFinished)) {
}

void ClosingCelebrationScreen::initConcurrentLayers() {
    if (!_assetManager) return;
    
    _compositor.setBackgroundPicture("CLOS-BKG.PIK");
    _compositor.clearTracks();
    
    // Order and delays (before each loop) from CLOSING.TXT. Every frame knows its own place in the picture.
    struct Layer {
        const char* sheet;
        int seriesId;
        int delay;
    };
    constexpr float kFramesPerSecond = 16.0f; // as in the opening
    constexpr Layer kLayers[] = {
        {"CLOS-FWK.SS", 4, 0},   // fireworks
        {"CLOS-BEL.SS", 6, 0},   // Liberty Bell
        {"CLOS-ROC.SS", 5, 100}, // a stone hits the sign of the inn
        {"CLOS-HAT.SS", 0, 16},  // hat thrown into the air
        {"CLOS-LDY.SS", 1, 0},
        {"CLOS-MAN.SS", 2, 0},
        {"CLOS-MIL.SS", 3, 0},
    };
    for (const Layer& layer : kLayers) {
        const auto sheet = _assetManager->loadSpriteSheet(layer.sheet);
        if (!sheet || sheet->getSpriteCount() == 0) continue;
        SpriteTrack track;
        track.assetPath = layer.sheet;
        track.seriesId = layer.seriesId;
        track.useAnchors = true;
        track.startFrame = 0;
        track.endFrame = sheet->getSpriteCount() - 1;
        track.repeatCount = -1;
        track.frameDuration = 1.0f / kFramesPerSecond;
        track.initialDelay = track.repeatDelay = static_cast<float>(layer.delay) / kFramesPerSecond;
        track.reset();
        if (layer.seriesId == 4) {
            // A bang for each of the bursts in the drawn sequence.
            track.onFrameAdvance = [this](SpriteTrack& t) {
                if (t.currentFrame == 1 || t.currentFrame == 29) playSound(Colonize::SoundId::HeavyCannonDistant, 0.6f);
                if (t.currentFrame == 36 || t.currentFrame == 42) playSound(Colonize::SoundId::SmallCannonClose, 0.6f);
            };
        }
        _compositor.addTrack(track);
    }
}

void ClosingCelebrationScreen::onEnter() {
    _isFinished = false;
    initConcurrentLayers();
    
    playEventMusic(MusicTrack::VictoryCelebration);
}

void ClosingCelebrationScreen::onExit() {
    stopMusic();
}

ScreenResult ClosingCelebrationScreen::handleEvent(const SDL_Event& event) {
    if (_isFinished) {
        return ScreenResult::Continue;
    }
    if (event.type == SDL_KEYDOWN) {
        if (event.key.keysym.sym == SDLK_ESCAPE ||
            event.key.keysym.sym == SDLK_SPACE ||
            event.key.keysym.sym == SDLK_RETURN) {
            
            // AUDIO TRIGGER: Stop victory music / stingers on dismiss
            // Audio::SoundManager::stopMusic();
            
            _isFinished = true;
            if (_onFinished) {
                _onFinished();
            }
            return ScreenResult::PopScreen;
        }
    } else if (event.type == SDL_MOUSEBUTTONDOWN) {
        // AUDIO TRIGGER: Stop victory music on click
        // Audio::SoundManager::stopMusic();
        
        _isFinished = true;
        if (_onFinished) {
            _onFinished();
        }
        return ScreenResult::PopScreen;
    }
    
    return ScreenResult::Continue;
}

ScreenResult ClosingCelebrationScreen::update(float deltaTime) {
    if (_isFinished) {
        return ScreenResult::PopScreen;
    }
    
    _compositor.update(deltaTime);
    return ScreenResult::Continue;
}

void ClosingCelebrationScreen::render(SDL_Renderer* renderer) {
    setRenderer(renderer);
    if (!_assetManager) return;
    
    int screenW = 0, screenH = 0;
    getScreenSize(renderer, screenW, screenH);
    _compositor.render(renderer, *_assetManager, screenW, screenH);
}

} // namespace Viceroy

