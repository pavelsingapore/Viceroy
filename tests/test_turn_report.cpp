#include "Dialog.h"
#include "colonize/GameData.h"
#include "colonize/TextParser.h"
#include "game/GameState.h"
#include "game/TurnReport.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

#include "TestFixturePaths.h"

using namespace Viceroy;

namespace {

using Target = TurnReportEntry::Target;

Colonize::ColonyData makeColony(const GameState& state, const std::string& name, int x) {
    Colonize::ColonyData colony{};
    std::strncpy(colony.name, name.c_str(), sizeof(colony.name) - 1);
    colony.nation = static_cast<uint8_t>(state.getHumanPlayerIndex());
    colony.population = 3;
    colony.x = static_cast<uint8_t>(x);
    colony.y = 20;
    return colony;
}

std::unique_ptr<GameState> createState() {
    auto state = GameState::createNewGame(Colonize::Difficulty::Conquistador, Colonize::Nation::English, "Tester");
    state->addColony(makeColony(*state, "York", 10));
    state->addColony(makeColony(*state, "York Town", 14));
    return state;
}

TurnAlert makeAlert(TurnAlertKind kind, const std::string& dialog, int colony, const std::string& place) {
    TurnAlert alert;
    alert.kind = kind;
    alert.dialogName = dialog;
    alert.colonyIndex = colony;
    alert.placeholderString0 = place;
    return alert;
}

void testOrderAndTargets(const Colonize::GameData& gameData, const DialogManager& dialogs) {
    const auto state = createState();
    const std::vector<TurnAlert> news{
        makeAlert(TurnAlertKind::NewImmigrant, "", -1, "London"),
        makeAlert(TurnAlertKind::BuildingCompleted, "", 1, "York Town"),
        makeAlert(TurnAlertKind::BuildingCompleted, "", 0, "York"),
        makeAlert(TurnAlertKind::ColonyStarvation, "", 0, "York"),
    };
    auto withText = news;
    for (auto& alert : withText) {
        alert.message = "Text";
    }
    const auto report = TurnReportBuilder::build(*state, gameData, dialogs, withText, {});
    assert(report.entries.size() == 4);
    assert(report.entries[0].place == "York" && report.entries[0].isWarning);
    assert(report.entries[1].place == "York" && !report.entries[1].isWarning);
    assert(report.entries[2].place == "York Town" && report.entries[2].target == Target::Colony);
    assert(report.entries[3].place == "London" && report.entries[3].target == Target::Europe);
    assert(report.year == state->getYear());

    // An alert without any text is left out
    assert(TurnReportBuilder::build(*state, gameData, dialogs, news, {}).entries.empty());
}

void testSales(const Colonize::GameData& gameData, const DialogManager& dialogs) {
    const auto state = createState();
    const auto report = TurnReportBuilder::build(*state, gameData, dialogs, {},
                                                 {"York Town custom house sold 50 Furs", "Somewhere else sold 10 Ore"});
    assert(report.entries.size() == 2);
    assert(report.entries[0].place == "York Town"); // Not the colony with the shorter name
    assert(report.entries[0].text == "Custom house sold 50 Furs");
    assert(report.entries[1].place.empty() && report.entries[1].target == Target::None);
}

void testPlaceholders(const Colonize::GameData& gameData, const DialogManager& dialogs) {
    const auto state = createState();
    int used = 0;
    for (const char* name : {"NEWCOLONIST", "SONSUP", "SONSDOWN", "NEWCARGO", "SPOILED", "STARVATION"}) {
        if (!dialogs.hasDialog(std::string("REPORT_") + name) && !dialogs.hasDialog(name)) {
            continue;
        }
        auto alert = makeAlert(TurnAlertKind::SonsOfLibertyChange, name, 0, "York");
        alert.placeholderString1 = "Furs";
        alert.placeholderString2 = "Second";
        alert.placeholderString3 = "Third";
        alert.placeholderNumber0 = 42;
        const auto report = TurnReportBuilder::build(*state, gameData, dialogs, {alert}, {});
        assert(report.entries.size() == 1);
        assert(report.entries[0].text.find("%STRING") == std::string::npos);
        assert(report.entries[0].text.find("%NUMBER") == std::string::npos);
        ++used;
    }
    assert(used >= 2);
}

void testColonyLookup() {
    const auto state = createState();
    TurnReportEntry entry;
    entry.target = Target::Colony;
    entry.place = "York Town";
    entry.colonyIndex = 1;
    assert(TurnReportBuilder::findColony(*state, entry) == 1);
    entry.colonyIndex = 0; // Renumbered since the report was made
    assert(TurnReportBuilder::findColony(*state, entry) == 1);
    entry.place = "Lost";
    assert(TurnReportBuilder::findColony(*state, entry) == -1);
}

void testKinds() {
    assert(TurnReportBuilder::isRoutineNews(TurnAlertKind::BuildingCompleted));
    assert(TurnReportBuilder::isRoutineNews(TurnAlertKind::RawMaterialShortage));
    assert(!TurnReportBuilder::isRoutineNews(TurnAlertKind::TaxHikeDemand));
    assert(!TurnReportBuilder::isRoutineNews(TurnAlertKind::FoundingFatherNomination));
    assert(!TurnReportBuilder::isRoutineNews(TurnAlertKind::ColonyVanished));
    assert(!TurnReportBuilder::isRoutineNews(TurnAlertKind::GameOver));
}

} // namespace

int main() {
    Colonize::GameData gameData;
    const bool loaded = gameData.load(ViceroyTest::getAssetsDirString());
    assert(loaded && "Failed to load assets");
    DialogManager dialogs;
    dialogs.loadFromTextFile(gameData.getGameText());
    testOrderAndTargets(gameData, dialogs);
    testSales(gameData, dialogs);
    testPlaceholders(gameData, dialogs);
    testColonyLookup();
    testKinds();
    std::cout << "All turn report tests passed!\n";
    return 0;
}
