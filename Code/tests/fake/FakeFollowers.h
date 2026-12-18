#pragma once
#include <algorithm>
#include <followers/FollowerPort.h>
#include <set>

namespace Coop::Tests
{
struct FakeFollowers final : FollowerPort
{
    CompanionScene scene;
    FollowTargets targets;
    std::map<SubjectId, ActorLife> tracked;
    std::vector<std::pair<CompanionRef, uint32_t>> activated;
    std::vector<uint32_t> restarts;
    std::vector<std::pair<uint32_t, Destination>> moved;
    std::map<PlayerId, Destination> places;
    std::set<PlayerId> unavailable, sneaking;
    bool loaded{true};
    mutable unsigned reads{};

    Companion& Add(uint32_t aForm, ActorLife aBody, uint32_t aBase = 0x41)
    {
        auto& member = scene.actors[aForm];
        member.ref = {aForm, aBase, aForm + 1};
        member.body = aBody;
        // PlayerFollowerPackage 5C84B is a procedure package (type 18): only its observed start proves it.
        member.active = member.teammate = true;
        member.package = 0x5c84b;
        return member;
    }
    Companion& Horse(uint32_t aForm, ActorLife aBody)
    {
        auto& horse = Add(aForm, aBody);
        horse.teammate = false;
        horse.mount = horse.owned = true;
        return horse;
    }
    void Locate(Leader& aPlayer, bool aLocal) const override
    {
        if (!unavailable.contains(aPlayer.player))
            aPlayer.handle = aLocal ? 14 : static_cast<uint32_t>(aPlayer.player);
        if (const auto it = places.find(aPlayer.player); it != places.end())
            aPlayer.place = it->second;
        aPlayer.sneaking = sneaking.contains(aPlayer.player);
    }
    CompanionScene Read(std::span<const ActorSource> aSources, std::span<const uint32_t> aWatch) const override
    {
        ++reads;
        CompanionScene result;
        result.lastHorse = scene.lastHorse;
        for (const auto& [form, actor] : scene.actors)
        {
            if (form != scene.lastHorse && std::ranges::find(aWatch, form) == aWatch.end())
                continue;
            const auto source = std::ranges::find(aSources, form, &ActorSource::form);
            if (source == aSources.end())
                result.actors[form] = actor;
            else if (source->handle == actor.ref.handle)
            {
                result.actors[form] = actor;
                result.actors[form].body = source->body;
            }
        }
        return result;
    }
    void Activate(const CompanionRef& aTarget, uint32_t aPlayer) override
    {
        // Skyrim may refuse or run the script later. A press alone never fills an alias.
        activated.emplace_back(aTarget, aPlayer);
    }
    void Track(ActorLife aBody, bool aMember) override
    {
        if (aMember)
            tracked[aBody.actor] = aBody;
        else
            tracked.erase(aBody.actor);
    }
    void Publish(const FollowTargets& aTargets) override
    {
        targets = aTargets;
    }
    void Restart(const CompanionRef& aFollower) override
    {
        auto& actor = scene.actors.at(aFollower.form);
        restarts.push_back(aFollower.form);
        actor.target = targets.contains(aFollower.form) ? targets.at(aFollower.form).leader : 14;
    }
    std::set<uint32_t> held;
    void Hold(const CompanionRef& aHorse, bool aHeld) override
    {
        if (aHeld)
            held.insert(aHorse.form);
        else
            held.erase(aHorse.form);
    }
    // A created reference goes with its cell, unless an owner in ExtraPromotedRef holds it (15330).
    void UnloadCell()
    {
        std::erase_if(scene.actors, [&](const auto& aRow) { return !held.contains(aRow.first); });
    }
    std::map<uint32_t, bool> missed;
    void Missed(ActionId, const CompanionRef& aActor, bool aReplaced) override
    {
        missed[aActor.form] = aReplaced;
    }
    bool Bring(const CompanionRef& aActor, const Destination& aArrival) override
    {
        if (!loaded)
            return false;
        moved.emplace_back(aActor.form, aArrival);
        scene.actors.at(aActor.form).place = aArrival;
        return true;
    }
};
} // namespace Coop::Tests
