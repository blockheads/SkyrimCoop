#pragma once
#include <optional>
#include <stealth/StealthCallbacks.h>

namespace Coop
{
struct StealthPort
{
    virtual ~StealthPort() = default;
    [[nodiscard]] virtual std::optional<Exposure> Read(ActorLife aPlayer) const = 0;
    virtual bool Changed(ActorLife aPlayer) = 0;
    [[nodiscard]] virtual std::optional<Detection> Inspect(ActorLife aTarget) const = 0;
    virtual void Publish(const StealthCallbacks& aInput, ActorLife aLocal, bool aGuest,
                         const std::optional<EyeReading>& aEye, const Exposures& aPlayers) = 0;
    virtual void Clear(const StealthCallbacks& aInput) = 0;
};
} // namespace Coop
