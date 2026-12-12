#pragma once
#include <join/InstallTypes.h>
#include <optional>

namespace Coop
{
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
