#pragma once

#include "Screen.h"
#include "colonize/SaveGame.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace Viceroy {

/**
 * Departure film at the start of a new game: ten pictures (LEVN0001.PIK to LEVN0010.PIK)
 * of the ship leaving the home port, each with its caption (GAME.TXT @BUILD1 to @BUILD10).
 *
 * VICEROY.EXE (0x4b72) shows a picture every 9.5 seconds while the world is being built.
 * World generation is instant here, so the film runs at reading pace with cross-fades.
 * Any key or click skips it. The next screen becomes the root screen afterwards.
 */
class DepartureFilmScreen : public Screen {
public:
    static constexpr int kFrameCount = 10;

    DepartureFilmScreen(std::unique_ptr<Screen> nextScreen, Colonize::Nation nation,
                        Colonize::Difficulty difficulty, std::string leaderName);
    ~DepartureFilmScreen() override;

    void onEnter() override;
    void onExit() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    ScreenResult update(float deltaTime) override;
    void render(SDL_Renderer* renderer) override;
    bool isResponsiveFullWindow() const override { return true; }

    /** Picture file of a frame (0 to 9). */
    static std::string getFrameFilename(int frame);

    /** Captions with the leader, difficulty, home port and country of this game filled in. */
    static std::array<std::string, kFrameCount> buildCaptions(const Colonize::GameData& gameData,
                                                             Colonize::Nation nation,
                                                             Colonize::Difficulty difficulty,
                                                             const std::string& leaderName);

    int getCurrentFrame() const { return _frame; }

private:
    ScreenResult finish();
    void renderFrame(SDL_Renderer* renderer, const CachedTexture& picture, Uint8 alpha) const;
    void renderCaption(SDL_Renderer* renderer, const std::string& caption, Uint8 alpha);

    std::unique_ptr<Screen> _nextScreen;
    Colonize::Nation _nation;
    Colonize::Difficulty _difficulty;
    std::string _leaderName;

    std::array<std::string, kFrameCount> _captions;
    std::shared_ptr<const CachedTexture> _picture;
    std::shared_ptr<const CachedTexture> _previousPicture;
    int _frame = 0;
    float _frameTime = 0.0f;
    float _totalTime = 0.0f;
    bool _finished = false;
};

} // namespace Viceroy
