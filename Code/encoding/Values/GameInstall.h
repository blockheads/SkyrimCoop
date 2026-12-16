#pragma once
#include <Values/GameVersions.h>
#include <Values/Mods.h>
#include <string>
#include <string_view>

namespace Coop
{
// Comparisons borrow the build and load order from a live snapshot.
struct GameInstall
{
    std::string_view build;
    GameVersions versions;
    const Mods& plugins;
};

struct LocalInstall
{
    std::string build;
    GameVersions versions;
    Mods plugins;
    [[nodiscard]] GameInstall View() const& noexcept
    {
        return {build, versions, plugins};
    }
    [[nodiscard]] GameInstall View() const&& = delete;
    template <class T> void Fields(T& a) noexcept
    {
        a(build, versions, plugins);
    }
    bool operator==(const LocalInstall&) const = default;
};
} // namespace Coop
