#include <copy/KillMoves.h>

#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <Values/ActionEvent.h>
#include <actorstate/ActorLeftKillMoveEvent.h>
#include <animation/IAnimationBody.h>
#include <animation/RemoteAnimationComponent.h>
#include <animation/ReplayState.h>
#include <copy/Animation.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <properties/LockService.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const LockService& acLocks) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
    , m_locks(acLocks)
{
    Listen<KillMoveAskEvent, &KillMoveService::OnAsk>(m_connections, aDispatcher, this);
    Listen<LockChangedEvent, &KillMoveService::OnLock>(m_connections, aDispatcher, this);
    Listen<CopyKilledByClipEvent, &KillMoveService::OnBlow>(m_connections, aDispatcher, this);
    Listen<ActorLeftKillMoveEvent, &KillMoveService::OnLeft>(m_connections, aDispatcher, this);
}

// Start: a local kill move was deferred in StartPair (32803); ask the host for Lock(kKillMove) before playing it.
void KillMoveService::OnAsk(const KillMoveAskEvent& acEvent) noexcept
{
    const ActionEvent& cAction = acEvent.Action;
    if (cAction.TargetEventName.empty() || !ReplayState::EntersKillMove(cAction.EventName) || !m_world.GetTransport().IsConnected())
        return;
    const auto cAttackerId = Utils::GetSessionIdByFormId(cAction.ActorId);
    const auto cVictimId = Utils::GetSessionIdByFormId(cAction.TargetId);
    if (!cAttackerId || !cVictimId || !Own(*cAttackerId))
        return;
    // A second swing in a pair that is already locked: leave it alone.
    if (const ActorLock* cpLock = m_locks.Started(*cAttackerId, Payloads::Lock::kKillMove); cpLock && cpLock->With == *cVictimId)
        return;
    LockRequest request;
    request.Kind = Payloads::Lock::kKillMove;
    request.Starter = *cAttackerId;
    request.Partner = *cVictimId;
    request.Tick = cAction.Tick;
    request.Action = cAction;
    request.Action.TargetId = 0;
    m_world.GetTransport().Send(request);
}

// Granted (Set): start the deferred kill move on our actor and allow a copy victim to die by its clip.
// Over (!Set): disallow clip death on the victim copy.
void KillMoveService::OnLock(const LockChangedEvent& acEvent) noexcept
{
    if (acEvent.Entry.Kind != Payloads::Lock::kKillMove || acEvent.Actor != acEvent.Entry.Starter)
        return;
    const auto cAttacker = Own(acEvent.Actor);
    if (!cAttacker)
        return;
    if (const auto cVictim = Copy(acEvent.Entry.With))
    {
        m_actorBridge.AllowKillMoveDeath(*cVictim, acEvent.Set);
        spdlog::debug("Kill move of {:X} on {:X} {}", acEvent.Actor, acEvent.Entry.With, acEvent.Set ? "granted" : "over");
    }
    else if (acEvent.Set)
        spdlog::debug("Kill move of {:X} on {:X} granted, victim owned here or absent", acEvent.Actor, acEvent.Entry.With);
    if (!acEvent.Set)
        return;
    const uint32_t cPartnerForm = Utils::GetFormIdBySessionId(acEvent.Entry.With);
    if (cPartnerForm && m_actorBridge.ActorStartPair(*cAttacker, cPartnerForm, acEvent.Entry.Action))
        return;
    // Attacker or victim could not start the pair (died/ragdolled during the round trip): release the lock.
    if (m_world.GetTransport().IsConnected())
    {
        LockEndRequest end;
        end.Kind = Payloads::Lock::kKillMove;
        end.Starter = acEvent.Actor;
        m_world.GetTransport().Send(end);
    }
}

// Blow: the victim's copy died by its clip here while this game's actor holds Lock(kKillMove) with it.
void KillMoveService::OnBlow(const CopyKilledByClipEvent& acEvent) noexcept
{
    const auto cVictimId = Utils::GetSessionIdByFormId(acEvent.FormId);
    const auto cKillerId = Utils::GetSessionIdByFormId(acEvent.KillerFormId);
    if (!cVictimId || !cKillerId || !Own(*cKillerId))
        return;
    const ActorLock* cpLock = m_locks.Started(*cKillerId, Payloads::Lock::kKillMove);
    if (!cpLock || cpLock->With != *cVictimId)
        return;
    spdlog::debug("Kill move of {:X} on {:X}: blow reported", *cKillerId, *cVictimId);
    ActorKillRequest request;
    request.Id = *cVictimId;
    request.KillerId = *cKillerId;
    m_world.GetTransport().Send(request);
    m_world.ctx().at<BodyService>().ClaimRagdoll(*cVictimId, m_world.GetTick());
}

// Over: attacker left its kill move clip; tell the host.
void KillMoveService::OnLeft(const ActorLeftKillMoveEvent& acEvent) noexcept
{
    if (!m_world.GetTransport().IsConnected() || !Own(acEvent.SessionId))
        return;
    LockEndRequest request;
    request.Kind = Payloads::Lock::kKillMove;
    request.Starter = acEvent.SessionId;
    m_world.GetTransport().Send(request);
}

std::optional<OwnedActor> KillMoveService::Own(uint32_t aSessionId) const noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    return cFormId ? m_actorBridge.Own(cFormId) : std::nullopt;
}

std::optional<CopyActor> KillMoveService::Copy(uint32_t aSessionId) const noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aSessionId);
    return cFormId ? m_actorBridge.Copy(cFormId) : std::nullopt;
}

CopyAnimation::PairStart CopyKillMove::Update(World& aWorld, const CopyActor& acCopy, RemoteAnimationComponent& aAnim, uint64_t aTick) noexcept
{
    auto& actors = aWorld.ctx().at<IActorBridge&>();
    const auto& cLocks = aWorld.ctx().at<LockService>();
    const uint32_t cFormId = acCopy.FormId();
    const uint32_t cActorId = Utils::GetSessionIdByFormId(cFormId).value_or(0);
    const ActorLock* cpLock = cLocks.Started(cActorId, Payloads::Lock::kKillMove);
    if (!cpLock || cpLock->Tick > aTick || cpLock->Tick == aAnim.KillMoveTick)
    {
        // Lock over: its end is its own KillMoveEnd (42871) while its pair plays; with no pair it is ended here.
        const ActorStateFields cFields = actors.GetActorStateFields(cFormId);
        if (cFields.InKillMove && !cFields.InPair && !cFields.Dead && !cLocks.Get(cActorId, Payloads::Lock::kKillMove))
            actors.CopyLeaveKillMove(acCopy);
        return CopyAnimation::PairStart::kDone;
    }

    const uint32_t cPartnerId = Utils::GetFormIdBySessionId(cpLock->With);
    const auto& cBody = aWorld.ctx().at<IAnimationBody&>();
    if (const auto cOwn = cPartnerId ? actors.Own(cPartnerId) : std::nullopt)
    {
        if (!cBody.IsMount(cPartnerId))
        {
            if (CopyAnimation::StartLocalPair(aWorld, acCopy, *cOwn, aAnim, cpLock->Action) == CopyAnimation::PairStart::kWaiting)
                return CopyAnimation::PairStart::kWaiting;
        }
        aAnim.KillMoveTick = cpLock->Tick;
        return CopyAnimation::PairStart::kDone;
    }
    // Two copies: no pair plays here, so each is put in its kill move, the partner with its killer.
    if (actors.IsActorDead(cFormId) || !actors.ActorHas3D(cFormId))
        return CopyAnimation::PairStart::kDone;
    aAnim.KillMoveTick = cpLock->Tick;
    if (!cBody.InKillMove(cFormId))
        actors.CopyEnterKillMove(acCopy, 0);
    const auto cPartner = cPartnerId ? actors.Copy(cPartnerId) : std::nullopt;
    if (cPartner && !actors.IsActorDead(cPartnerId) && !cBody.InKillMove(cPartnerId))
        actors.CopyEnterKillMove(*cPartner, cFormId);
    return CopyAnimation::PairStart::kDone;
}
