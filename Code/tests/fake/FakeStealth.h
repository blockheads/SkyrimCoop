#pragma once
#include <stealth/StealthPort.h>

namespace Coop::Tests
{
struct FakeStealth final : StealthPort
{
    std::optional<Exposure> local;
    std::optional<EyeReading> eye;
    Exposures received;
    std::map<SubjectId, Detection> witnesses;
    std::optional<Exposure> Read(ActorLife aPlayer) const override
    {
        return local && local->body == aPlayer ? local : std::nullopt;
    }
    std::optional<Detection> Inspect(ActorLife aTarget) const override
    {
        const auto it = witnesses.find(aTarget.actor);
        if (it == witnesses.end())
            return {};
        return it->second;
    }
    void Publish(const StealthCallbacks&, ActorLife, bool, const std::optional<EyeReading>& aEye,
                 const Exposures& aPlayers) override
    {
        eye = aEye;
        received = aPlayers;
    }
    void Clear(const StealthCallbacks&) override
    {
        eye.reset();
        received.clear();
    }
};
} // namespace Coop::Tests
