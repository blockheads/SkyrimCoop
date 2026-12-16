#include <AI/AIProcess.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/HeadTracking/Heads.h>

namespace Coop::Native
{
namespace
{
// Only the checked calls inside this invocation can use these fields. Process holds the snapshot.
struct Turn
{
    Actor* actor{};
    bool copy{};
    bool aiming{};
    std::atomic<uint32_t>* selected{};
    const Fighting::View* actors{};
    const std::map<uint32_t, ActorLife>* players{};
};
thread_local Turn s_turn;

void Set(HighProcessData& aHigh, const Gaze& aLook, TESObjectREFR* apTarget)
{
    for (uint32_t i = 0; i < HighProcessData::kHeadTrackTypes; ++i)
    {
        auto* target = i == aLook.slot ? apTarget : nullptr;
        if (aHigh.headTracked[i] ? target && aHigh.headTrackTarget[i] == target->GetHandle().handle.iBits : !target)
            continue;
        aHigh.SetHeadTrackTarget(static_cast<HighProcessData::HeadTrackType>(i), target);
    }
}
} // namespace

void Heads::Install(const View& aView, Actor* apActor, const Gaze& aLook)
{
    auto& high = *apActor->currentProcess->highProcess;
    if (aLook.target)
    {
        const auto ref = aView.actors->Resolve(*aLook.target);
        auto* target = ref.Get();
        Set(high, aLook, target && target != apActor && !target->IsDisabled() ? target : nullptr);
        return;
    }
    TESObjectREFR* marker{};
    if (aLook.marker)
    {
        auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aLook.marker));
        if (ref && ref->formType != Actor::Type && !ref->IsDeleted() && !ref->IsTemporary())
            marker = ref;
    }
    Set(high, aLook, marker);
}

void Heads::Process(Actor* apActor, float aDelta, NiAVObject* apObject, Engine::SignatureOf<38009>* apReal) const
{
    const ScopedSet scope(s_turn, Turn{});
    const auto view = Active();
    const auto* row = view ? view->actors->Find(apActor) : nullptr;
    if (row && apActor->currentProcess && apActor->currentProcess->highProcess)
    {
        s_turn.actor = apActor;
        s_turn.copy = view->actors->copies.contains(row->handle);
        if (s_turn.copy)
        {
            const auto it = view->looks.find(row->life.actor);
            const auto look = TrackingCallbacks::Shown(it != view->looks.end() ? &it->second : nullptr, row->life);
            s_turn.aiming = look.aiming;
            Install(*view, apActor, look);
        }
        else if (const auto it = view->selected.find(row->life.actor); it != view->selected.end())
        {
            s_turn.selected = it->second.get();
            s_turn.actors = view->actors.get();
            s_turn.players = &view->players;
        }
    }
    apReal(apActor, aDelta, apObject);
}

void Heads::Selected(uint32_t aHandle) const
{
    // 38009 has already chosen between a scene's default and script slots.
    if (s_turn.selected && m_canAct())
        s_turn.selected->store(aHandle, std::memory_order_relaxed);
}

CrimeEngine::DetectionState* Heads::Detection(Actor* apActor, uint32_t aHandle, Actor* apLocal,
                                              Engine::SignatureOf<37758>* apReal) const
{
    if (s_turn.actor != apActor || !m_canAct())
        return apLocal ? apReal(apActor, apLocal, 3) : nullptr;
    if (!TrackingCallbacks::AskDetection(s_turn.copy))
        return nullptr;
    if (apLocal)
        return apReal(apActor, apLocal, 3);
    if (!s_turn.players)
        return nullptr;
    const auto player = s_turn.players->find(aHandle);
    if (player == s_turn.players->end())
        return nullptr;
    const auto held = s_turn.actors->Resolve(player->second);
    return held.Get() ? apReal(apActor, held.Get(), 3) : nullptr;
}

bool Heads::Path(Actor* apActor, NiPoint3* apPoint) const
{
    if (!s_turn.aiming || s_turn.actor != apActor || !apPoint || !m_canAct() || apActor->IsDead() ||
        apActor->actorState.IsKnockedDown())
        return false;
    // Aim already travels with movement. Choose a point on the displayed actor's eye ray.
    NiPoint3 origin, direction;
    apActor->GetEyeVector(origin, direction, false);
    *apPoint = NiPoint3(origin + direction * 1024.f);
    return true;
}

void Heads::Ambient(Actor* apActor, TESObjectREFR*& apTarget, Engine::SignatureOf<38012>* apReal) const
{
    if (s_turn.actor != apActor || !m_canAct())
        return apReal(apActor, apTarget);
    const auto view = Active();
    const auto* row = view ? view->actors->Find(apActor) : nullptr;
    switch (TrackingCallbacks::Ambient(s_turn.copy, row && row->side == CombatSide::Npc))
    {
    case AmbientStep::None:
        return;
    case AmbientStep::Native:
        return apReal(apActor, apTarget);
    case AmbientStep::Party:
        break;
    }

    ActorLife held;
    auto* high = apActor->currentProcess ? apActor->currentProcess->highProcess : nullptr;
    if (high && high->headTracked[0])
    {
        const Reference prior(high->headTrackTarget[0]);
        if (const auto* current = view->actors->Find(prior.Get()))
            held = current->life;
    }
    const auto player = Nearest(*view, apActor, held);
    if (player != ActorLife{})
    {
        // 38009 owns the resulting smart pointer and releases it after setting the default slot.
        ENGINE_FUNCTION(resolve, 17201);
        const auto body = view->actors->actors.find(player.actor);
        if (body == view->actors->actors.end() || body->second.life != player)
            return;
        auto handle = body->second.handle;
        resolve(handle, apTarget);
        return;
    }
    apReal(apActor, apTarget);
    if (apTarget && apTarget->formType == Actor::Type)
    {
        const auto* other = view->actors->Find(static_cast<Actor*>(apTarget));
        if (!TrackingCallbacks::KeepAmbient(other && other->Player()))
        {
            apTarget->handleRefObject.DecRefHandle();
            apTarget = nullptr;
        }
    }
}
} // namespace Coop::Native
