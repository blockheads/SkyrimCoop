#pragma once
#include <Values/ActorMotion.h>
#include <optional>

namespace Coop
{
// On the frame thread only. The player's MoveTo is queued, unlike a copy's.
struct PlacementPort
{
    enum class Result : uint8_t
    {
        Busy,
        Unavailable,
        Issued
    };
    virtual ~PlacementPort() = default;
    [[nodiscard]] virtual Result PlacePlayer(const Location& aTarget) = 0;
    [[nodiscard]] virtual std::optional<Location> ReadPlayerPlace() const = 0;
};
} // namespace Coop
