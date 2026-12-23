#include <Combat/TrapData.h>
#include <Events/EventDispatcher.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>
#include <animation/ClipHolds.h>

namespace Coop::Native
{
namespace
{
ClipHolds<const void*> s_clips;
}

void WorldRefs::KeepMoving(TESObjectREFR& aRef)
{
    if (const auto* node = aRef.GetNiNode())
        s_clips.Hold(node, std::chrono::steady_clock::now());
}

bool WorldRefs::Moving(const void* apNode)
{
    return s_clips.HeldIfActive(apNode, [] { return std::chrono::steady_clock::now(); });
}

void WorldRefs::ForgetMoving()
{
    s_clips.Clear();
}

void WorldRefs::KeepMoving(ObjectAddress aObject)
{
    const HeldObject object(aObject);
    if (auto* ref = object.Get())
        KeepMoving(*ref);
}

bool WorldRefs::Play(ObjectAddress aObject, const std::string& aEvent)
{
    const HeldObject object(aObject);
    auto* ref = object.Get();
    if (!ref || ref->IsDeleted() || !ref->GetNiNode())
        return false;
    BSFixedString name(aEvent.c_str());
    const bool played = ref->SendAnimationEvent(&name);
    name.Release();
    return played;
}

PullResult WorldRefs::Activate(ObjectAddress aObject, ActorLife aPlayer, bool aHere)
{
    const HeldObject object(aObject);
    auto* ref = object.Get();
    const auto activator = aHere ? Reference(ActorSource{}) : m_actors.ResolveBody(aPlayer);
    auto* actor = activator.Get();
    if (!ref || !actor || ref->IsDeleted() || ref->IsDisabled())
        return {};
    PullResult result;
    result.clip = ref->PickActivatorFurnitureEvent(*actor, false);
    ENGINE_FUNCTION(activate, 19796);
    result.activated = activate(ref, actor, 0, nullptr, 1, 0);
    // 17420 plays the lever only for the real player.
    if (!aHere && !result.clip.empty())
        Play(aObject, result.clip);
    return result;
}

void WorldRefs::HarvestEvent(ObjectAddress aPlant, ActorLife aPlayer)
{
    const HeldObject plant(aPlant);
    const auto player = m_actors.ResolveBody(aPlayer);
    auto* events = EventDispatcherManager::Get();
    if (plant.Get() && player.Get() && events)
    {
        const TESActivateEvent event{plant.Get(), player.Get()};
        events->activateEvent.PushEvent(&event);
    }
}

TrapTouch WorldRefs::Contact(const TESTrapHitEvent& aEvent, bool aVectors)
{
    TrapTouch touch{{aEvent.trap->formID}, {}, static_cast<TrapTouch::Kind>(aEvent.type)};
    if (aVectors)
    {
        std::copy_n(aEvent.velocity, 3, touch.velocity.begin());
        std::copy_n(aEvent.position, 3, touch.position.begin());
    }
    touch.material = aEvent.material;
    touch.motion = aEvent.motion;
    touch.initial = aEvent.initial;
    return touch;
}

bool WorldRefs::Touch(ObjectAddress aTrap, const TrapTouch& aTouch)
{
    const HeldObject trap(aTrap);
    const auto target = m_actors.ResolveBody(aTouch.target);
    auto* events = EventDispatcherManager::Get();
    if (!events || !trap.Get() || !target.Get() || trap.Get()->IsDeleted())
        return false;
    TESTrapHitEvent event{};
    event.trap = trap.Get();
    event.target = target.Get();
    event.type = static_cast<TESTrapHitEvent::Type>(aTouch.kind);
    std::ranges::copy(aTouch.velocity, event.velocity);
    std::ranges::copy(aTouch.position, event.position);
    event.material = aTouch.material;
    event.motion = aTouch.motion;
    event.initial = aTouch.initial;
    const ScopedSet scope(relaying, true);
    events->trapHitEvent.PushEvent(&event);
    return true;
}

TrapBlow WorldRefs::Blow(const TrapData& aData, ActorLife aVictim)
{
    TrapBlow hit{{TESObjectREFR::FormIdByHandle(aData.trapHandle)}, aVictim, aData.damage, aData.push, aData.stagger};
    std::copy_n(aData.velocity, 3, hit.velocity.begin());
    std::copy_n(aData.position, 3, hit.position.begin());
    hit.material = aData.material;
    return hit;
}

std::optional<ScriptBlast> WorldRefs::Blast(const TESForm* apBase, const NiPoint3* apPoint,
                                            const TESObjectCELL* apCell, const TESWorldSpace* apWorld)
{
    if (!apBase || !apPoint)
        return std::nullopt;
    ScriptBlast blast{apBase->formID};
    if (apCell && apCell->IsInterior())
        blast.site.cell = apCell->formID;
    else if (apWorld)
        blast.site.world = apWorld->formID;
    blast.site.position = {apPoint->x, apPoint->y, apPoint->z};
    return blast;
}

void WorldRefs::Hit(ObjectAddress aTrap, const TrapBlow& aBlow)
{
    const HeldObject trap(aTrap);
    auto* player = PlayerCharacter::Get();
    if (!player || !trap.Get())
        return;
    TrapData data{};
    data.trapHandle = aTrap.handle;
    data.damage = aBlow.damage;
    data.push = aBlow.push;
    data.stagger = aBlow.stagger;
    std::ranges::copy(aBlow.velocity, data.velocity);
    std::ranges::copy(aBlow.position, data.position);
    data.material = aBlow.material;
    const ScopedSet scope(relaying, true);
    ENGINE_FUNCTION(hit, 37509);
    hit(player, data);
}
} // namespace Coop::Native
