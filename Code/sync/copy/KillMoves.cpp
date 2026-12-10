#include <copy/KillMoves.h>

#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <Values/ActionEvent.h>
#include <actorstate/ActorLeftKillMoveEvent.h>
#include <animation/IAnimationBody.h>
#include <animation/RemoteAnimationComponent.h>
#include <animation/ReplayState.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <copy/Animation.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <properties/LockService.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const LockService& acLocks) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
    , m_locks(acLocks)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<NotifyLockRefused, &KillMoveService::OnRefused>(m_connections, aDispatcher, this);
    Listen<LockChangedEvent, &KillMoveService::OnLock>(m_connections, aDispatcher, this);
    Listen<CopyKilledByClipEvent, &KillMoveService::OnBlow>(m_connections, aDispatcher, this);
    Listen<ActorLeftKillMoveEvent, &KillMoveService::OnLeft>(m_connections, aDispatcher, this);
}

// Start: every kill move this game's own actor starts asks for Busy, whoever owns the victim (32803 -> 38949).
void KillMoveService::OnAction(const ActionEvent& acAction) noexcept
{
    if (acAction.TargetEventName.empty() || !ReplayState::EntersKillMove(acAction.EventName) || !m_world.GetTransport().IsConnected())
        return;
    const auto cAttackerId = Utils::GetSessionIdByFormId(acAction.ActorId);
    const auto cVictimId = Utils::GetSessionIdByFormId(acAction.TargetId);
    if (!cAttackerId || !cVictimId || !Own(*cAttackerId))
        return;
    // A second swing in a pair that is already locked: leave it alone.
    if (const ActorLock* cpLock = m_locks.Started(*cAttackerId, Payloads::Lock::kKillMove); cpLock && cpLock->With == *cVictimId)
        return;
    LockRequest request;
    request.Kind = Payloads::Lock::kKillMove;
    request.Starter = *cAttackerId;
    request.Partner = *cVictimId;
    request.Tick = acAction.Tick;
    request.Action = acAction;
    request.Action.TargetId = 0;
    m_world.GetTransport().Send(request);
}

// Denied: yield the pair, and if the victim cannot pair and is alive, try a plain swing once (42350).
void KillMoveService::OnRefused(const NotifyLockRefused& acMessage) noexcept
{
    if (acMessage.Kind != Payloads::Lock::kKillMove)
        return;
    const auto cAttacker = Own(acMessage.Starter);
    if (!cAttacker)
        return;
    spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", acMessage.Starter, acMessage.Partner, acMessage.Why);
    const uint32_t cVictimForm = Utils::GetFormIdBySessionId(acMessage.Partner);
    if (cVictimForm && m_actorBridge.ActorExists(cVictimForm))
        m_actorBridge.ActorYieldPair(*cAttacker, cVictimForm);
    const bool cSwing = acMessage.Why == Payloads::Lock::kNotAllowed && (!cVictimForm || !m_actorBridge.IsActorDead(cVictimForm));
    if (cSwing && m_actorBridge.ActorPerformPlainly(*cAttacker, acMessage.Detail))
        spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acMessage.Starter, acMessage.Detail);
}

// Granted (Set) and Over (cleared): allow or disallow the victim's copy dying by its clip here.
void KillMoveService::OnLock(const LockChangedEvent& acEvent) noexcept
{
    if (acEvent.Entry.Kind != Payloads::Lock::kKillMove || acEvent.Actor != acEvent.Entry.Starter || !Own(acEvent.Actor))
        return;
    if (const auto cVictim = Copy(acEvent.Entry.With))
    {
        m_actorBridge.AllowKillMoveDeath(*cVictim, acEvent.Set);
        spdlog::debug("Kill move of {:X} on {:X} {}", acEvent.Actor, acEvent.Entry.With, acEvent.Set ? "granted" : "over");
    }
    else if (acEvent.Set)
        spdlog::debug("Kill move of {:X} on {:X} granted, but victim's copy is not here", acEvent.Actor, acEvent.Entry.With);
}

// Blow: the victim's copy died by its clip here while this game's actor is Busy(kKillMove) with it.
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

namespace
{
// A yielded pair's clip has to leave before the pair that won can start: false while it has not.
bool FinishYielded(World& aWorld, const CopyActor& acCopy) noexcept
{
    auto& body = aWorld.ctx().at<IAnimationBody&>();
    const uint32_t cFormId = acCopy.FormId();
    uint8_t& pairStops = body.PairStops(acCopy);
    if (!pairStops)
        return true;
    --pairStops;
    if (ReplayState::ResendPairStop(1, body.InKillMove(cFormId), body.InPairClip(cFormId)))
        body.StopPairClip(cFormId);
    // A copy's bIsSynced outlasts its clip: only the local player's own clip holds the winner's pair back.
    const uint32_t cPlayer = body.ClashPartner(cFormId);
    if (body.Exists(cPlayer) && ReplayState::ResendPairStop(1, body.InKillMove(cPlayer), body.InPairClip(cPlayer)))
    {
        body.StopPairClip(cPlayer);
        return !pairStops;
    }
    return true;
}
} // namespace

CopyAnimation::PairStart CopyKillMove::Update(World& aWorld, const CopyActor& acCopy, RemoteAnimationComponent& aAnim, uint64_t aTick) noexcept
{
    if (!FinishYielded(aWorld, acCopy))
        return CopyAnimation::PairStart::kWaiting;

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
            if (CopyAnimation::StartLocalPair(aWorld, acCopy, *cOwn, aAnim, cpLock->Action, true) == CopyAnimation::PairStart::kWaiting)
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
