#pragma once

#include "Screen.h"
#include "colonize/SaveGame.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Viceroy {

/** The three scenes in the throne room of the mother country. */
enum class ThroneRoomScene {
    Commission,  // new game: the king makes the player Viceroy of the New World
    KingLoses,   // the colonies have won the war of independence
    KingWins     // the colonies have lost it
};

/**
 * Full-screen audience of VICEROY.EXE: the throne room (KINGLSS1.PIK or KINGLSS2.PIK), the banners
 * of the nation, the king, and his words on the scroll (GAME.TXT @VICEROY, @VICEROY2, @KINGLOSE, @KINGWIN).
 *
 * Any key or click ends it: the next screen, if there is one, becomes the root screen, else this one closes.
 */
class ThroneRoomScreen : public Screen {
public:
    /** Words on the scroll, line by line in the order of the text file. */
    struct Paragraph {
        std::string text;
        bool centered = false;
    };

    ThroneRoomScreen(ThroneRoomScene scene, Colonize::Nation nation,
                     std::unique_ptr<Screen> nextScreen = nullptr, std::function<void()> onFinished = nullptr);
    ~ThroneRoomScreen() override;

    void onEnter() override;
    void onExit() override;
    ScreenResult handleEvent(const SDL_Event& event) override;
    ScreenResult update(float deltaTime) override;
    void render(SDL_Renderer* renderer) override;
    bool isResponsiveFullWindow() const override { return true; }

    static std::string getBackgroundFilename(ThroneRoomScene scene);
    static std::string getKingFilename(ThroneRoomScene scene);
    /** Banners of a nation; an empty name for anyone but the four colonial powers. */
    static std::string getBannerFilename(ThroneRoomScene scene, Colonize::Nation nation);
    static std::string getTextName(ThroneRoomScene scene, Colonize::Nation nation);

    static std::vector<Paragraph> buildParagraphs(const Colonize::GameData& gameData, ThroneRoomScene scene,
                                                  Colonize::Nation nation);

private:
    ScreenResult finish();
    void renderSprite(SDL_Renderer* renderer, const std::string& filename, const SDL_Rect& view, float scale) const;
    void renderText(SDL_Renderer* renderer, const SDL_Rect& view, float scale);

    ThroneRoomScene _scene;
    Colonize::Nation _nation;
    std::unique_ptr<Screen> _nextScreen;
    std::function<void()> _onFinished;
    std::vector<Paragraph> _paragraphs;
    float _time = 0.0f;
    bool _finished = false;
};

} // namespace Viceroy
