#include <PlayerCharacter.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Profile.h>
#include <adapters/World/Loaded.h>

namespace Coop::Native
{
std::filesystem::path SaveDirectory()
{
    const auto path = BGSSaveLoadManager::SaveFilePath("SkyrimCoop");
    if (!path.is_absolute() || path.filename() != "SkyrimCoop.ess")
        return {};
    return path.parent_path();
}

std::filesystem::path ProfileDirectory()
{
    const auto saves = SaveDirectory();
    if (saves.empty())
        return {};
    return saves.parent_path() / "SkyrimCoop" / "characters";
}

std::optional<bool> PlayerAlive()
{
    const auto* game = BGSSaveLoadGame::Get();
    if (!game || game->IsSavingOrLoading() || Creation::Loading() || Creation::MainMenu() || !InWorld())
        return {};
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return {};
    return !player->IsDead();
}
} // namespace Coop::Native
