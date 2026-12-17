#include <Misc/BSFixedString.h>
#include <MovementControl.h>
#include <Utils.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Mounts/NativeRide.h>
#include <mounts/RideCallTypes.h>
#include <utility>

namespace Coop::Native
{
std::atomic<std::shared_ptr<RideState>> g_riding;

HeldInteraction HeldBy(const Actor* apActor)
{
    if (!apActor)
        return {};
    ENGINE_FUNCTION(getInteraction, 19649);
    RefrInteraction* link{};
    getInteraction(apActor, &link);
    if (!link)
        return {};
    return HeldInteraction(link, [](RefrInteraction* apLink) {
        if (InterlockedDecrement(&apLink->refCount) == 0)
            delete apLink;
    });
}

const RegisteredActor* RideFrame::Find(ActorLife aBody) const
{
    const auto it = actors.find(aBody.actor);
    return it != actors.end() && it->second.key.body == aBody ? &it->second : nullptr;
}

const RegisteredActor* RideFrame::ByHandle(uint32_t aHandle) const
{
    for (const auto& [id, row] : actors)
        if (aHandle && row.handle == aHandle)
            return &row;
    return nullptr;
}

const RegisteredActor* RideFrame::ByActor(const Actor* apActor) const
{
    for (const auto& [id, row] : actors)
        if (row.identity == apActor && row.key.form == apActor->formID)
            return &row;
    return nullptr;
}

RidePair::RidePair(const RegisteredActor& aRider, const RegisteredActor& aHorse)
    : rider(aRider.handle, aRider.identity, aRider.key.form), horse(aHorse.handle, aHorse.identity, aHorse.key.form)
{
}

bool RidePair::Matches(const NativeLink& aLink) const
{
    return rider.Get() && horse.Get() && !aLink.detached && aLink.native->actorHandle == aLink.rider.handle &&
           aLink.native->targetHandle == aLink.horse.handle && HeldBy(rider.Get()) == aLink.native;
}

std::shared_ptr<NativeLink> RideState::Find(RefrInteraction* apLink)
{
    const std::lock_guard guard(lock);
    const auto it = links.find(apLink);
    return it != links.end() && !it->second->detached ? it->second : nullptr;
}

std::shared_ptr<NativeLink> RideState::Find(const Interaction& aLink)
{
    const auto current = frame.Read();
    if (!current || current->world != aLink.world)
        return {};
    const std::lock_guard guard(lock);
    for (const auto& [native, link] : links)
        if (link->id == aLink && !link->detached)
            return link;
    return {};
}

Riding::Riding(ActorCopies& aCopies, ActorAnimation& aAnimation) : m_copies(aCopies), m_animation(aAnimation)
{
}

Riding::~Riding()
{
    Shutdown();
}

void Riding::Install(RideInput aInput)
{
    Shutdown();
    if (!aInput.begin || !aInput.started || !aInput.board || !aInput.detached || !aInput.driving)
        return;
    m_state = std::make_shared<RideState>();
    m_state->input = aInput;
    g_riding.store(m_state);
}

void Riding::Shutdown()
{
    if (!m_state)
        return;
    m_state->frame.Detach();
    DrainReaders();
    auto expected = m_state;
    g_riding.compare_exchange_strong(expected, nullptr);
    m_state.reset();
}

void Riding::DetachJobs()
{
    if (const auto state = g_riding.load())
        state->frame.Detach();
}

std::vector<Interaction> Riding::Links(WorldId aWorld) const
{
    std::vector<Interaction> result;
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    if (!frame || frame->world != aWorld)
        return result;
    const std::lock_guard guard(m_state->lock);
    for (const auto& [native, link] : m_state->links)
        if (link->id.world == aWorld && !link->detached)
            result.push_back(link->id);
    return result;
}

void Riding::Retire(WorldId aWorld)
{
    if (!m_state || (m_state->world != WorldId{} && m_state->world != aWorld))
        return;
    m_copies.TrackHorses({}, {});
    // DrainReaders has closed installation. A callback holding the old state cannot register in the next one.
    m_state->frame.Detach();
    auto next = std::make_shared<RideState>();
    next->input = m_state->input;
    auto previous = m_state;
    if (g_riding.compare_exchange_strong(previous, next))
        m_state = std::move(next);
}

void Riding::Publish(WorldId aWorld, std::span<const ActorSource> aSources, uint64_t aNow)
{
    if (!m_state || !m_state->frame.Read() || m_state->closing)
        return;
    if (m_state->world != WorldId{} && m_state->world != aWorld)
        return;
    m_state->world = aWorld;
    m_state->Reap();
    auto frame = std::make_shared<RideFrame>();
    frame->world = aWorld;
    frame->tick = aNow;
    for (const auto& source : aSources)
    {
        const Reference ref(source);
        auto* actor = ref.Get();
        if (!actor)
            continue;
        if (!source.handle)
            frame->player = source.body;
        const auto handle = source.handle ? source.handle : actor->GetHandle().handle.iBits;
        if (source.handle && actor->IsMount())
            frame->horses.push_back(source);
        auto row = m_animation.Registration(aWorld, source.body, handle);
        if (!row || row->identity != actor)
            row = RegisteredActor{{aWorld, source.body, actor->formID}, handle, actor, nullptr, {}};
        frame->actors.emplace(source.body.actor, std::move(*row));
    }
    m_copies.TrackHorses(frame->horses, frame->actors);
    for (const auto& copy : m_copies.Registrations(aWorld))
        frame->actors.try_emplace(copy.key.body.actor, copy);
    const auto* player = PlayerCharacter::Get();
    if (!player || !(player->flags2 & Actor::GETTING_ON_OFF_MOUNT))
    {
        const std::lock_guard guard(m_state->lock);
        m_state->approach.reset();
    }
    m_state->frame.Publish(std::move(frame));
}

std::optional<ActorSource> Riding::Source(WorldId aWorld, ActorLife aHorse) const
{
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    const auto* row = frame && frame->world == aWorld ? frame->Find(aHorse) : nullptr;
    if (!row || !row->handle || !row->key.form)
        return {};
    return ActorSource{aHorse, row->key.form, row->handle};
}

HorseSurvey Riding::Horses() const
{
    HorseSurvey reports;
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    if (!frame)
        return reports;
    for (const auto& source : frame->horses)
    {
        const auto& row = frame->actors.at(source.body.actor);
        const Reference ref(row.handle, row.identity, row.key.form);
        const auto* horse = ref.Get();
        if (!horse || !horse->IsMount())
            continue;
        HorseReading seen{.dead = horse->IsDead()};
        if (const auto slot = HeldBy(horse))
        {
            seen.occupied = true;
            seen.tracked = m_state->Find(slot.get()) != nullptr;
            if (const auto* driver = frame->ByHandle(slot->actorHandle); driver && slot->targetHandle == row.handle)
            {
                const Reference rider(driver->handle, driver->identity, driver->key.form);
                if (rider.Get() && HeldBy(rider.Get()) == slot)
                    seen.rider = driver->key.body;
            }
        }
        const auto sighting = DecideHorseSighting(seen, frame->player);
        if (sighting == HorseSighting::Skip)
            continue;
        const auto where = m_copies.ReadLocation(source);
        if (!where)
            continue;
        if (sighting == HorseSighting::Solo)
            reports.solo = HorseReport{row.key.body, {}, *where, frame->tick};
        else
            reports.horses.push_back({row.key.body, seen.rider, *where, frame->tick});
    }
    return reports;
}

namespace
{
void ReadRider(SeatView& aView, Actor& aRider)
{
    aView.sitState = aRider.actorState.GetSitSleepState();
    aView.gettingOnOff = (aRider.flags2 & Actor::GETTING_ON_OFF_MOUNT) != 0;
    aView.riderPairClip = aRider.InPairClip();
    BSFixedString riding("bIsRiding");
    EngineVirtual(aRider.animationGraphHolder).GetVariableBool(&riding, &aView.seatedPose);
}
} // namespace

Actor* Riding::LocalRider(const ActorKey& aRider) const
{
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    const auto* rider = frame && frame->player == aRider.body ? frame->Find(aRider.body) : nullptr;
    auto* actor = PlayerCharacter::Get();
    return rider && rider->key == aRider && actor && rider->Matches(actor) && !actor->IsDead() ? actor : nullptr;
}

SeatView Riding::ObserveLanding(const ActorKey& aRider) const
{
    SeatView view;
    auto* actor = LocalRider(aRider);
    if (!actor)
        return view;
    {
        const std::lock_guard guard(m_state->lock);
        view.pending = m_state->approach.has_value();
    }
    view.mounted = HeldBy(actor) != nullptr;
    ReadRider(view, *actor);
    if (const auto place = m_copies.ReadLocation({aRider.body, aRider.form}))
    {
        view.grounded = place->grounded;
        view.lying = place->lying;
    }
    view.swimming = actor->actorState.IsSwimming();
    return view;
}

SeatView Riding::Observe(WorldId aWorld, ActorLife aRider, ActorLife aHorse) const
{
    SeatView view;
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    if (!frame || frame->world != aWorld)
        return view;
    view.tick = frame->tick;
    {
        const std::lock_guard guard(m_state->lock);
        const auto& press = m_state->approach;
        view.pending = press && press->rider == aRider && press->horse == aHorse;
    }
    // 40358 publishes its installations before clearing pending. Sample pending before reading bindings.
    const auto finish = [&] {
        m_state->Bindings(view, aWorld, aRider, aHorse);
        return view;
    };
    const auto* rider = frame->Find(aRider);
    const auto* horse = frame->Find(aHorse);
    if (!rider || !horse)
        return finish();
    const RidePair pair(*rider, *horse);
    auto* actor = pair.rider.Get();
    auto* mount = pair.horse.Get();
    if (!actor || !mount)
        return finish();
    if (rider->Matches(actor) && horse->Matches(mount))
        view.nodes = MountNodes{rider->key, horse->key};
    const auto native = HeldBy(actor);
    view.mounted = native != nullptr;
    if (const auto link = m_state->Find(native.get());
        link && link->id.world == aWorld && link->id.rider == aRider && link->id.horse == aHorse && pair.Matches(*link))
    {
        view.link = link->id;
        view.pending = link->pending;
        view.quickStarted = link->started;
        // The original bindings predate our callbacks. A new model needs its own installation.
        view.soloSeat = link->soloSeat && view.nodes == MountNodes{link->rider.key, link->horse.key};
    }
    if (const auto slot = HeldBy(mount))
    {
        // An unrecognised native slot is occupied. It must never authorize boarding or repair.
        const bool local = slot == native && aRider == frame->player && slot->actorHandle == rider->handle &&
                           slot->targetHandle == horse->handle;
        view.slot = Interaction{aWorld, local ? aRider : ActorLife{}, aHorse};
        if (const auto driver = m_state->Find(slot.get()); driver && driver->id.horse == aHorse &&
                                                           driver->id.world == aWorld &&
                                                           driver->rider.handle == slot->actorHandle)
        {
            const RidePair current(driver->rider, *horse);
            if (current.Matches(*driver))
                view.slot = driver->id;
        }
    }
    view.steering = mount->movementDrivenControl && mount->movementDrivenControl->playerControl;
    ReadRider(view, *actor);
    view.horseChanging = (mount->flags2 & Actor::GETTING_ON_OFF_MOUNT) != 0;
    view.horseCollides = mount->CapsuleCollides();
    return finish();
}
} // namespace Coop::Native
