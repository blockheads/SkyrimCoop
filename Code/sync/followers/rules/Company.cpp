#include <algorithm>
#include <followers/rules/Company.h>
#include <followers/rules/Orders.h>

namespace Coop
{
namespace
{
const auto* Find(const auto& aRows, const auto& aId)
{
    const auto it = aRows.find(aId);
    return it == aRows.end() ? nullptr : &it->second;
}

bool SameCompanion(const CompanionRef& aRemembered, const CompanionRef& aNow)
{
    return aRemembered.base == aNow.base && (!aRemembered.handle || aRemembered.handle == aNow.handle);
}
} // namespace

std::optional<uint32_t> FollowTarget::Original() const
{
    if (storyPackage)
        return {};
    return follower.handle;
}

std::optional<uint32_t> FollowTarget::Substitute(const FollowerEvent& aStart, bool aTeammate) const
{
    if (follower.handle != aStart.handle)
        return {};
    if (storyPackage ? storyPackage == aStart.package && !aTeammate : aTeammate)
        return leader;
    return {};
}

bool FollowTarget::Sneaking(uint32_t aHandle, bool aPlayer) const
{
    return Original() == aHandle ? sneaking : aPlayer;
}

CompanionMove Companion::ArrivalMove(bool aInteracting, bool aMount)
{
    if (aInteracting)
        return CompanionMove::Rider;
    return aMount ? CompanionMove::Horse : CompanionMove::Follower;
}

FollowerPressStep DecideFollowerPress(FollowerInput aInput, const Companion* apActor, std::optional<ActorLife> aTarget)
{
    if (!aInput.control)
        return FollowerPressStep::Block;
    if (!aInput.local || aInput.self || aInput.sneaking || aInput.otherPlayer)
        return FollowerPressStep::Native;
    if (!apActor)
        return FollowerPressStep::Inspect;
    if (!RequestActivation(*apActor))
        return FollowerPressStep::Native;
    if (!aTarget)
        return FollowerPressStep::Resolve;
    return *aTarget == ActorLife{} ? FollowerPressStep::Block : FollowerPressStep::Send;
}

bool BlockFollowerInventory(bool aActor, bool aOtherPlayer)
{
    return aActor && aOtherPlayer;
}

FollowerEvent AttributeOrder(FollowerEvent aEvent, FollowerOrderSource aSource)
{
    if (aSource.line)
        aEvent.cause = *aSource.line;
    else if (aSource.script)
    {
        aEvent.cause = *aSource.script;
        aEvent.world = aSource.world;
    }
    return aEvent;
}

bool ValidFollowerEvent(const FollowerEvent& aEvent, WorldId aWorld)
{
    return (aEvent.world == WorldId{} || aEvent.world == aWorld) && aEvent.form && aEvent.form != 0x14 && aEvent.handle;
}

bool KeepPreference(std::span<const Character> aSaved, CharacterId aCharacter)
{
    return std::ranges::find(aSaved, aCharacter, &Character::id) != aSaved.end();
}

std::optional<FollowMember> ObserveFollower(const Companion& aActor, const FollowMember* apOld)
{
    if (!IsFollower(aActor))
        return {};
    auto member = apOld && SameCompanion(apOld->ref, aActor.ref) ? *apOld : FollowMember{};
    member.ref = aActor.ref;
    return member;
}

std::optional<FollowerActivation> ChooseActivation(const FollowerRequest& aRequest, const CompanionScene& aScene,
                                                   std::span<const Leader> aParty, const std::set<uint32_t>& aPressed)
{
    const auto player = std::ranges::find(aParty, aRequest.sender, &Leader::player);
    if (player == aParty.end() || player->body != aRequest.press.player || !player->alive || !player->handle)
        return {};
    for (const auto& [form, actor] : aScene.actors)
        if (actor.body == aRequest.press.target && RequestActivation(actor) && !aPressed.contains(form))
            return FollowerActivation{actor.ref, player->handle, form};
    return {};
}

FollowPlan DecideFollower(const Companion* apActor, const FollowMember& aMember, std::span<const Leader> aParty,
                          PlayerId aHost, const FollowTarget* apPrevious, uint64_t aNow)
{
    FollowPlan plan;
    if (!apActor)
        return plan;
    const auto* leader = apActor->waiting ? nullptr : FollowWhom(aParty, aMember.prefers, aHost, apActor->place);
    if (apActor->body != ActorLife{})
        plan.visible = PartyFollower{apActor->body, leader ? leader->body : ActorLife{}, true, apActor->waiting};
    if (leader)
    {
        plan.target = FollowTarget{apActor->ref, leader->handle, leader->sneaking};
        const bool changed =
            !apPrevious || apPrevious->leader != leader->handle || apPrevious->follower != apActor->ref;
        plan.step = NextFollow(*apActor, aMember.package, leader->handle, changed, aMember.retry, aNow);
    }
    return plan;
}

std::optional<FollowPlan> DecidePursuit(const Companion* apActor, const Pursuit& aPursuit,
                                        std::span<const Leader> aParty, const FollowTarget* apPrevious, uint64_t aNow)
{
    if (!apActor || apActor->ref != aPursuit.ref || !StoryFollow(*apActor, aPursuit.package))
        return {};
    FollowPlan plan;
    if (const auto* leader = SeekPlayer(aParty, aPursuit.chosen, apActor->place))
    {
        const bool changed = aPursuit.chosen != leader->body || !apPrevious || apPrevious->leader != leader->handle;
        plan.chosen = leader->body;
        plan.target = FollowTarget{apActor->ref, leader->handle, false, aPursuit.package};
        plan.step = NextFollow(*apActor, aPursuit.package, leader->handle, changed, aPursuit.retry, aNow);
    }
    return plan;
}

std::optional<uint64_t> CheckFollowers(uint64_t aNow, uint64_t aCheckStory, const FollowMembers& aMembers,
                                       const StoryPursuits& aStory, std::span<const Leader> aPrevious,
                                       std::span<const Leader> aParty, std::span<const ActorSource> aOldActors,
                                       std::span<const ActorSource> aTeammates, bool aEvents, bool aPresses,
                                       bool aRides, bool aDeparture, bool aLanded)
{
    const auto due = [aNow](const auto& aRow) {
        const auto& retry = aRow.second.retry;
        return retry.remaining && retry.due <= aNow;
    };
    if (!aEvents && !aPresses && !aRides && !aDeparture && !aLanded && std::ranges::equal(aPrevious, aParty) &&
        std::ranges::equal(aOldActors, aTeammates) && std::ranges::none_of(aMembers, due) &&
        std::ranges::none_of(aStory, due) && (aStory.empty() || aNow < aCheckStory))
        return {};
    return aNow + 2000;
}

RidingHistory RememberHorses(HorsePreferences aHorses, const CompanionScene& aScene, std::span<const Leader> aParty,
                             PlayerId aHost, std::span<const RideReport> aRides)
{
    bool changed{};
    std::vector<std::pair<CharacterId, const Companion*>> mounts;
    // The native slot also covers a horse the host rode before opening the session.
    if (const auto* horse = Find(aScene.actors, aScene.lastHorse))
        for (const auto& player : aParty)
            if (player.player == aHost)
                mounts.emplace_back(player.character, horse);
    for (const auto& [driver, horse] : aRides)
    {
        const auto rider = std::ranges::find(aParty, driver, &Leader::body);
        if (rider != aParty.end() && rider->player != aHost)
            for (const auto& [form, actor] : aScene.actors)
                if (actor.body == horse)
                    mounts.emplace_back(rider->character, &actor);
    }
    for (const auto& [player, horse] : mounts)
    {
        if (!horse->mount || !horse->owned || horse->dead || horse->commanded)
            continue;
        auto& old = aHorses[player];
        changed |= old.form != horse->ref.form || old.base != horse->ref.base;
        old = horse->ref;
    }
    for (auto it = aHorses.begin(); it != aHorses.end();)
    {
        auto& ref = it->second;
        if (const auto* actor = Find(aScene.actors, ref.form))
        {
            if (actor->dead || !actor->mount || !actor->owned || !SameCompanion(ref, actor->ref))
            {
                it = aHorses.erase(it);
                changed = true;
                continue;
            }
            ref = actor->ref;
        }
        ++it;
    }
    return {std::move(aHorses), changed};
}

bool PartyDeparture(const TravelSignal& aSignal)
{
    return !aSignal.personal;
}

std::map<uint32_t, CompanionRef> CompanionsOnTrip(const TravelSignal& aSignal, const CompanionScene& aScene,
                                                  std::span<const Leader> aParty, const HorsePreferences& aHorses,
                                                  const FollowMembers& aMembers)
{
    std::map<uint32_t, CompanionRef> members;
    if (aSignal.fast)
        for (const auto& player : aParty)
            if (const auto* horse = Find(aHorses, player.character); horse && horse->handle)
                members[horse->form] = *horse;
    for (const auto& [form, member] : aMembers)
        if (const auto* actor = Find(aScene.actors, form); actor && !actor->waiting && !actor->disabled)
            members[form] = member.ref;
    return members;
}

BringStep DecideBring(const CompanionRef& aRef, const Companion* apActor, const ActorLife* apRidden,
                      const Destination& aLanded)
{
    if (!apActor)
        return BringStep::Wait;
    if (apActor->ref != aRef)
        return BringStep::Replaced;
    if ((apRidden && *apRidden == apActor->body) || !BringAlong(*apActor, apActor->mount, aLanded))
        return BringStep::Skip;
    return BringStep::Move;
}

uint64_t BringUntil(uint64_t aUntil, uint64_t aNow)
{
    return aUntil ? aUntil : aNow + 5000;
}

bool FinishBringing(bool aPending, uint64_t aUntil, uint64_t aNow)
{
    return !aPending || aNow >= aUntil;
}
} // namespace Coop
