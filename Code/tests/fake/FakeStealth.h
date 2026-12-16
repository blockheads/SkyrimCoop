#pragma once
#include <set>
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
    [[nodiscard]] int Eye(bool aCombat) const
    {
        if (!eye)
            return 0;
        if (aCombat)
            return 100 - static_cast<int>(eye->Stealth);
        return eye->Level > 0 ? 100 : 0;
    }
    // 40593 and 26491, unmounted and out of combat. This is the input to 40488 before perks.
    float sneakUse{};
    void Sneak(float aSeconds, bool aMoving)
    {
        if (!eye || !aMoving || !eye->Seeing)
            return;
        const auto level = eye->Level > 0 ? 100 : eye->Level;
        if (level && level < 100 && level != EyeReading::kUnseen)
            sneakUse += .5f * aSeconds;
    }
    std::optional<std::set<SubjectId>> passes;
    mutable std::map<SubjectId, unsigned> scans;
    bool Changed(ActorLife aPlayer) override
    {
        return !passes || passes->erase(aPlayer.actor) != 0;
    }
    [[nodiscard]] std::optional<Detection> Inspect(ActorLife aTarget) const override
    {
        ++scans[aTarget.actor];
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
