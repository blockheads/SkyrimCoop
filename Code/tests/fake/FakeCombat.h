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
    std::vector<Strike> hits;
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
        for (const auto& [id, row] : aView.actors)
            if (row.binding && !row.record.player && row.record.actor.state.dead)
                deadCopies.push_back(row.binding->body);
        input = std::move(aInput);
        enemies = aEnemies;
        tick = aNow;
    }
    void Clear(const CombatCallbacks& aInput) override
    {
        if (&aInput == input.get())
        {
            input.reset();
            copies.clear();
        }
    }
    [[nodiscard]] std::optional<Fight> Observe(ActorLife aActor) const override
    {
        const auto it = local.find(aActor.actor);
        return it == local.end() ? Fight{aActor} : it->second;
    }
    bool Present(PlayerId, const Fight& aFight) override
    {
        ++presentations[aFight.body.actor];
        if (busy)
            return false;
        copies[aFight.body.actor] = aFight;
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
