#pragma once
#include <Values/GameVersions.h>
#include <Values/Mods.h>
#include <concepts>
#include <string>
#include <string_view>

namespace Coop
{
struct GameInstall;

namespace Native
{
struct LocalInstall
{
    std::string build;
    GameVersions versions;
    Mods plugins;

    // Only the caller of CompareGames needs the definition of GameInstall. The view borrows this snapshot.
    template <std::same_as<GameInstall> T = GameInstall> [[nodiscard]] T View() const& noexcept
    {
        return {build, versions, plugins};
    }
    template <std::same_as<GameInstall> T = GameInstall> T View() const&& = delete;
};

// Call once at plugin load with BuildCommit() and SKSE's packed runtimeVersion and skseVersion.
void SetInstallInfo(std::string_view aBuild, GameVersions aVersions);
// Read on the game thread after Skyrim loads its plugins.
[[nodiscard]] LocalInstall ReadInstall();
} // namespace Native
} // namespace Coop
