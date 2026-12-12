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
    std::vector<ActorLife> retaliated;
    std::map<SubjectId, float> health;
    std::optional<int32_t> tolerance;
    bool invulnerable{};
    std::vector<HitReaction> reactions;
    bool missing{};
    bool busy{};
    std::map<SubjectId, uint32_t> presentations;

    void Publish(std::shared_ptr<CombatCallbacks> aInput, const CopyView&, std::span<const ActorSource>,
                 const Opponents& aEnemies, uint64_t aNow) override
    {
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

struct Fighter
{
    PlayerId id;
    ActorLife body;
    FakeInventory bag;
    FakeCopies actors;
    FakeCombat native;
    Game game;
    Fighter(PlayerId aPlayer, ActorLife aBody)
        : id(aPlayer), body(aBody), game(world, id, ana, body, {.inventory = bag, .copies = &actors, .combat = &native})
    {
    }
    void StrikeAt(ActorLife aVictim, float aDamage, float aStagger = 0)
    {
        REQUIRE(native.input);
        native.input->Landed({body, aVictim, aDamage, aStagger});
    }
};

struct FightGames
{
    Fighter home{ana, first}, guest{ben, second}, other{cy, third};
    Game& host = home.game;
    std::vector<Fighter*> guests{&guest};
    uint64_t now{1000};
    FightGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        host.Actors().Report(Dressed(first));
        host.Actors().Report(Dressed(guard));
        guest.game.Actors().Report(Dressed(second));
        Frames(14);
    }
    void JoinThird()
    {
        REQUIRE(host.Join(cy, {third}));
        guests.push_back(&other);
        other.game.Actors().Report(Dressed(third));
        Frames(14);
    }
    void Frames(int aCount = 5)
    {
        for (int i = 0; i < aCount; ++i)
        {
            now += 50;
            for (auto* player : guests)
                for (auto& packet : player->game.Outgoing())
                    host.Bind(player->id).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                for (const auto* player : guests)
                    if (packet.destination == player->id)
                    {
                        player->game.Bind(ana).Receive(std::move(packet.bytes));
                        break;
                    }
            host.BetweenFrames();
            for (auto* player : guests)
            {
                player->game.UpdateAt(now + 5000);
                player->game.BetweenFrames();
            }
        }
    }
};
} // namespace Coop::Tests
