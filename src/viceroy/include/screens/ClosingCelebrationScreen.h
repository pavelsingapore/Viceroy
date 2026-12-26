#pragma once

#include "Screen.h"
#include "AnimationCompositor.h"
#include <functional>

namespace Viceroy {

/**
 * Victory closing celebration screen running 7 concurrent animation layers
 * (Liberty Bell swinging, fireworks, and cheering crowd) over CLOS-BKG.PIK.
 */
class ClosingCelebrationScreen : public Screen {
public:
    ClosingCelebrationScreen(std::function<void()> onFinished = nullptr);
    
    void onEnter() override;
    void onExit() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    ScreenResult update(float deltaTime) override;
    void render(SDL_Renderer* renderer) override;

private:
    void initConcurrentLayers();

    std::function<void()> _onFinished;
    AnimationCompositor _compositor;
    
    bool _isFinished = false;
};

} // namespace Viceroy

