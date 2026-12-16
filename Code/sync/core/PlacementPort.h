#pragma once
#include <Values/ActorMotion.h>
#include <core/PlacementTypes.h>
#include <optional>

namespace Coop
{
// On the frame thread only. The player's MoveTo is queued, unlike a copy's.
struct PlacementPort
{
    using Result = PlacementResult;
    virtual ~PlacementPort() = default;
    [[nodiscard]] virtual Result PlacePlayer(const Location& aTarget) = 0;
    [[nodiscard]] virtual std::optional<Location> ReadPlayerPlace() const = 0;
};
} // namespace Coop
