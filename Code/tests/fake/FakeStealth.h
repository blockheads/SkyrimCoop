#pragma once
#include <stealth/StealthPort.h>
#include <utility>

namespace Coop::Tests
{
struct FakeStealth final : StealthPort
{
    std::optional<Exposure> local;
    std::optional<EyeReading> eye;
    Exposures received;
    std::map<SubjectId, Detection> witnesses;
    [[nodiscard]] std::optional<Exposure> Read(ActorLife aPlayer) const override
    {
        return local && local->body == aPlayer ? local : std::nullopt;
    }
    // 40593 truncates the combat group's stealth points before subtracting.
    int Eye(bool aCombat) const
    {
        if (!eye)
            return 0;
        if (aCombat)
            return 100 - static_cast<int>(eye->Stealth);
        return eye->Level > 0 ? 100 : 0;
    }
    bool dirty{};
    bool Changed() override
    {
        return std::exchange(dirty, false);
    }
    [[nodiscard]] std::optional<Detection> Inspect(ActorLife aTarget) const override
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
