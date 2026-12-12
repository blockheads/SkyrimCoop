#pragma once
#include <movement/MovementTypes.h>

namespace Coop
{
struct MovementPort
{
    virtual ~MovementPort() = default;
    [[nodiscard]] virtual std::optional<Location> ReadLocation() const = 0;
    [[nodiscard]] virtual std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const = 0;
    virtual void Place(const ActorKey& aKey, const Location& aPlace) = 0;
    virtual void Drive(const ActorKey& aKey, const Location& aTarget) = 0;
};
} // namespace Coop
