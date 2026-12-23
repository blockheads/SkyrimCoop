#pragma once
#include <algorithm>
#include <combat/CombatPort.h>
#include <fake/ActorGames.h>

namespace Coop::Tests
{
struct FakeCombat final : CombatPort
{
    std::shared_ptr<CombatCallbacks> input;
    Opponents enemies;
    uint64_t tick{};
    std::map<SubjectId, Fight> local;
    std::map<SubjectId, Fight> copies;
    std::map<SubjectId, uint64_t> groups;
    unsigned groupStarts{}, groupJoins{};
    std::vector<Strike> hits;
    std::vector<ActorLife> impacts;
    std::map<SubjectId, std::pair<LifeId, CombatSide>> sides;
    std::vector<ActorLife> bars;
    std::vector<ActorLife> awards;
    std::vector<ActorLife> falls;
    std::vector<ActorLife> deadCopies;
    std::vector<ActorLife> retaliated;
    std::map<SubjectId, float> health;
    std::optional<int32_t> tolerance;
    bool invulnerable{};
    std::vector<HitReaction> reactions;
    bool missing{};
    bool busy{};
    std::map<SubjectId, uint32_t> presentations;

    void Publish(std::shared_ptr<CombatCallbacks> aInput, const CopyView& aView, std::span<const ActorSource>,
                 const Opponents& aEnemies, uint64_t aNow) override
    {
        deadCopies.clear();
        sides.clear();
        sides[aView.local.actor] = {aView.local.life, CombatSide::Here};
        for (const auto& [id, row] : aView.actors)
        {
            if (!row.binding)
                continue;
            sides[id] = {row.binding->body.life, row.record.player ? CombatSide::OtherPlayer : CombatSide::NpcCopy};
            if (!row.record.player && row.record.actor.state.dead)
                deadCopies.push_back(row.binding->body);
        }
        input = std::move(aInput);
        enemies = aEnemies;
        tick = aNow;
    }
    void Clear(const CombatCallbacks& aInput) override
    {
        if (&aInput == input.get())
        {
            input.reset();
            sides.clear();
            copies.clear();
            enemies.clear();
            groups.clear();
        }
    }
    void BodyImpact(FakeCopies& aActors, ActorLife aTarget, float aDamage)
    {
        REQUIRE(input);
        const auto& [life, side] = sides.at(aTarget.actor);
        REQUIRE(life == aTarget.life);
        const auto route = CombatCallbacks::Route(CombatSide::World, side, false);
        REQUIRE(route != HitRoute::Relay);
        if (route == HitRoute::Ignore)
            return;
        impacts.push_back(aTarget);
        auto& target = side == CombatSide::Here ? aActors.player.value().state
                                                : aActors.actors.at(aTarget.actor).state;
        target.health.current -= aDamage;
    }
    [[nodiscard]] std::optional<Fight> Observe(ActorLife aActor) const override
    {
        const auto it = local.find(aActor.actor);
        return it == local.end() ? Fight{aActor} : it->second;
    }
    ActorLife Select(ActorLife aNpc, std::span<const Candidate> aVisible)
    {
        auto& fight = local.at(aNpc.actor);
        const auto it = enemies.find(aNpc.actor);
        if (it == enemies.end() || it->second.npc != aNpc || !it->second.hostile)
            return {};
        // Native hostility lets the detection listener add a player to the group.
        for (const auto& target : aVisible)
            if (std::ranges::find(fight.enemies, target.player) == fight.enemies.end())
                fight.enemies.push_back(target.player);
        // 47195: a detected target, else whichever of the group's others it saw last, dead or not.
        const auto seen = std::ranges::find_if(aVisible, [](const Candidate& aPlayer) {
            return !aPlayer.lost && aPlayer.detection > 0 && aPlayer.stealth <= 0;
        });
        const auto pick = seen != aVisible.end() ? seen->player : fight.enemies.empty() ? ActorLife{} : fight.enemies.front();
        const auto target = CombatCallbacks::Select(it->second, fight.target, pick, aVisible, tick);
        fight.target = target;
        if (target == ActorLife{})
            fight = {aNpc}; // No target ends the fight (33234, 38566).
        return target;
    }
    bool Present(PlayerId aOwner, const Fight& aFight) override
    {
        ++presentations[aFight.body.actor];
        if (busy)
            return false;
        const auto id = aFight.body.actor;
        if (!aFight.group)
            groups.erase(id);
        else
        {
            const auto key = (static_cast<uint64_t>(aOwner) << 32) | *aFight.group;
            const bool shared = std::ranges::any_of(groups, [&](const auto& entry) {
                return entry.first != id && entry.second == key;
            });
            if (!groups.contains(id) || groups.at(id) != key)
            {
                const auto action = CombatCallbacks::Group(key, 0, false, shared, !aFight.enemies.empty(), aFight.state);
                groupStarts += action == GroupStep::Start;
                groupJoins += action == GroupStep::Join;
                if (action != GroupStep::Keep)
                    groups[id] = key;
            }
        }
        copies[id] = aFight;
        return true;
    }
    [[nodiscard]] std::optional<int32_t> Tolerance(const Strike&) const override
    {
        return tolerance;
    }
    HitResult Apply(const Strike& aHit, HitReaction aReaction) override
    {
        if (missing)
            return HitResult::Unavailable;
        if (invulnerable)
            return HitResult::Refused;
        reactions.push_back(aReaction);
        hits.push_back(aHit);
        if (aReaction != HitReaction::None)
            retaliated.push_back(aHit.attacker);
        health.try_emplace(aHit.victim.actor, 180.f).first->second -= aHit.damage;
        if (aHit.victim == guard)
            input->LostHealth(guard, aHit.attacker, aHit.damage);
        return HitResult::Applied;
    }
    bool Fall(const ActorKey& aCopy, std::optional<ActorLife>) override
    {
        if (missing)
            return false;
        falls.push_back(aCopy.body);
        return true;
    }
    [[nodiscard]] bool CanFinish(ActorLife aVictim) const
    {
        return CombatCallbacks::PlayerFinisher(CombatSide::World, CombatSide::NpcCopy,
                                               std::ranges::find(deadCopies, aVictim) != deadCopies.end());
    }
    bool Award(ActorLife aVictim) override
    {
        if (missing)
            return false;
        awards.push_back(aVictim);
        return true;
    }
    void ShowHealth(ActorLife aActor) override
    {
        bars.push_back(aActor);
    }
    [[nodiscard]] bool Dot(ActorLife aEnemy, ActorLife aPlayer) const
    {
        const auto& group = copies.at(aEnemy.actor).enemies;
        return std::ranges::find(group, aPlayer) != group.end();
    }
};
} // namespace Coop::Tests
