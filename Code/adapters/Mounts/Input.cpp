#include <Misc/BSString.h>
#include <TES.h>
#include <adapters/Mounts/NativeRide.h>
#include <format>

namespace Coop::Native
{
namespace
{
std::atomic<uint64_t> s_serial;
// Only this game's player can drive here. Other drivers arrive as playback targets.
// The local start updates this hint. A hit still needs the registration and current press.
std::atomic<const Actor*> s_localHorse;

std::shared_ptr<NativeLink> ReadLink(const RegisteredActor& aRider, const RegisteredActor& aHorse)
{
    auto link = std::make_shared<NativeLink>();
    link->references = std::make_unique<RidePair>(aRider, aHorse);
    link->native = HeldBy(link->references->rider.Get());
    const auto* mount = link->references->horse.Get();
    if (!link->native || !mount || !mount->IsMount())
        return {};
    if (const auto slot = HeldBy(mount); slot != link->native)
        link->driver = slot;
    link->rider = aRider;
    link->horse = aHorse;
    return link;
}

bool BoardingTarget(TESObjectREFR* apTarget, bool aActivate)
{
    if (!apTarget || apTarget->formType != Actor::Type)
        return false;
    auto* mount = static_cast<Actor*>(apTarget);
    const auto state = g_riding.load();
    const auto frame = state ? state->frame.Read() : nullptr;
    if (!frame || state->closing || !mount->IsMount() || mount->IsDead())
        return false;
    const auto* player = PlayerCharacter::Get();
    if (!player || HeldBy(player))
        return false;
    const auto* horse = frame->ByActor(mount);
    const auto slot = HeldBy(mount);
    if (!horse || !slot || slot->targetHandle != horse->handle)
        return false;
    const auto* driver = frame->ByHandle(slot->actorHandle);
    if (!driver)
        return false;
    const Reference rider(driver->handle, driver->identity, driver->key.form);
    return rider.Get() && HeldBy(rider.Get()) == slot &&
           state->input.board(frame->world, horse->key.body, driver->key.body, aActivate);
}
} // namespace

bool Riding::Driving(const Actor* apActor)
{
    if (!apActor || s_localHorse.load(std::memory_order_relaxed) != apActor)
        return false;
    const auto state = g_riding.load();
    const auto frame = state ? state->frame.Read() : nullptr;
    const auto* horse = frame ? frame->ByActor(apActor) : nullptr;
    return horse && !state->closing && state->input.driving(frame->world, horse->key.body);
}

bool Riding::Offer(TESObjectREFR* apTarget, BSString* apText)
{
    if (!apText || !BoardingTarget(apTarget, false))
        return false;
    POINTER_SKYRIMSE(Setting, s_ride, 377833);
    const auto* ride = reinterpret_cast<const char*>(s_ride.Get()->data);
    return apText->Set(std::format("{}\n{}", ride ? ride : "Ride", apTarget->GetDisplayFullName()).c_str());
}

void Riding::Activate(Actor* apRider, TESObjectREFR* apTarget)
{
    if (apRider && apRider == PlayerCharacter::Get())
        BoardingTarget(apTarget, true);
}

bool Riding::Initiate(Actor* apRider, Actor* apHorse, Engine::SignatureOf<37905>* apOriginal)
{
    const auto state = g_riding.load();
    const auto frame = state ? state->frame.Read() : nullptr;
    if (!frame || state->closing || !apRider || !apHorse || apRider != PlayerCharacter::Get())
        return apOriginal(apRider, apHorse);
    const auto* horse = frame->ByActor(apHorse);
    const auto* rider = frame->Find(frame->player);
    if (!horse || !rider || rider->identity != apRider || !apHorse->IsMount())
        return apOriginal(apRider, apHorse);

    // 39669 can retry a refusal on each approach update. No second activation or host claim.
    std::optional<RidePress> previous;
    {
        const std::lock_guard guard(state->lock);
        previous = state->approach;
    }
    if (previous && previous->horse == horse->key.body && previous->rider == frame->player)
        return apOriginal(apRider, apHorse);
    const auto press = state->input.begin(frame->world, frame->player, horse->key.body);
    if (!press)
        return false;
    {
        const std::lock_guard guard(state->lock);
        state->approach = press;
    }
    s_localHorse.store(apHorse, std::memory_order_relaxed);
    const bool started = apOriginal(apRider, apHorse);
    // Low process installs the interaction synchronously and returns false.
    if (state->closing || !state->frame.Read())
        return started;
    const Reference ref(rider->handle, rider->identity, rider->key.form);
    const auto link = state->Find(HeldBy(ref.Get()).get());
    std::optional<Interaction> survived;
    if (link && link->id.world == frame->world && link->id.press == press->number && link->id.horse == press->horse)
        survived = link->id;
    if (!started || survived)
    {
        const std::lock_guard guard(state->lock);
        if (state->approach == press)
            state->approach.reset();
    }
    state->input.started(frame->world, *press, started, survived);
    return started;
}

void Riding::Attached(RefrInteraction* apLink)
{
    const auto state = g_riding.load();
    const auto frame = state ? state->frame.Read() : nullptr;
    if (!frame || state->closing || !apLink)
        return;
    const auto* rider = frame->ByHandle(apLink->actorHandle);
    const auto* horse = frame->ByHandle(apLink->targetHandle);
    if (!rider || !horse || (!g_attaching && rider->key.body != frame->player))
        return;
    if (auto link = ReadLink(*rider, *horse); link && link->native.get() == apLink)
        state->Register(std::move(link));
}

std::optional<Interaction> Riding::Adopt(const MountNodes& aNodes, const RidePress& aPress)
{
    const auto frame = m_state ? m_state->frame.Read() : nullptr;
    if (!frame || m_state->closing || frame->world != aNodes.rider.world || frame->player != aPress.rider)
        return {};
    const auto* rider = frame->Find(aPress.rider);
    const auto* horse = frame->Find(aPress.horse);
    if (!rider || !horse || rider->key != aNodes.rider || horse->key != aNodes.horse)
        return {};
    const auto link = ReadLink(*rider, *horse);
    if (!link || link->driver || !link->references->Matches(*link))
        return {};
    auto* const player = link->references->rider.Get();
    auto* const mount = link->references->horse.Get();
    if (player != PlayerCharacter::Get() || player->IsDead() || mount->IsDead() || !rider->Matches(player) ||
        !horse->Matches(mount) || HeldBy(mount) != link->native)
        return {};
    m_state->Register(link, aPress.number);
    if (!link->id.serial)
        return {};
    s_localHorse.store(mount, std::memory_order_relaxed);
    return link->id;
}

uint64_t Riding::Detach(RefrInteraction* apLink, bool aFlag, Engine::SignatureOf<41539>* apOriginal)
{
    const auto state = g_riding.load();
    const auto link = state ? state->Find(apLink) : nullptr;
    // 41539 invalidates both handles. Keep the original serial across nested callbacks.
    const auto result = apOriginal(apLink, aFlag);
    if (link && !link->detached.exchange(true))
    {
        link->pending = false;
        if (const auto frame = state->frame.Read(); frame && frame->world == link->id.world)
            state->input.detached(link->id);
    }
    return result;
}

thread_local const Interaction* g_attaching;

void RideState::Register(std::shared_ptr<NativeLink> aLink, uint64_t aSoloPress)
{
    const std::lock_guard guard(lock);
    const auto current = frame.Read();
    if (closing || !current || current->world != aLink->rider.key.world || links.contains(aLink->native.get()))
        return; // 38699 resumes the interaction installed by 41532.
    Interaction id{aLink->rider.key.world, aLink->rider.key.body, aLink->horse.key.body, ++s_serial};
    if (aSoloPress)
    {
        if (approach || g_attaching || id.rider != current->player)
            return;
        aLink->soloSeat = true;
        id.press = aSoloPress;
    }
    else if (g_attaching && g_attaching->world == id.world && g_attaching->rider == id.rider &&
             g_attaching->horse == id.horse)
    {
        id.press = g_attaching->press;
        id.action = g_attaching->action;
    }
    else if (approach && approach->rider == id.rider && approach->horse == id.horse)
    {
        id.press = approach->number;
        approach.reset();
    }
    else
        return;

    aLink->id = id;
    auto* const key = aLink->native.get();
    links.emplace(key, std::move(aLink));
}
} // namespace Coop::Native
