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

struct GameMismatch
{
    enum class Kind : uint8_t
    {
        WrongBuild,
        WrongGame,
        ModsDiffer
    };
    Kind kind{};
    std::string message;
    std::vector<std::string> details;
};

// The host's installation is authoritative. A refusal owns its text after either input goes away.
[[nodiscard]] std::optional<GameMismatch> CompareGames(const GameInstall& aHost, const GameInstall& aGuest);
[[nodiscard]] std::string DescribeMismatch(const GameMismatch& aMismatch);
} // namespace Coop
