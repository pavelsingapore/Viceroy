// The turn button in the bottom right corner (modern map controls).
#include "AssetManager.h"
#include "Dialog.h"
#include "FontManager.h"
#include "GameState.h"
#include "LabelManager.h"
#include "Screen.h"
#include "TestFixturePaths.h"
#include "colonize/GameData.h"
#include "game/ClientConfig.h"
#include "game/UnitActionSystem.h"
#include "screens/ColonyScreen.h"
#include "screens/GameScreen.h"

#include <SDL.h>
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>

using namespace Viceroy;
using Button = SidePanelWidget::TurnButton;
using Task = SidePanelWidget::TurnTask;

namespace {

constexpr int kColonyX = 12;
constexpr int kColonyY = 10;
constexpr uint8_t kNoProject = 255;

std::unique_ptr<GameState> makeState() {
  auto state = std::make_unique<GameState>();
  for (int nation = 0; nation < Colonize::NUM_NATIONS; ++nation) {
    state->setPlayerControl(nation, nation == 0
                                        ? Colonize::PlayerControl::Human
                                        : Colonize::PlayerControl::Withdrawn);
  }
  auto &header = state->getHeader();
  header.year = 1492;
  header.turn = 1;
  header.mapSizeX = 58;
  header.mapSizeY = 72;
  header.events.discoveryOfTheNewWorld = 1;
  header.events.buildingAColony = 1;
  header.events.meetingTheNatives = 1;
  header.events.discoveryOfThePacificOcean = 1;
  state->setTutorialHintsEnabled(false);

  Colonize::MapTile plains{};
  plains.tile = 2;
  Colonize::MapTile explored{};
  explored.full = 0x10;
  for (int y = 8; y <= 14; ++y) {
    for (int x = 8; x <= 14; ++x) {
      state->setTile(0, x, y, plains);
      state->setTile(3, x, y, explored);
    }
  }

  // One carpenter with lumber at hand, and nothing to build.
  Colonize::ColonyData colony{};
  std::strncpy(colony.name, "Jamestown", sizeof(colony.name) - 1);
  colony.x = kColonyX;
  colony.y = kColonyY;
  colony.nation = 0;
  colony.population = 1;
  colony.occupation[0] =
      static_cast<uint8_t>(Colonize::Profession::MasterCarpenter);
  colony.profession[0] =
      static_cast<uint8_t>(Colonize::Profession::MasterCarpenter);
  std::fill(std::begin(colony.tiles), std::end(colony.tiles), -1);
  colony.buildings.townHall = 1;
  colony.buildings.carpentersShop = 1;
  colony.buildingInProduction = kNoProject;
  colony.stock[static_cast<int>(Colonize::CargoType::Food)] = 90;
  colony.stock[static_cast<int>(Colonize::CargoType::Lumber)] = 90;
  state->addColony(colony);

  for (const int x : {10, 11}) {
    Colonize::UnitData soldier{};
    soldier.type = static_cast<uint8_t>(Colonize::UnitType::Soldier);
    soldier.owner = 0;
    soldier.x = static_cast<uint8_t>(x);
    soldier.y = 11;
    soldier.transportChain.prevUnitIdx = -1;
    soldier.transportChain.nextUnitIdx = -1;
    state->addUnit(soldier);
  }
  return state;
}

struct Game {
  SDL_Surface *surface = nullptr;
  SDL_Renderer *renderer = nullptr;
  std::shared_ptr<Colonize::GameData> gameData;
  std::shared_ptr<FontManager> fontManager;
  AssetManager assetManager;
  LabelManager labelManager;
  DialogManager dialogManager;
  ClientConfig config;
  ScreenManager screenManager;
  GameScreen *screen = nullptr;

  explicit Game(bool modernControls) {
    const std::string assets = ViceroyTest::getAssetsDirString();
    surface = SDL_CreateRGBSurfaceWithFormat(0, 640, 400, 32,
                                             SDL_PIXELFORMAT_RGBA32);
    renderer = SDL_CreateSoftwareRenderer(surface);
    assert(renderer);

    gameData = std::make_shared<Colonize::GameData>();
    Colonize::ExtensionLoadOptions options;
    options.builtinOverlayDirs = {"extensions"};
    const bool loaded = gameData->load(assets, options);
    assert(loaded);
    fontManager = std::make_shared<FontManager>();
    fontManager->setAssetsPath(assets);
    fontManager->loadDefaultPalette();
    fontManager->loadStandardFonts();
    assetManager.initialize(renderer, assets);
    assetManager.setDefaultPalette(fontManager->getPalette());
    labelManager.loadFromTextFile(gameData->getLabels());
    dialogManager.loadFromTextFile(gameData->getGameText());
    config.setModernMapControlsEnabled(modernControls);

    screenManager.setRenderer(renderer);
    screenManager.setClientConfig(&config);
    screenManager.setDialogManager(&dialogManager);
    screenManager.setLabelManager(&labelManager);
    screenManager.setAssetManager(&assetManager);
    screenManager.setGameData(gameData);
    screenManager.setFontManager(fontManager);
    screenManager.setPalette(fontManager->getPalette());
    screenManager.setAssetsPath(assets);

    auto gameScreen = std::make_unique<GameScreen>(makeState());
    screen = gameScreen.get();
    screenManager.setRootScreen(std::move(gameScreen));
    screenManager.applyPendingTransitions();
    screenManager.render(renderer);
  }

  ~Game() {
    screenManager.setRootScreen(nullptr);
    SDL_DestroyRenderer(renderer);
    SDL_FreeSurface(surface);
  }

  GameState &state() { return *screen->getGameState(); }
  Button button() const { return screen->currentTurnButton(); }
  SidePanelWidget::PanelLayout layout() const {
    return screen->getSidePanel().getPanelLayout();
  }

  void click(int x, int y, uint8_t mouseButton, uint8_t clicks) {
    SDL_Event event{};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = mouseButton;
    event.button.clicks = clicks;
    event.button.x = x;
    event.button.y = y;
    screenManager.handleEvent(event);
    event.type = SDL_MOUSEBUTTONUP;
    screenManager.handleEvent(event);
    screenManager.applyPendingTransitions();
    screenManager.render(renderer);
  }

  void clickButton(uint8_t mouseButton = SDL_BUTTON_LEFT, uint8_t clicks = 1) {
    const SDL_Rect rect = SidePanelWidget::getTurnButtonRect(layout());
    click(rect.x + rect.w / 2, rect.y + rect.h / 2, mouseButton, clicks);
  }

  void clickNoteRow(int row) {
    const auto &panel = screen->getSidePanel();
    const SDL_Rect rect = SidePanelWidget::getTurnNoteRect(
        layout(), static_cast<int>(panel.getTurnNote().size()));
    const int x = rect.x + rect.w / 2;
    for (int y = rect.y; y < rect.y + rect.h; ++y) {
      if (panel.getTurnNoteRowAt(x, y) == row) {
        click(x, y + 2, SDL_BUTTON_LEFT, 1);
        return;
      }
    }
    assert(!"no such row");
  }

  void pressKey(SDL_Keycode key) {
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.sym = key;
    screenManager.handleEvent(event);
    screenManager.applyPendingTransitions();
    screenManager.render(renderer);
  }
};

void test_note_leads_to_unfinished_work() {
  std::cout << "Testing the note about unfinished work..." << std::endl;
  Game game(true);
  auto &state = game.state();
  const auto &panel = game.screen->getSidePanel();
  assert(game.button() == Button::EndTurn);
  assert(panel.getUnitsAwaitingOrders() == 2);
  assert(panel.getTurnNote().empty());

  game.clickButton();
  assert(state.getYear() == 1492);
  assert(panel.getTurnNote().size() == 2);
  assert(panel.getTurnNote()[0].kind == Task::Kind::Units);
  assert(panel.getTurnNote()[0].count == 2);
  assert(panel.getTurnNote()[1].kind == Task::Kind::Colony);
  assert(panel.getTurnNote()[1].index == 0);

  // The first line selects a waiting unit.
  game.clickNoteRow(0);
  assert(!game.screen->isTurnNoteOpen());
  assert(state.getActiveUnitIndex() >= 0);
  assert(panel.getUnitsAwaitingOrders() == 0);

  // The second line opens the building list of the colony.
  game.clickButton();
  game.clickNoteRow(1);
  assert(dynamic_cast<ColonyScreen *>(game.screenManager.getCurrentScreen()));
  game.pressKey(SDLK_ESCAPE); // the list of buildings
  assert(dynamic_cast<ColonyScreen *>(game.screenManager.getCurrentScreen()));
  game.pressKey(SDLK_ESCAPE); // the colony
  assert(game.screenManager.getCurrentScreen() == game.screen);
  assert(!game.screen->isTurnNoteOpen());

  // Units with a standing order and colonies with a project do not count.
  state.getUnit(0)->order = UnitActionSystem::kOrderFortified;
  state.getColonies()[0].buildingInProduction = 0;
  assert(game.screen->openTurnTasks().size() == 1);
  assert(game.screen->openTurnTasks()[0].count == 1);
  state.getUnit(1)->order = UnitActionSystem::kOrderFortified;
  assert(game.screen->openTurnTasks().empty());
  game.clickButton();
  assert(state.getYear() == 1493);
  std::cout << "[PASS] test_note_leads_to_unfinished_work" << std::endl;
}

void test_units_line_selects_the_closest_unit() {
  std::cout << "Testing the closest unit from the note..." << std::endl;
  Game game(true);
  auto &state = game.state();
  auto &map = game.screen->getMapViewport();
  state.getUnit(0)->x = 5;
  state.getUnit(0)->y = 5;
  state.getUnit(1)->x = 50;
  state.getUnit(1)->y = 60;
  for (const int expected : {1, 0}) {
    const auto unit = *state.getUnit(expected);
    state.setActiveUnitIndex(-1);
    map.centerOnTile(unit.x, unit.y);
    game.clickButton();
    game.clickNoteRow(0);
    assert(state.getActiveUnitIndex() == expected);
  }

  // From the selected unit the line goes on to another one.
  game.clickButton();
  game.clickNoteRow(0);
  assert(state.getActiveUnitIndex() == 1);
  std::cout << "[PASS] test_units_line_selects_the_closest_unit" << std::endl;
}

void test_second_press_ends_the_turn_anyway() {
  std::cout << "Testing the second press of the turn button..." << std::endl;
  Game game(true);
  game.clickButton();
  assert(game.screen->isTurnNoteOpen());

  // Neither a double click nor a right click ends the turn.
  game.clickButton(SDL_BUTTON_LEFT, 2);
  game.clickButton(SDL_BUTTON_RIGHT);
  assert(game.screen->isTurnNoteOpen());
  assert(game.state().getYear() == 1492);

  // Escape only closes the note, and a click on the map does too.
  game.pressKey(SDLK_ESCAPE);
  assert(!game.screen->isTurnNoteOpen());
  assert(!game.screen->hasActiveDialog());
  game.clickButton();
  assert(game.screen->isTurnNoteOpen());
  game.click(100, 200, SDL_BUTTON_LEFT, 1);
  assert(!game.screen->isTurnNoteOpen());

  game.clickButton();
  assert(game.state().getYear() == 1492);
  game.clickButton();
  assert(game.state().getYear() == 1493);
  assert(!game.screen->isTurnNoteOpen());
  std::cout << "[PASS] test_second_press_ends_the_turn_anyway" << std::endl;
}

void test_many_idle_colonies_share_a_line() {
  std::cout << "Testing the note with many idle colonies..." << std::endl;
  Game game(true);
  auto &state = game.state();
  for (const int x : {9, 14}) {
    Colonize::ColonyData colony = state.getColonies()[0];
    colony.x = static_cast<uint8_t>(x);
    state.addColony(colony);
  }
  const auto tasks = game.screen->openTurnTasks();
  assert(tasks.size() == 2);
  assert(tasks[1].kind == Task::Kind::Colonies);
  assert(tasks[1].count == 3);
  assert(tasks[1].index == 0);
  std::cout << "[PASS] test_many_idle_colonies_share_a_line" << std::endl;
}

void test_status_lines_stay_below_the_button() {
  std::cout << "Testing the status lines under the turn button..." << std::endl;
  Game game(true);
  const auto layout = game.layout();
  const SDL_Rect button = SidePanelWidget::getTurnButtonRect(layout);
  const int x = button.x + button.w / 2;
  const int y = layout.toScreenY(layout.virtualHeight - 5);
  assert(y > button.y + button.h);
  assert(game.screen->getSidePanel().isPointInUnitsAwaitingHint(x, y));
  game.click(x, y, SDL_BUTTON_LEFT, 1);
  assert(game.state().getActiveUnitIndex() >= 0);
  std::cout << "[PASS] test_status_lines_stay_below_the_button" << std::endl;
}

void test_space_still_ends_the_turn() {
  std::cout << "Testing the space bar next to the turn button..." << std::endl;
  Game game(true);
  auto &state = game.state();
  for (int i = 0; i < 2; ++i) {
    state.getUnit(i)->order = UnitActionSystem::kOrderFortified;
  }
  state.getColonies()[0].buildingInProduction = 0;
  game.screen->onResume();
  assert(game.button() == Button::EndTurn);
  assert(game.screen->isAwaitingEndOfTurn());
  game.pressKey(SDLK_SPACE);
  assert(state.getYear() == 1493);
  std::cout << "[PASS] test_space_still_ends_the_turn" << std::endl;
}

void test_orders_of_the_selected_unit() {
  std::cout << "Testing the list of orders..." << std::endl;
  using Order = SidePanelWidget::UnitOrder;
  Game game(true);
  auto &state = game.state();
  const auto &panel = game.screen->getSidePanel();
  assert(panel.getUnitOrders().empty());

  state.setActiveUnitIndex(0);
  game.screenManager.render(game.renderer);
  const auto orders = panel.getUnitOrders();
  const auto has = [&](Order order) {
    return std::find(orders.begin(), orders.end(), order) != orders.end();
  };
  assert(orders.front() == Order::GoToPlace);
  assert(has(Order::Fortify) && has(Order::Sentry) && has(Order::Skip));
  assert(!has(Order::GoToPort) && !has(Order::BuildRoad) && !has(Order::LoadCargo));
  for (const Order order : orders) {
    assert(!SidePanelWidget::getUnitOrderLabel(order, &game.labelManager, game.gameData.get()).empty());
  }

  // A click on a line gives the order, like its key.
  const auto layout = game.layout();
  const int x = layout.toScreenX(20);
  int y = layout.screenY;
  while (y < layout.screenY + layout.screenH &&
         (panel.getUnitOrderRowAt(x, y) < 0 ||
          orders[static_cast<size_t>(panel.getUnitOrderRowAt(x, y))] != Order::Fortify)) {
    ++y;
  }
  game.click(x, y + 2, SDL_BUTTON_LEFT, 1);
  assert(state.getUnit(0)->order == UnitActionSystem::kOrderFortify);
  std::cout << "[PASS] test_orders_of_the_selected_unit" << std::endl;
}

void test_classic_controls_have_no_button() {
  std::cout << "Testing classic controls without the turn button..."
            << std::endl;
  Game game(false);
  assert(game.button() == Button::Hidden);
  game.pressKey(SDLK_SPACE);
  assert(game.state().getYear() == 1492);
  game.pressKey(SDLK_SPACE); // the last unit: the turn ends by itself
  assert(game.state().getYear() == 1493);
  std::cout << "[PASS] test_classic_controls_have_no_button" << std::endl;
}

} // namespace

int main() {
  if (ViceroyTest::getAssetsDir().empty()) {
    std::cout << "Skipping turn button tests (no game assets)" << std::endl;
    return 0;
  }
  test_note_leads_to_unfinished_work();
  test_units_line_selects_the_closest_unit();
  test_second_press_ends_the_turn_anyway();
  test_many_idle_colonies_share_a_line();
  test_status_lines_stay_below_the_button();
  test_space_still_ends_the_turn();
  test_orders_of_the_selected_unit();
  test_classic_controls_have_no_button();
  std::cout << "All turn button tests passed!" << std::endl;
  return 0;
}
