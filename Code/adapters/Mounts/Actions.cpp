#include <AI/AIProcess.h>
#include <Functions/Misc.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/BSFixedString.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <MovementControl.h>
#include <NetImmerse/NiNode.h>
#include <ScopedSet.h>
#include <adapters/Actors/Places.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Mounts/NativeRide.h>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
void ShareGroup(Actor& aRider, const Actor& aHorse)
{
    const auto* process = aHorse.currentProcess;
    const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr;
    auto* root = aRider.GetNiNode();
    auto* queue = TaskQueueInterface::Get();
    if (!controller || !root || !queue)
        return;
    uint32_t filter{};
    controller->GetCollisionFilterInfo(filter);
    ENGINE_FUNCTION(layer, 36929);
    layer(queue, root, 33, filter >> 16);
}

bool CurrentNodes(const RegisteredActor& aRider, const RegisteredActor& aHorse, const RidePair& aPair,
                  const MountNodes& aNodes)
{
    return aRider.key == aNodes.rider && aHorse.key == aNodes.horse && aRider.Matches(aPair.rider.Get()) &&
           aHorse.Matches(aPair.horse.Get());
}

std::shared_ptr<NativeLink> Attach(RideState& aState, const MountNodes& aNodes, const Interaction& aRequest,
                                   const Boarding* apOffer)
{
    const auto frame = aState.frame.Read();
    if (!frame || frame->world != aRequest.world)
        return {};
    const auto* rider = frame->Find(aRequest.rider);
    const auto* horse = frame->Find(aRequest.horse);
    if (!rider || !horse)
        return {};
    const RidePair pair(*rider, *horse);
    if (!CurrentNodes(*rider, *horse, pair, aNodes) || !pair.horse.Get()->IsMount() || HeldBy(pair.rider.Get()))
        return {};
    const auto slot = HeldBy(pair.horse.Get());
    const auto driver = aState.Find(slot.get());
    if (slot && (!driver || driver->id.horse != aRequest.horse || !driver->references->Matches(*driver)))
        return {};
    if (apOffer)
    {
        if (!driver || driver->id.action != apOffer->ride || rider->key.body != frame->player)
            return {};
    }
    const ScopedSet attaching(g_attaching, &aRequest);
    if (!pair.rider.Get()->PutOnMount(pair.horse.Get()))
        return {};
    auto link = aState.Find(HeldBy(pair.rider.Get()).get());
    if (!link || link->id.action != aRequest.action || !pair.Matches(*link))
        return {};
    return link;
}
} // namespace

void Riding::PutOnMount(const MountNodes& aNodes, const Boarding& aOffer)
{
    const Interaction request{aNodes.rider.world, aOffer.rider, aOffer.horse, 0, aOffer.press, aOffer.id};
    const auto link = Attach(*m_state, aNodes, request, &aOffer);
    if (!link)
        return;
    // 38699 can refuse after 41532 has already installed the rider's interaction.
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link) || !CurrentNodes(link->rider, link->horse, pair, aNodes))
        return;
    const auto driver = m_state->Find(link->driver.get());
    if (driver && driver->id.action == aOffer.ride && driver->id.horse == aOffer.horse &&
        driver->references->Matches(*driver) && HeldBy(pair.horse.Get()) == link->driver)
        link->started = pair.rider.Get()->PutActorOnMountQuick();
}

void Riding::Link(const MountNodes& aNodes, ActionId aAction)
{
    const Interaction request{aNodes.rider.world, aNodes.rider.body, aNodes.horse.body, 0, 0, aAction};
    const auto link = Attach(*m_state, aNodes, request, nullptr);
    if (!link)
        return;
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link))
        return;
    pair.rider.Get()->SetCapsuleCollision(false);
    if (pair.Matches(*link))
        ShareGroup(*pair.rider.Get(), *pair.horse.Get());
}

void Riding::SeatOnMount(const Saddle& aSeat)
{
    const auto link = m_state->Find(aSeat.link);
    const auto frame = m_state->frame.Read();
    if (!link || !frame)
        return;
    const auto* rider = frame->Find(aSeat.link.rider);
    const auto* horse = frame->Find(aSeat.link.horse);
    if (!rider || !horse)
        return;
    const RidePair pair(*rider, *horse);
    if (!CurrentNodes(*rider, *horse, pair, aSeat.nodes) || !pair.Matches(*link) ||
        HeldBy(pair.horse.Get()) != (link->driver ? link->driver : link->native))
        return;
    // Never use Actor::SeatOnMount's fallback attachment on a different interaction.
    pair.rider.Get()->actorState.SetSitSleepStateFlags(3);
    pair.rider.Get()->OnInteractionSeated();
}

void Riding::RestoreSlot(const Interaction& aDriver)
{
    const auto link = m_state->Find(aDriver);
    if (!link)
        return;
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link) || HeldBy(pair.horse.Get()))
        return;
    // 12074 inserts only into an empty slot. Pass the retained original driver.
    auto* native = link->native.get();
    pair.horse.Get()->extraData.SetInteraction(&native);
}

void Riding::SetSteering(const Interaction& aLink, bool aEnabled)
{
    const auto link = m_state->Find(aLink);
    if (!link)
        return;
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link))
        return;
    auto* control = pair.horse.Get()->movementDrivenControl;
    if (!control || control->playerControl == aEnabled)
        return;
    ENGINE_FUNCTION(enable, 41710);
    ENGINE_FUNCTION(disable, 41709);
    const auto slot = HeldBy(pair.horse.Get());
    if (aEnabled)
    {
        if (slot == link->native)
            enable(control);
    }
    else if (!slot || slot == link->native || slot == link->driver)
        disable(control);
}

void Riding::EndHorsePair(const Interaction& aDriver)
{
    const auto frame = m_state->frame.Read();
    const auto* horse = frame && frame->world == aDriver.world ? frame->Find(aDriver.horse) : nullptr;
    if (!horse)
        return;
    const Reference ref(horse->handle, horse->identity, horse->key.form);
    auto* actor = ref.Get();
    if (!actor || !actor->IsMount() || !actor->InPairClip())
        return;
    if (const auto slot = HeldBy(actor))
    {
        const auto link = m_state->Find(slot.get());
        if (!link || link->id != aDriver || !RidePair(link->rider, *horse).Matches(*link))
            return;
    }
    actor->EndMountPair();
}

void Riding::EndPair(const Interaction& aLink)
{
    const auto link = m_state->Find(aLink);
    if (!link)
        return;
    const RidePair pair(link->rider, link->horse);
    if (pair.Matches(*link) && !(pair.rider.Get()->flags2 & Actor::GETTING_ON_OFF_MOUNT) &&
        pair.rider.Get()->InPairClip())
        pair.rider.Get()->EndMountPair();
}

void Riding::DismountSummon(uint32_t aHorseHandle)
{
    // End the passengers first, while the driver still holds the mount. Every call may detach another link.
    if (!m_state)
        return;
    const auto links = Links(m_state->world);
    for (const bool passengers : {true, false})
        for (const auto& id : links)
        {
            const auto link = m_state->Find(id);
            if (!link || link->horse.handle != aHorseHandle || bool(link->driver) != passengers)
                continue;
            const RidePair pair(link->rider, link->horse);
            if (pair.Matches(*link))
                pair.rider.Get()->EndRideNow();
        }
}

void Riding::LeaveSaddle(const Interaction& aLink)
{
    const auto link = m_state->Find(aLink);
    if (!link || link->pending)
        return;
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link))
        return;
    auto* rider = pair.rider.Get();
    spdlog::debug("Rider {:08X} leaves the saddle: sit state {}, started {}", rider->formID,
                  rider->actorState.GetSitSleepState(), link->started.load());
    // 40352's immediate finish without its ActionActivate. Mode 2 stands the player on the saddle.
    if (rider == PlayerCharacter::Get())
    {
        if (link->started && rider->actorState.GetSitSleepState() == 3 &&
            !((rider->flags2 | pair.horse.Get()->flags2) & Actor::GETTING_ON_OFF_MOUNT))
            rider->EndRideNow();
    }
    else if (rider->actorState.GetSitSleepState() == 4)
    {
        rider->FinishDismount();
        // Its exit clip's end (42835) restores its bones only while the sit is still 4: keep replay from lowering it.
        if (const auto key = m_copies.Mode(rider) == ActorMode::Copy ? m_copies.Key(rider) : std::nullopt)
            m_animation.Exits().Await(*key, CellOf(*rider));
    }
}

std::vector<CopyExit> Riding::TakeCopyExits()
{
    return m_animation.Exits().Take();
}

ExitReading Riding::ReadCopyExit(const ActorKey& aCopy) const
{
    const auto reference = m_copies.Resolve(aCopy);
    const auto* actor = reference.Get();
    if (!actor || m_copies.Mode(actor) != ActorMode::Copy)
        return {};
    const auto* process = actor->currentProcess;
    return {m_copies.Key(actor), CellOf(*actor), actor->actorState.GetSitSleepState(),
            process && process->processLevel <= 1};
}

void Riding::FinishCopyExit(const ActorKey& aCopy)
{
    const auto reference = m_copies.Resolve(aCopy);
    if (auto* actor = reference.Get())
    {
        spdlog::debug("Copy {:08X} finishes its exit at sit {}", aCopy.form, actor->actorState.GetSitSleepState());
        actor->LeaveSeatNow();
    }
}

void Riding::ResetPassengerPose(const ActorKey& aRider)
{
    auto* actor = LocalRider(aRider);
    if (!actor || HeldBy(actor) || actor->actorState.GetSitSleepState() != 0 || actor->InPairClip())
        return;
    BSFixedString stand("IdleForceDefaultState");
    const bool played = actor->SendAnimationEvent(&stand);
    spdlog::info("Passenger still in riding pose after landing. IdleForceDefaultState accepted={}", played);
}

void Riding::LandRider(const Interaction& aLink)
{
    const auto frame = m_state->frame.Read();
    if (const auto* rider = frame && frame->world == aLink.world ? frame->Find(aLink.rider) : nullptr)
        m_copies.RiderLanded(rider->key, aLink.horse, frame->player == aLink.rider);
}

void Riding::StopRiding(const Interaction& aLink)
{
    const auto link = m_state->Find(aLink);
    if (!link)
        return;
    const RidePair pair(link->rider, link->horse);
    if (!pair.Matches(*link))
        return;
    spdlog::debug("Rider {:08X} is stopped: sit state {}", pair.rider.Get()->formID,
                  pair.rider.Get()->actorState.GetSitSleepState());
    if (pair.rider.Get() == PlayerCharacter::Get())
        pair.rider.Get()->StopRidingQuick();
    else
        pair.rider.Get()->EndRideNow();
}
} // namespace Coop::Native
