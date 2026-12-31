#include <AI/AIProcess.h>
#include <DynamicPersistence.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Places.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Followers/Companions.h>
#include <algorithm>
#include <spdlog/spdlog.h>
#include <utility>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kWaiting = 95;

Destination Here(const Actor& aActor)
{
    const auto* cell = aActor.GetParentCellEx();
    const auto* space = cell && !cell->IsInterior() ? cell->worldspace : nullptr;
    const auto& pos = aActor.position;
    return {space ? space->formID : 0, {SubjectId{cell ? cell->formID : 0}, pos.x, pos.y, pos.z}};
}

bool Matches(Actor* apActor, const CompanionRef& aRef)
{
    return apActor && Companions::Base(*apActor) == aRef.base && !apActor->IsDead() && !apActor->IsDisabled();
}

bool PlayerFollow(const TESPackage& aPackage, uint32_t aPlayer, uint32_t aCurrent)
{
    const auto* target = aPackage.packTarget;
    return aPackage.packType == 1 && target &&
           ((target->targetType == 0 && target->handle == aPlayer) || (target->targetType == 4 && aCurrent == aPlayer));
}
} // namespace

uint32_t Companions::Base(const Actor& aActor)
{
    const auto* npc = Cast<TESNPC>(aActor.baseForm);
    if (npc && npc->IsTemporary() && npc->GetTemplateBase())
        npc = npc->GetTemplateBase();
    return npc ? npc->formID : 0;
}

void Companions::Locate(Leader& aPlayer, bool aLocal) const
{
    const auto copy = m_actors.ResolveBody(aPlayer.body);
    auto* actor = aLocal ? PlayerCharacter::Get() : copy.Get();
    if (!actor || actor->IsDeleted() || actor->IsDisabled() || actor->IsDead())
        return;
    ENGINE_FUNCTION(sneak, 24917);
    aPlayer.handle = actor->GetHandle().handle.iBits;
    aPlayer.sneaking = sneak(actor);
    aPlayer.place = Here(*actor);
}

Companion Companions::Interaction(Actor& aActor)
{
    Companion actor;
    actor.teammate = (aActor.flags1 & Actor::kPlayerTeammate) != 0;
    actor.commanded = (aActor.flags2 & Actor::IS_COMMANDED_ACTOR) != 0;
    actor.dead = aActor.IsDead();
    actor.disabled = aActor.IsDisabled();
    actor.mount = aActor.IsMount();
    actor.ridden = aActor.GetOwnInteraction() != nullptr;
    actor.active = aActor.currentProcess != nullptr;
    if (actor.active && !actor.dead)
    {
        ENGINE_FUNCTION(canTalk, 37469);
        actor.talks = canTalk(&aActor);
        actor.combat = aActor.IsInCombat();
    }
    return actor;
}

CompanionScene Companions::Read(std::span<const ActorSource> aSources, std::span<const uint32_t> aWatch) const
{
    CompanionScene scene;
    auto* player = PlayerCharacter::Get();
    if (!player)
        return scene;
    const auto local = player->GetHandle().handle.iBits;
    const auto read = [&](Actor* apActor, ActorLife aBody = {}) {
        if (!apActor || apActor == player || apActor->IsDeleted() || m_actors.PlayerCopy(apActor))
            return;
        const auto form = apActor->formID;
        if (scene.actors.contains(form))
            return;
        auto& actor = scene.actors[form];
        actor = Interaction(*apActor);
        actor.ref = {form, Base(*apActor), apActor->GetHandle().handle.iBits};
        actor.body = aBody;
        actor.owned = actor.mount && apActor->IsAnOwner(player, true, false);
        actor.place = Here(*apActor);
        if (actor.dead || actor.mount || actor.commanded)
            return;
        actor.waiting = actor.teammate && apActor->GetActorValue(kWaiting) != 0.f;
        if (const auto* process = apActor->currentProcess)
        {
            ENGINE_FUNCTION(favor, 39344);
            actor.favor = favor(process);
            actor.target = process->followTarget;
            if (const auto* package = apActor->GetCurrentPackage())
            {
                actor.package = package->formID;
                actor.follow = PlayerFollow(*package, local, actor.target);
            }
        }
    };
    for (const auto form : aWatch)
    {
        const auto source = std::ranges::find(aSources, form, &ActorSource::form);
        if (source != aSources.end() && source->handle)
        {
            const Reference ref(*source);
            read(ref.Get(), source->body);
        }
        else
            read(Cast<Actor>(TESForm::GetById(form)));
    }
    ENGINE_FUNCTION(lastHorse, 41076);
    uint32_t handle{};
    lastHorse(player, &handle);
    if (handle && handle != *TESObjectREFR::GetNullHandle())
    {
        const Reference horse(handle);
        if (horse.Get())
        {
            scene.lastHorse = horse.Get()->formID;
            read(horse.Get());
        }
    }
    return scene;
}

void Companions::Activate(const CompanionRef& aTarget, uint32_t aPlayer)
{
    const Reference target(aTarget.handle, nullptr, aTarget.form);
    const Reference user(aPlayer);
    if (Matches(target.Get(), aTarget) && user.Get() && !user.Get()->IsDead())
    {
        ENGINE_FUNCTION(activate, 19796);
        activate(target.Get(), user.Get(), 0, nullptr, 1, 0);
    }
}

void Companions::Restart(const CompanionRef& aFollower)
{
    const Reference ref(aFollower.handle, nullptr, aFollower.form);
    if (Matches(ref.Get(), aFollower) && ref.Get()->currentProcess)
    {
        ++m_restarts;
        spdlog::debug("Restarting Follow for {:08X}", aFollower.form);
        ref.Get()->EvaluatePackageNow(true);
    }
}

void Companions::Hold(const CompanionRef& aHorse, bool aHeld)
{
    const Reference ref(aHorse.handle, nullptr, aHorse.form);
    auto* manager = BGSDynamicPersistenceManager::Get();
    auto* horse = ref.Get();
    if (!manager || !horse)
        return;
    // 40725 does this for the player's own last horse, with the player as owner. A copy's ride runs none of it.
    // The horse is its own owner here, so neither let-go touches the other.
    if (aHeld)
        manager->Promote(horse, horse);
    else if (horse->extraData.Contains(ExtraDataType::PromotedRef))
        manager->Demote(horse, horse);
}

void Companions::Missed(ActionId aTrip, const CompanionRef& aActor, bool aReplaced)
{
    spdlog::warn("Trip {} left companion {:08X} behind ({})", static_cast<uint64_t>(aTrip), aActor.form,
                 aReplaced ? "reference replaced" : "reference or destination unavailable");
}

bool Companions::Bring(const CompanionRef& aActor, const Destination& aArrival)
{
    const Reference ref(aActor.handle, nullptr, aActor.form);
    auto* cell = ActorCopies::ArrivalCell(aArrival.place, aArrival.space);
    if (!cell || !Matches(ref.Get(), aActor))
        return false;
    if (!ref.Get()->GetOwnInteraction())
    {
        auto at = aArrival.place;
        at.cell = SubjectId{cell->formID};
        if (!ref.Get()->IsMount())
            m_actors.FollowerArriving(aActor.handle, at);
        ref.Get()->MoveTo(cell, PointOf(at));
    }
    return true;
}

void Companions::Publish(const FollowTargets& aTargets)
{
    std::map<uint32_t, uint32_t> originals;
    for (const auto& [form, target] : aTargets)
        if (!target.storyPackage)
            originals[form] = target.follower.handle;
    m_actors.OriginalFollowers(std::move(originals));
    m_targets.Publish(std::make_shared<const FollowTargets>(aTargets));
}

void Companions::Track(ActorLife aBody, bool aMember)
{
    m_actors.TrackFollower(aBody, aMember);
}

void Companions::Attach()
{
    m_targets.Reset();
}

void Companions::Detach()
{
    m_targets.Detach();
}

Actor* Companions::WaitingOwner(ActorValueOwner* apOwner, uint32_t aValue)
{
    if (!apOwner || aValue != kWaiting)
        return nullptr;
    return reinterpret_cast<Actor*>(reinterpret_cast<uint8_t*>(apOwner) - offsetof(Actor, actorValueOwner));
}

FollowerEvent Companions::Write(Actor& aActor, FollowerWrite aWrite)
{
    return {aActor.formID, aActor.GetHandle().handle.iBits, aWrite};
}

std::optional<FollowerEvent> Companions::Resolve(const PackageTarget* apTarget, uint32_t* apHandle,
                                                const PackageContext* apContext) const
{
    // 29846 resolves both a specific reference (0) and a quest alias (4) before this callback.
    if (!apHandle || !apTarget || (apTarget->targetType != 0 && apTarget->targetType != 4) || !apContext ||
        !apContext->actor || apContext->actor->formType != Actor::Type)
        return {};
    auto* actor = static_cast<Actor*>(apContext->actor);
    auto* player = PlayerCharacter::Get();
    if (!player || actor == player || *apHandle != player->GetHandle().handle.iBits)
        return {};
    auto start = Write(*actor, FollowerWrite::StartProcedure);
    if (const auto* package = actor->GetCurrentPackage())
        start.package = package->formID;
    if (const auto targets = m_targets.Read())
        if (const auto it = targets->find(start.form); it != targets->end() && it->second.follower.handle == start.handle)
        {
            const auto story = it->second.storyPackage;
            if (story ? story == start.package && !(actor->flags1 & Actor::kPlayerTeammate)
                      : (actor->flags1 & Actor::kPlayerTeammate) != 0)
                *apHandle = it->second.leader;
        }
    return start;
}

bool Companions::Sneaking(Actor& aActor, bool aPlayer) const
{
    if (const auto targets = m_targets.Read())
        if (const auto it = targets->find(aActor.formID);
            it != targets->end() && !it->second.storyPackage &&
            it->second.follower.handle == aActor.GetHandle().handle.iBits)
            return it->second.sneaking;
    return aPlayer;
}
} // namespace Coop::Native
