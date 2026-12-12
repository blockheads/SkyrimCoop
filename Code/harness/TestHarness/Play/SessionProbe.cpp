#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <TestHarness/Play/SessionProbe.h>
#include <cstdint>
#include <utility>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

Json ScanSaves(BGSSaveLoadManager& aManager)
{
    // Continue's all-character scan also populates the map used by Journal > Load > T.
    // Do not rebuild a list belonging to an open menu or an in-flight save.
    const auto* ui = UI::Get();
    if (!ui || ui->GetMenuOpen("Journal Menu") || !Coop::Runtime::Saves().Idle())
        return Failure("close the Journal and wait for saves to finish");
    ENGINE_FUNCTION(populate, 35760);
    populate(&aManager);
    auto characters = Json::array();
    for (uint32_t i = 0; i < aManager.saveGameList.length; ++i)
        if (const auto* entry = aManager.saveGameList[i])
            characters.push_back(entry->characterId);
    return {{"ok", true}, {"characters", std::move(characters)}};
}
} // namespace

std::optional<nlohmann::json> SessionProbe(std::string_view aCommand, const nlohmann::json& aRequest)
{
    if (aCommand != "scan_saves" && aCommand != "current_character")
        return {};
    if (aRequest.contains("id") || aRequest.contains("modded"))
        return Failure("load a save to change the current character");
    if (!Coop::Runtime::Ready() || Coop::Runtime::Access()->mode != Coop::SaveMode::Host)
        return Failure("expected a loaded host");
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    const auto& saves = Coop::Runtime::Saves();
    if (!manager || !game || game->IsSavingOrLoading() || saves.ChangingWorld() || saves.Transferring())
        return Failure("save manager unavailable or busy");
    if (aCommand == "scan_saves")
        return ScanSaves(*manager);
    return Json{{"ok", true},
                {"character", manager->currentCharacterId},
                {"modded", manager->currentCharacterModded != 0},
                {"game_modded", BGSSaveLoadManager::IsGameModded()}};
}
} // namespace TestHarness
