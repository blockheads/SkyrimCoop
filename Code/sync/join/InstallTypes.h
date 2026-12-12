#pragma once
#include <Values/GameVersions.h>
#include <Values/Mods.h>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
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
};
} // namespace Coop
