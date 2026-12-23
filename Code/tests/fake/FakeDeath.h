#pragma once
#include <death/DeathPort.h>
#include <death/rules/CriticalStage.h>
#include <death/rules/Equipment.h>
#include <death/rules/Life.h>
#include <fake/FakeDeathEvents.h>
#include <fake/FakeTravel.h>
#include <functional>

namespace Coop::Tests
{
struct FakeDeath final : DeathPort
{
    FakeCopies& copies;
    FakeTravel& travel;
    FakeDeath(FakeCopies& aCopies, FakeTravel& aTravel) : copies(aCopies), travel(aTravel)
    {
        copies.hasDeathPort = true;
    }
    DeathObservation observation;
    bool unavailable{}, reloadHeld{}, inHead{}, ragdoll{}, refuseRemoval{}, hidden{};
    uint32_t enabled{0xff};
    unsigned revives{}, removals{}, deaths{}, quiet{}, watches{};
    std::optional<ActorKey> watching;
    std::map<SubjectId, Destination> positions;
    std::optional<Destination> stood;
    std::vector<uint32_t> timed, abilities;

    std::map<SubjectId, std::vector<uint32_t>> summons;

    bool firstPerson{}, thirdHidden{}, firstHidden{true};
    void Camera(bool aFirst, bool aAsh)
    {
        // 40476 chooses the roots, then the show callback can hide the dead body again.
        firstPerson = aFirst;
        firstHidden = !aFirst;
        thirdHidden = aFirst || CriticalStage::KeepsBodyHidden(aAsh, observation.stage == LifeStage::Dead);
    }
    void HideBody(bool aHidden) override
    {
        hidden = aHidden;
        Camera(firstPerson, aHidden);
        if (!aHidden && copies.player && copies.player->state.alpha == 0.f)
            copies.player->state.alpha = 1.f;
    }
    [[nodiscard]] bool Commands(const ActorKey& aKey) const override
    {
        const auto it = copies.actors.find(aKey.body.actor);
        return it != copies.actors.end() && it->second.key == aKey && summons.contains(aKey.body.actor);
    }
    void ReturnCaster(const ActorKey& aKey, ActorLife aNext) override
    {
        if (!Commands(aKey))
            return;
        auto& actor = copies.actors.at(aKey.body.actor);
        actor.key.body = aNext;
        actor.key.registration = ++copies.registration;
        copies.spawned.at(actor.key.form) = actor.key.registration;
        actor.state.dead = false;
    }
    std::vector<ActorLife> dismissed;
    std::function<void(ActorLife)> onDismiss;
    void Dismiss(const ActorKey* apCopy) override
    {
        if (apCopy)
        {
            const auto it = copies.actors.find(apCopy->body.actor);
            if (it != copies.actors.end() && it->second.key == *apCopy)
            {
                dismissed.push_back(apCopy->body);
                summons.erase(apCopy->body.actor);
                if (onDismiss)
                    onDismiss(apCopy->body);
            }
        }
        else if (copies.player)
            summons.erase(copies.player->body.actor);
    }
    // Actor::killerHandle: KillImpl 37896 records it.
    ActorLife recordedKiller{};
    // 38614 runs on both halves of a kill move, also on the player who made it.
    void EndKillMove()
    {
        if (recordedKiller != ActorLife{})
            Die(recordedKiller);
    }
    void Die(ActorLife aKiller = {}, LifeStage aStage = LifeStage::Dead)
    {
        recordedKiller = aKiller;
        observation.stage = aStage;
        observation.killer = aKiller;
        ragdoll = true;
        rest = travel.Here();
        if (copies.player)
        {
            copies.player->state.dead = true;
            copies.player->state.health.current = 0;
            // KillImpl 37896 empties every magic slot and the voice (38768, 38770, 38902, 38904).
            if (auto& hands = copies.player->hands; !KeepHands(true, true))
                hands.leftSpell = hands.rightSpell = hands.voice = 0;
        }
    }
    void HoldReload(bool aHold) override
    {
        reloadHeld = aHold;
    }
    [[nodiscard]] std::optional<DeathObservation> Observe() const override
    {
        return unavailable ? std::nullopt : std::optional{observation};
    }
    [[nodiscard]] uint32_t DeathControls() const override
    {
        return 0x1f;
    }
    [[nodiscard]] uint32_t MovementControl() const override
    {
        return 1;
    }
    [[nodiscard]] uint32_t EnabledControls() const override
    {
        return enabled;
    }
    void Toggle(uint32_t aFlags, bool aEnable) override
    {
        if (aEnable)
            enabled |= aFlags;
        else
            enabled &= ~aFlags;
    }
    std::optional<Destination> Position(const ActorKey* apCopy) const override
    {
        if (!apCopy)
            return travel.Here();
        const auto it = positions.find(apCopy->body.actor);
        return it == positions.end() ? std::nullopt : std::optional{it->second};
    }
    bool Watch(const ActorKey& aTarget) override
    {
        const auto it = copies.actors.find(aTarget.body.actor);
        if (it == copies.actors.end() || it->second.key != aTarget || it->second.state.dead)
            return false;
        ++watches;
        watching = aTarget;
        return true;
    }
    void ClearWatch(bool) override
    {
        watching.reset();
    }
    void KeepOutside() override
    {
        inHead = false;
    }
    bool RestoreDeath() override
    {
        Die();
        return true;
    }
    bool Revive() override
    {
        ++revives;
        stood = travel.Here();
        if (StartsLife(std::exchange(observation.stage, LifeStage::Alive) == LifeStage::Dead, false))
            recordedKiller = {};
        timed.clear();
        if (copies.player)
        {
            copies.player->state.dead = false;
            copies.player->state.health.current = copies.player->state.health.permanent;
        }
        return true;
    }
    bool RemoveRagdoll() override
    {
        if (refuseRemoval)
            return false;
        ++removals;
        queuedRemoval = true;
        return true;
    }
    bool queuedRemoval{};
    void Step(bool aListed)
    {
        // A listed body is driven once more before the queued remove-from-world task.
        if (aListed)
            ragdoll = true;
        if (queuedRemoval)
        {
            ragdoll = false;
            queuedRemoval = false;
        }
        // 37996: each animation step puts a dead actor's reference back on its ragdoll's root, in that ragdoll's
        // cell. A load into another cell builds the ragdoll anew where the actor arrives.
        const auto here = travel.Here();
        if (observation.stage == LifeStage::Alive || !ragdoll || !here || !rest)
            return;
        if (here->space == rest->space && here->place.cell == rest->place.cell)
            travel.Stand(*rest);
        else
            rest = here;
    }
    std::optional<Destination> rest;
    FakeDeathEvents events;
    bool refuseKill{};
    bool ShowDeath(const ActorKey& aCopy, bool aLive) override
    {
        const auto it = copies.actors.find(aCopy.body.actor);
        if (it == copies.actors.end() || it->second.key != aCopy)
            return false;
        if (aLive && refuseKill)
            return false;
        ++(aLive ? deaths : quiet);
        if (aLive)
        {
            events.Begin();
            events.Rest(true, false);
        }
        it->second.state.raised = false;
        it->second.state.dead = true;
        return true;
    }
};
} // namespace Coop::Tests
