#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESRace.h>
#include <Havok/bhkCharacterController.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/HeadTracking/Heads.h>
#include <cmath>
#include <core/ProfileTypes.h>

namespace Coop::Native
{
namespace
{
// The normal distance test is relative to this game's player. Only a projected glance at a distant
// NPC asks 37919 to evaluate the candidate without that observer's controller.
thread_local AIProcess* s_projecting{};

struct Target
{
    TESObjectREFR* ref{};
    Target() = default;
    explicit Target(uint32_t aHandle)
    {
        ENGINE_FUNCTION(resolve, 17201);
        resolve(aHandle, ref);
    }
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;
    Target(Target&&) = delete;
    Target& operator=(Target&&) = delete;
    ~Target()
    {
        if (ref)
            ref->handleRefObject.DecRefHandle();
    }
};

Gaze Identify(const Fighting::View& aView, Actor* apSource, TESObjectREFR* apTarget)
{
    if (!apTarget || apTarget == apSource || apTarget->IsDeleted())
        return {};
    if (apTarget->formType == Actor::Type)
    {
        if (const auto* row = aView.Find(static_cast<Actor*>(apTarget)))
            return {.target = row->life};
    }
    else if (!apTarget->IsTemporary())
        return {.marker = apTarget->formID};
    return {};
}

bool Distant(Actor* apActor)
{
    ENGINE_FUNCTION(controller, 39856);
    const auto* body = controller(apActor->currentProcess);
    POINTER_SKYRIMSE(float, normal, 370871);
    POINTER_SKYRIMSE(float, large, 370879);
    const bool big = apActor->race && apActor->race->size == TESRace::kSizeExtraLarge;
    const auto* limit = big ? large.Get() : normal.Get();
    return body && (body->lodDistance < 0 || (limit && body->lodDistance > *limit));
}

} // namespace

Heads::Snapshot Heads::Active() const
{
    if (!m_active.load(std::memory_order_acquire))
        return {};
    const auto view = m_jobs.Pin();
    return view && view->actors && m_canAct() ? view : nullptr;
}

void Heads::Publish(const TrackingCallbacks& aInput, WorldId aWorld, const Looks& aLooks)
{
    if (m_input && m_input != &aInput)
        return;
    if (!m_input)
    {
        m_input = &aInput;
        m_active.store(true, std::memory_order_release);
    }
    const auto previous = m_jobs.Read();
    const auto actors = m_combat.Actors();
    if (!previous || !actors || actors->world != aWorld || !m_canAct() ||
        (actors == previous->actors && previous->looks == aLooks))
        return;
    auto view = std::make_shared<View>();
    view->actors = actors;
    view->looks = aLooks;
    for (const auto& [id, row] : actors->actors)
    {
        if (row.Player() && !row.dead)
            view->players.emplace(row.handle, row.life);
        if (row.side != CombatSide::Npc)
            continue;
        // A worker can still be inside a previous frame's 38009. Reuse its answer only for this binding.
        const auto last = previous->selected.find(id);
        if (last != previous->selected.end() && previous->actors)
        {
            const auto old = previous->actors->actors.find(id);
            if (old != previous->actors->actors.end() && old->second == row)
            {
                view->selected.emplace(id, last->second);
                continue;
            }
        }
        view->selected.emplace(id, std::make_shared<std::atomic<uint32_t>>());
    }
    m_jobs.Publish(std::move(view));
}

void Heads::DetachJobs()
{
    if (m_active.exchange(false))
        m_jobs.Detach();
}

void Heads::Clear(const TrackingCallbacks& aInput)
{
    if (m_input != &aInput)
        return;
    DetachJobs();
    m_input = nullptr;
    m_jobs.Reset();
}

std::optional<HeadObservation> Heads::Observe(const ActorSource& aSource, ActorLife aProjected) const
{
    const auto view = Active();
    if (!view)
        return {};
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::headObservation);
    const auto ref = view->actors->Resolve(aSource.body);
    auto* actor = ref.Get();
    auto* process = actor ? actor->currentProcess : nullptr;
    auto* high = process ? process->highProcess : nullptr;
    if (!high)
        return {};
    HeadObservation seen{
        .dead = actor->IsDead(), .down = actor->actorState.IsKnockedDown(), .disabled = actor->IsDisabled()};
    if (!TrackingCallbacks::CanLook(seen))
        return seen;
    const bool player = actor == PlayerCharacter::Get();
    if (player)
    {
        const auto* camera = PlayerCamera::Get();
        seen.firstPerson = camera && camera->state && camera->state->id == TESCameraState::kFirstPerson;
    }

    for (uint32_t i = 0; i < HighProcessData::kHeadTrackTypes; ++i)
    {
        if (!high->headTracked[i])
            continue;
        const Target target(high->headTrackTarget[i]);
        seen.slots[i] = Identify(*view->actors, actor, target.ref);
    }
    // A scene can pick slot zero under the script slot.
    if (high->headTracked[HighProcessData::kDefault])
    {
        const auto it = view->selected.find(aSource.body.actor);
        seen.choseDefault = it != view->selected.end() &&
                            it->second->load(std::memory_order_relaxed) == high->headTrackTarget[0];
    }
    seen.distant = !player && Distant(actor);
    if (seen.distant || seen.firstPerson)
    {
        ENGINE_FUNCTION(available, 39479);
        seen.canPick = available(process);
        if (aProjected != ActorLife{})
        {
            const auto held = view->actors->Resolve(aProjected);
            ENGINE_FUNCTION(level, 37764);
            seen.lostTarget = !held.Get() || held.Get()->IsDead() || held.Get()->IsDisabled() ||
                              (!player && level(actor, held.Get(), 3) <= 0);
        }
    }
    return seen;
}

ActorLife Heads::Nearest(const View& aView, Actor* apActor, ActorLife aHeld)
{
    ENGINE_FUNCTION(canLook, 37919);
    ENGINE_FUNCTION(level, 37764);
    std::vector<GlanceCandidate> candidates;
    candidates.reserve(aView.players.size());
    for (const auto& [handle, body] : aView.players)
    {
        const auto ref = aView.actors->Resolve(body);
        auto* player = ref.Get();
        if (!player)
            continue;
        const auto delta = player->position - apActor->position;
        GlanceCandidate seen{.body = body,
                             .distance = std::hypot(delta.x, delta.y, delta.z),
                             .dead = player->IsDead(),
                             .disabled = player->IsDisabled()};
        // 37919 and 37764 read a living, loaded target. Detection is the dear one.
        seen.blocked = seen.dead || seen.disabled || !canLook(apActor, player, true);
        seen.detected = !seen.blocked && level(apActor, player, 3) > 0;
        candidates.push_back(seen);
    }
    return TrackingCallbacks::Glance(candidates, aHeld);
}

bool Heads::Controller(AIProcess* apProcess) const
{
    return !s_projecting || s_projecting != apProcess || !m_canAct();
}

Gaze Heads::Pick(const ActorSource& aSource, GlanceStep aStep, ActorLife aHeld)
{
    const auto view = Active();
    if (!view)
        return {};
    const auto ref = view->actors->Resolve(aSource.body);
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess || !actor->currentProcess->highProcess)
        return {};
    if (aStep == GlanceStep::AskNative)
    {
        ENGINE_FUNCTION(pick, 38012);
        Target target;
        pick(actor, target.ref);
        return Identify(*view->actors, actor, target.ref);
    }
    const ScopedSet scope(s_projecting, actor->currentProcess);
    const auto body = Nearest(*view, actor, aHeld);
    return body == ActorLife{} ? Gaze{} : Gaze{body};
}
} // namespace Coop::Native
