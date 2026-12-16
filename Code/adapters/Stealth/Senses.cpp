#include <AI/AIProcess.h>
#include <Combat/CombatManager.h>
#include <Crime.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/AI.h>
#include <Misc/ActorKnowledge.h>
#include <TES.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Stealth/Senses.h>
#include <cmath>
#include <core/ProfileTypes.h>
#include <limits>

namespace Coop::Native
{
Senses::Snapshot Senses::Active() const
{
    if (!m_active.load(std::memory_order_acquire))
        return {};
    const auto view = m_jobs.Pin();
    return view && view->actors && m_canAct() ? view : nullptr;
}

std::optional<Exposure> Senses::Read(ActorLife aPlayer) const
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess || !player->currentProcess->highProcess || !m_canAct())
        return {};
    ENGINE_FUNCTION(light, 39509);
    const float value = light(player->currentProcess);
    if (!std::isfinite(value) || value < INT32_MIN || value >= 2147483648.f)
        return {};
    return Exposure{aPlayer, player->iActionValue, static_cast<int32_t>(value),
                    player->GetActorValue(ActorValueInfo::kMovementNoiseMult)};
}

bool Senses::Changed(ActorLife aPlayer)
{
    const auto view = Active();
    if (!view)
        return false;
    const auto it = view->actors->actors.find(aPlayer.actor);
    if (it == view->actors->actors.end() || it->second.life != aPlayer)
        return true; // An unloaded copy clears its last reading without a witness walk.
    const auto watch = view->players.find(it->second.handle);
    return watch != view->players.end() && watch->second->dirty.exchange(false, std::memory_order_relaxed);
}

std::optional<Detection> Senses::Inspect(ActorLife aTarget) const
{
    const auto view = Active();
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::witnesses);
    const auto* lists = ProcessLists::Get();
    if (!view || !lists || (lists->highActorHandleArray.length && !lists->highActorHandleArray.data))
        return {};
    const auto ref = view->actors->Resolve(aTarget);
    auto* target = ref.Get();
    if (!target || !target->currentProcess || target->IsDisabled() || !target->GetNiNode())
        return {};
    if (view->exposure.contains(aTarget.actor))
    {
        const auto it = view->light.find(target->currentProcess);
        if (it == view->light.end() || it->second != aTarget)
            m_rebind = true;
    }
    Detection reading;
    ENGINE_FUNCTION(fresh, 37758);
    const auto& handles = lists->highActorHandleArray;
    reading.witnesses.reserve(handles.length);
    for (uint32_t i = 0; i < handles.length; ++i)
    {
        const Reference other(handles[i]);
        auto* actor = other.Get();
        if (!actor || !actor->currentProcess ||
            !StealthCallbacks::AsksWitness({actor == target, actor->IsDead(), actor->IsStillLoading(),
                                            (actor->flags1 & Actor::kProcessMe) != 0,
                                            (actor->flags1 & Actor::kSkipDetectionMeter) != 0}))
            continue;
        const auto* row = view->actors->Find(actor);
        if (const auto* state = fresh(actor, target, 3))
            reading.witnesses.push_back({row ? row->life : ActorLife{}, state->Level, state->Seen,
                                         row && row->Player(), (actor->flags2 & Actor::kDoNotShowOnStealthMeter) != 0,
                                         (actor->flags1 & Actor::kPlayerTeammate) != 0,
                                         actor->GetCommandingActor() == target, actor->formID});
    }
    POINTER_SKYRIMSE(CombatManager*, manager, 405246);
    ENGINE_FUNCTION(lowest, 46877);
    if (*manager.Get())
        reading.stealth = lowest(*manager.Get(), target);
    return reading;
}

void Senses::Publish(const StealthCallbacks& aInput, ActorLife aLocal, bool aGuest,
                     const std::optional<EyeReading>& aEye, const Exposures& aPlayers)
{
    if (m_input && m_input != &aInput)
        return;
    if (!m_input)
    {
        m_input = &aInput;
        m_active.store(true, std::memory_order_release);
    }
    const auto current = m_jobs.Read();
    const auto actors = m_combat.Actors();
    if (!current || !actors || !m_canAct())
        return;
    if (!m_rebind && current->actors == actors && current->local == aLocal && current->eye == aEye &&
        current->exposure == aPlayers)
        return;
    m_rebind = false;
    auto view = std::make_shared<View>();
    view->actors = actors;
    view->local = aLocal;
    view->guest = aGuest;
    view->eye = aEye;
    view->exposure = aPlayers;
    for (const auto& [id, row] : actors->actors)
    {
        if (!row.Player())
            continue;
        const auto prior = current->players.find(row.handle);
        if (prior != current->players.end() && prior->second->body == row.life)
            view->players.emplace(row.handle, prior->second);
        else
            view->players.emplace(row.handle, std::make_shared<Watch>(row.life));
        if (row.life == aLocal)
            view->here = row.handle;
        const auto it = aPlayers.find(id);
        if (!StealthCallbacks::AppliesExposure(row.life, aLocal, it == aPlayers.end() ? nullptr : &it->second))
            continue;
        const auto ref = actors->Resolve(row.life);
        auto* actor = ref.Get();
        if (!actor)
            continue;
        const auto& owner = it->second;
        actor->iActionValue = owner.noise;
        actor->fTimerOnAction = owner.noise ? std::numeric_limits<float>::max() : 0.f;
        actor->ForceActorValue(ActorValueOwner::ForceMode::TEMPORARY, ActorValueInfo::kMovementNoiseMult,
                               owner.movementNoise);
        if (actor->currentProcess)
            view->light.emplace(actor->currentProcess, row.life);
        view->trained.insert(&actor->actorValueOwner);
    }
    m_jobs.Publish(std::move(view));
}

void Senses::DetachJobs()
{
    if (m_active.exchange(false))
        m_jobs.Detach();
}

void Senses::Clear(const StealthCallbacks& aInput)
{
    if (m_input != &aInput)
        return;
    DetachJobs();
    m_input = nullptr;
    m_rebind = false;
    m_jobs.Reset();
}
} // namespace Coop::Native
