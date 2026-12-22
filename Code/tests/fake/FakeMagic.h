#pragma once
#include <algorithm>
#include <array>
#include <fake/ActorGames.h>
#include <functional>
#include <magic/MagicPort.h>
#include <map>
#include <set>

namespace Coop::Tests
{
struct FakeMagic final : MagicPort
{
    std::shared_ptr<MagicCallbacks> input;
    SpellBook local, known, shown;
    std::vector<HandCast> casts, stops;
    std::map<SpellHand, HandCast> channels;
    std::vector<SpellFlight> launches;
    std::set<uint32_t> exploding;
    std::function<void(const SpellFlight&)> onLaunch;
    std::vector<SpellLanding> attempts, applied;
    std::vector<PerkRanks> ranks;
    std::map<SubjectId, PerkRanks> trained;
    std::map<SubjectId, decltype(PlayerTraining::skills)> skills;
    std::map<SubjectId, std::vector<uint32_t>> learned;
    std::vector<uint32_t> baseSpells; // the player's base's list; a copy's base has none, so it reads `learned`
    uint32_t spellWrites{};
    std::map<SubjectId, std::vector<uint32_t>> shouts;
    std::map<uint32_t, uint32_t> hitSpells; // selected spell to granting perk
    uint32_t missingPerk{}, perkWrites{}, skillWrites{};
    ActorLife player;
    std::map<uint32_t, ControlEffect> control;
    std::vector<EffectBurst> bursts;
    std::function<bool(const SpellLanding&)> conditions;
    std::function<void(const SpellLanding&)> onApply;
    SpellResult outcome{SpellResult::Applied};
    bool waiting{};
    bool guest{};
    [[nodiscard]] SpellSide Side(ActorLife aBody) const
    {
        if (aBody == player)
            return SpellSide::Player;
        if (std::ranges::contains(std::array{first, second, third}, aBody))
            return SpellSide::OtherPlayer;
        return guest ? SpellSide::NpcCopy : SpellSide::Npc;
    }
    void Publish(std::shared_ptr<MagicCallbacks> aInput, WorldId, bool aGuest,
                 std::shared_ptr<const SpellBook> aCopies) override
    {
        guest = aGuest;
        input = std::move(aInput);
        known = *aCopies;
    }
    void Clear(const MagicCallbacks& aInput, bool) override
    {
        if (input.get() == &aInput)
        {
            input.reset();
            trained.clear();
            learned.clear();
            skills.clear();
        shouts.clear();
        }
    }
    void Set(AuraState aState)
    {
        input->Changed(aState.body);
        local[aState.body.actor] = std::move(aState);
    }
    [[nodiscard]] std::optional<AuraState> Observe(ActorLife aBody) const override
    {
        const auto it = local.find(aBody.actor);
        return it != local.end() && it->second.body == aBody ? it->second : AuraState{aBody};
    }
    [[nodiscard]] std::vector<uint32_t> BaseSpells() const override
    {
        return baseSpells;
    }
    [[nodiscard]] bool Trained(ActorLife aBody) const override
    {
        return trained.contains(aBody.actor);
    }
    std::optional<uint32_t> Train(ActorLife aBody, const PlayerTraining& aTraining, TrainingChanges aChanges) override
    {
        if (waiting)
            return {};
        if (aChanges.skills)
        {
            skills[aBody.actor] = aTraining.skills;
            ++skillWrites;
        }
        if (aChanges.spells)
        {
            learned[aBody.actor] = aTraining.spells;
            ++spellWrites;
        }
        if (aChanges.shouts)
            shouts[aBody.actor] = aTraining.shouts;
        if (!aChanges.perks)
            return 0;
        ++perkWrites;
        auto& installed = trained[aBody.actor];
        installed = aTraining.perks;
        return static_cast<uint32_t>(installed.erase(missingPerk));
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
    [[nodiscard]] bool Casting(const HandCast& aCast) const override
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
        if (!MagicCallbacks::CanLaunch(aShot, false, exploding.contains(aShot.projectile)))
            return SpellResult::Refused;
        launches.push_back(aShot);
        if (onLaunch)
            onLaunch(aShot);
        return SpellResult::Applied;
    }
    std::vector<HealUse> practice;
    void Practice(const HealUse& aUse) override
    {
        practice.push_back(aUse);
    }
    SpellResult Apply(const SpellLanding& aEffect) override
    {
        attempts.push_back(aEffect);
        const auto from = aEffect.object ? SpellSide::World : Side(aEffect.caster), target = Side(aEffect.target);
        if (!MagicCallbacks::MayLand({.from = from, .to = target, .same = aEffect.caster == aEffect.target,
                                      .guest = guest, .kind = aEffect.kind}, aEffect.crafted.has_value()))
            return SpellResult::Refused;
        if (const auto it = control.find(aEffect.effect); it != control.end() &&
            !MagicCallbacks::CanInfluence(from, target, it->second))
            return SpellResult::Refused;
        const auto caster = trained.find(aEffect.caster.actor);
        if (aEffect.kind == LandingKind::HitSpell &&
            (caster == trained.end() || !hitSpells.contains(aEffect.spell) ||
             !caster->second.contains(hitSpells.at(aEffect.spell))))
            return SpellResult::Refused;
        if (conditions && !conditions(aEffect))
            return SpellResult::Refused;
        if (outcome == SpellResult::Applied || outcome == SpellResult::Attacked)
        {
            applied.push_back(aEffect);
            ranks.push_back(caster != trained.end() ? caster->second : PerkRanks{});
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
        if (!aState.training)
        {
            trained.erase(aState.body.actor);
            skills.erase(aState.body.actor);
            shouts.erase(aState.body.actor);
        }
        shown[aState.body.actor] = aState;
        return true;
    }
};
} // namespace Coop::Tests
