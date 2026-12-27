#include "game/TurnReport.h"

#include "Dialog.h"

#include <algorithm>
#include <cctype>

namespace Viceroy {

namespace {

// ICONS.SS
constexpr size_t kIconWagon = 8;
constexpr size_t kIconShip = 14;
constexpr size_t kIconTreasure = 16;
constexpr size_t kIconFirstCargo = 22;
constexpr size_t kIconCross = 56;
constexpr size_t kIconBell = 62;
constexpr size_t kIconForbidden = 64;
constexpr size_t kIconHouse = 67;
constexpr size_t kIconColonist = 100;
constexpr size_t kIconConvert = 109;
constexpr size_t kIconCrate = 122;
constexpr size_t kIconCrown = 124;

constexpr int kColonyViewConstruction = 2;

size_t cargoIcon(Colonize::CargoType cargo) {
    return kIconFirstCargo + static_cast<size_t>(cargo);
}

size_t cargoIconByName(const Colonize::GameData& gameData, const std::string& name) {
    const auto& cargos = gameData.getCargos();
    for (size_t i = 0; i < cargos.size() && i < 16; ++i) {
        if (cargos[i].name == name) {
            return kIconFirstCargo + i;
        }
    }
    return kIconCrate;
}

size_t shortageIcon(const std::string& dialogName) {
    if (dialogName == "CANESUGAR") return cargoIcon(Colonize::CargoType::Sugar);
    if (dialogName == "TOBACCO") return cargoIcon(Colonize::CargoType::Tobacco);
    if (dialogName == "COTTON") return cargoIcon(Colonize::CargoType::Cotton);
    if (dialogName == "FURS") return cargoIcon(Colonize::CargoType::Furs);
    if (dialogName == "LUMBER") return cargoIcon(Colonize::CargoType::Lumber);
    if (dialogName == "ORE") return cargoIcon(Colonize::CargoType::Ore);
    return cargoIcon(Colonize::CargoType::Tools);
}

struct Appearance {
    size_t icon;
    bool isWarning;
};

Appearance appearanceOf(const TurnAlert& alert, const Colonize::GameData& gameData) {
    switch (alert.kind) {
        case TurnAlertKind::BuildingCompleted: return {kIconHouse, false};
        case TurnAlertKind::NewColonistBorn: return {kIconColonist, false};
        case TurnAlertKind::ColonistEducated: return {kIconColonist, false};
        case TurnAlertKind::ColonyStarvation:
        case TurnAlertKind::FoodDepleting: return {cargoIcon(Colonize::CargoType::Food), true};
        case TurnAlertKind::WarehouseExceeded: return {cargoIconByName(gameData, alert.placeholderString1), true};
        case TurnAlertKind::CargoReady: return {cargoIconByName(gameData, alert.placeholderString1), false};
        case TurnAlertKind::PioneerClearedForest: return {cargoIcon(Colonize::CargoType::Lumber), false};
        case TurnAlertKind::SonsOfLibertyChange:
            return (alert.dialogName == "SONSUP") ? Appearance{kIconBell, false} : Appearance{kIconCrown, true};
        case TurnAlertKind::ToryInefficient: return {kIconCrown, true};
        case TurnAlertKind::ToryEfficient: return {kIconBell, false};
        case TurnAlertKind::NeedTools: return {cargoIcon(Colonize::CargoType::Tools), true};
        case TurnAlertKind::AlreadyHave: return {kIconHouse, true};
        case TurnAlertKind::NoMoreWagons: return {kIconWagon, true};
        case TurnAlertKind::TooManyUnits: return {kIconForbidden, true};
        case TurnAlertKind::MineDepleted: return {cargoIcon(Colonize::CargoType::Ore), true};
        case TurnAlertKind::RawMaterialShortage: return {shortageIcon(alert.dialogName), true};
        case TurnAlertKind::TradeRouteLoop: return {kIconWagon, true};
        case TurnAlertKind::TradeRouteEuropeBlocked: return {kIconShip, true};
        case TurnAlertKind::NewImmigrant: return {kIconCross, false};
        case TurnAlertKind::ConvertsLostFaith: return {kIconConvert, true};
        default: return {kIconCrate, false};
    }
}

/** The text of a dialog on one line. */
std::string plainDialogText(const DialogManager& dialogs, const TurnAlert& alert) {
    const std::string shortName = "REPORT_" + alert.dialogName;
    const auto dialog = dialogs.createDialog(dialogs.hasDialog(shortName) ? shortName : alert.dialogName);
    if (!dialog) {
        return alert.message;
    }
    TurnReportBuilder::applyPlaceholders(*dialog, alert);
    std::string text;
    for (const auto& line : dialog->getProcessedLines()) {
        const std::string part = line.getPlainText();
        if (!part.empty() && !text.empty()) {
            text += ' ';
        }
        text += part;
    }
    return text;
}

} // namespace

bool TurnReportBuilder::isRoutineNews(TurnAlertKind kind) {
    switch (kind) {
        case TurnAlertKind::BuildingCompleted:
        case TurnAlertKind::NewColonistBorn:
        case TurnAlertKind::ColonyStarvation:
        case TurnAlertKind::FoodDepleting:
        case TurnAlertKind::WarehouseExceeded:
        case TurnAlertKind::PioneerClearedForest:
        case TurnAlertKind::ToryInefficient:
        case TurnAlertKind::ToryEfficient:
        case TurnAlertKind::ColonistEducated:
        case TurnAlertKind::NeedTools:
        case TurnAlertKind::AlreadyHave:
        case TurnAlertKind::ConvertsLostFaith:
        case TurnAlertKind::CargoReady:
        case TurnAlertKind::NoMoreWagons:
        case TurnAlertKind::TradeRouteLoop:
        case TurnAlertKind::TradeRouteEuropeBlocked:
        case TurnAlertKind::TooManyUnits:
        case TurnAlertKind::MineDepleted:
        case TurnAlertKind::NewImmigrant:
        case TurnAlertKind::SonsOfLibertyChange:
        case TurnAlertKind::RawMaterialShortage:
            return true;
        default:
            return false;
    }
}

void TurnReportBuilder::applyPlaceholders(Dialog& dialog, const TurnAlert& alert) {
    const auto setText = [&](const char* placeholder, const std::string& value) {
        if (!value.empty()) {
            dialog.setPlaceholder(placeholder, value);
        }
    };
    setText("%STRING0", alert.placeholderString0);
    setText("%STRING1", alert.placeholderString1);
    setText("%STRING2", alert.placeholderString2);
    setText("%STRING3", alert.placeholderString3);
    setText("%STRING4", alert.placeholderString4);
    setText("%COUNTRY", alert.extraString0);

    const uint32_t numbers[] = {alert.placeholderNumber0, alert.placeholderNumber1, alert.placeholderNumber2};
    for (size_t i = 0; i < 3; ++i) {
        const std::string name = "%NUMBER" + std::to_string(i);
        const std::string value = std::to_string(numbers[i]);
        dialog.setPlaceholder(name + "%%", value + "%");
        dialog.setPlaceholder(name + "%", value + "%");
        dialog.setPlaceholder(name + "$", value);
        dialog.setPlaceholder(name, value);
    }
}

TurnReport TurnReportBuilder::build(const GameState& state, const Colonize::GameData& gameData,
                                    const DialogManager& dialogs, const std::vector<TurnAlert>& news,
                                    const std::vector<std::string>& saleMessages) {
    TurnReport report;
    report.year = state.getYear();
    report.isAutumn = state.isAutumn();
    const int human = state.getHumanPlayerIndex();
    if (human >= 0) {
        report.gold = state.getGold(state.getHumanNation());
        report.taxPercent = state.getTaxRate(state.getHumanNation());
    }

    for (const auto& alert : news) {
        TurnReportEntry entry;
        entry.text = plainDialogText(dialogs, alert);
        if (entry.text.empty()) {
            continue;
        }
        const Appearance appearance = appearanceOf(alert, gameData);
        entry.iconSprite = appearance.icon;
        entry.isWarning = appearance.isWarning;
        entry.tileX = alert.tileX;
        entry.tileY = alert.tileY;
        if (alert.colonyIndex >= 0) {
            entry.target = TurnReportEntry::Target::Colony;
            entry.colonyIndex = alert.colonyIndex;
            entry.place = alert.placeholderString0;
            if (entry.place.empty()) { // The unit limit is reported without the colony's name
                if (const auto* colony = state.getColony(alert.colonyIndex)) {
                    entry.place = colony->name;
                }
            }
            if (alert.kind == TurnAlertKind::BuildingCompleted || alert.kind == TurnAlertKind::NeedTools ||
                alert.kind == TurnAlertKind::AlreadyHave || alert.kind == TurnAlertKind::NoMoreWagons) {
                entry.colonyView = kColonyViewConstruction;
            }
            if (alert.kind == TurnAlertKind::NewColonistBorn) {
                entry.unitIndex = alert.targetUnitIndex;
            }
        } else if (alert.kind == TurnAlertKind::NewImmigrant) {
            entry.target = TurnReportEntry::Target::Europe;
            entry.place = alert.placeholderString0;
        } else if (alert.tileX >= 0 && alert.tileY >= 0) {
            entry.target = TurnReportEntry::Target::Map;
        }
        report.entries.push_back(std::move(entry));
    }

    const auto& colonies = state.getColonies();
    for (const auto& message : saleMessages) {
        TurnReportEntry entry;
        entry.text = message;
        entry.iconSprite = kIconTreasure;
        for (size_t i = 0; i < colonies.size(); ++i) {
            const std::string name = colonies[i].name;
            if (static_cast<int>(colonies[i].nation) == human && !name.empty() && name.size() > entry.place.size() &&
                message.compare(0, name.size() + 1, name + " ") == 0) {
                entry.place = name;
                entry.colonyIndex = static_cast<int>(i);
                entry.target = TurnReportEntry::Target::Colony;
            }
        }
        if (entry.colonyIndex >= 0) {
            entry.text.erase(0, entry.place.size() + 1);
            entry.text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(entry.text[0])));
        }
        report.entries.push_back(std::move(entry));
    }

    // Colonies in the order of the colony list, then the rest.
    const auto rank = [](const TurnReportEntry& entry) {
        switch (entry.target) {
            case TurnReportEntry::Target::Colony: return entry.colonyIndex;
            case TurnReportEntry::Target::Europe: return 1000;
            default: return 1001;
        }
    };
    std::stable_sort(report.entries.begin(), report.entries.end(),
                     [&](const TurnReportEntry& a, const TurnReportEntry& b) {
                         if (rank(a) != rank(b)) {
                             return rank(a) < rank(b);
                         }
                         return a.isWarning && !b.isWarning;
                     });
    return report;
}

int TurnReportBuilder::findColony(const GameState& state, const TurnReportEntry& entry) {
    const int human = state.getHumanPlayerIndex();
    const auto matches = [&](const Colonize::ColonyData* colony) {
        return colony && static_cast<int>(colony->nation) == human && entry.place == colony->name;
    };
    if (entry.target != TurnReportEntry::Target::Colony) {
        return -1;
    }
    if (matches(state.getColony(entry.colonyIndex))) {
        return entry.colonyIndex;
    }
    const auto& colonies = state.getColonies();
    for (size_t i = 0; i < colonies.size(); ++i) {
        if (matches(&colonies[i])) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace Viceroy
