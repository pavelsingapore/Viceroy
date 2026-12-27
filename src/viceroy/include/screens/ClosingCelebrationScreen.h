#pragma once

#include "Screen.h"
#include "AnimationCompositor.h"
#include "rendering/Fireworks.h"
#include <functional>
#include <memory>

namespace Viceroy {

/**
 * Victory closing celebration screen running 7 concurrent animation layers
 * (Liberty Bell swinging, fireworks, and cheering crowd) over CLOS-BKG.PIK.
 * With replacement art, more fireworks made by code burst in the sky behind the tower.
 */
class ClosingCelebrationScreen : public Screen {
public:
    ClosingCelebrationScreen(std::function<void()> onFinished = nullptr);
    ~ClosingCelebrationScreen() override;
    
    void onEnter() override;
    void onExit() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    ScreenResult update(float deltaTime) override;
    void render(SDL_Renderer* renderer) override;

private:
    void initConcurrentLayers();
    void initFireworks();
    void renderFireworks(SDL_Renderer* renderer, const SDL_Rect& view);
    void releaseForeground();

    std::function<void()> _onFinished;
    AnimationCompositor _compositor;
    std::unique_ptr<Fireworks> _fireworks;
    SDLUtil::RgbaImage _foregroundImage;  // the background picture without its sky, until it is a texture
    SDL_Texture* _foreground = nullptr;
    
    bool _isFinished = false;
};

} // namespace Viceroy

