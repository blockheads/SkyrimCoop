#pragma once
#include <functional>
#include <magic/MagicPort.h>

namespace Coop::Tests
{
struct FakeMagic final : MagicPort
{
    std::shared_ptr<MagicCallbacks> input;
    SpellBook local, known, shown;
    std::vector<HandCast> casts, stops;
    std::map<SpellHand, HandCast> channels;
    std::vector<SpellFlight> launches;
    std::vector<SpellLanding> attempts, applied;
    std::vector<EffectBurst> bursts;
    std::vector<ActorLife> dismissed;
    std::function<void(const SpellLanding&)> onApply;
    std::function<void(ActorLife)> onDismiss;
    SpellResult outcome{SpellResult::Applied};
    bool waiting{};
    void Publish(std::shared_ptr<MagicCallbacks> aInput, WorldId, bool,
                 std::shared_ptr<const SpellBook> aCopies) override
    {
        input = std::move(aInput);
        known = *aCopies;
    }
    void Clear(const MagicCallbacks& aInput, bool) override
    {
        if (input.get() == &aInput)
            input.reset();
    }
    void Set(AuraState aState)
    {
        input->Changed(aState.body);
        local[aState.body.actor] = std::move(aState);
    }
    std::optional<AuraState> Observe(ActorLife aBody) const override
    {
        const auto it = local.find(aBody.actor);
        return it != local.end() && it->second.body == aBody ? it->second : AuraState{aBody};
    }
    SpellResult Cast(const HandCast& aCast) override
    {
        if (waiting)
            return SpellResult::Missing;
        casts.push_back(aCast);
        if (aCast.channel)
            channels[{aCast.caster.actor, aCast.hand}] = aCast;
        return SpellResult::Applied;
    }
    bool Casting(const HandCast& aCast) const override
    {
        const auto it = channels.find({aCast.caster.actor, aCast.hand});
        return it != channels.end() && it->second == aCast;
    }
    void Stop(const HandCast& aCast) override
    {
        if (!Casting(aCast))
            return;
        stops.push_back(aCast);
        channels.erase({aCast.caster.actor, aCast.hand});
    }
    SpellResult Launch(const SpellFlight& aShot) override
    {
        launches.push_back(aShot);
        return SpellResult::Applied;
    }
    SpellResult Apply(const SpellLanding& aEffect) override
    {
        attempts.push_back(aEffect);
        if (outcome == SpellResult::Applied || outcome == SpellResult::Attacked)
        {
            applied.push_back(aEffect);
            if (onApply)
                onApply(aEffect);
        }
        return outcome;
    }
    SpellResult Flash(const EffectBurst& aFlash) override
    {
        bursts.push_back(aFlash);
        return SpellResult::Applied;
    }
    bool Present(const AuraState& aState, std::span<const uint32_t>) override
    {
        if (waiting)
            return false;
        shown[aState.body.actor] = aState;
        return true;
    }
    void Dismiss(ActorLife aCaster) override
    {
        dismissed.push_back(aCaster);
        if (onDismiss)
            onDismiss(aCaster);
    }
};
} // namespace Coop::Tests
