#include <copy/KillMoves.h>

#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <Values/ActionEvent.h>
#include <actorstate/ActorLeftKillMoveEvent.h>
#include <animation/GraphStream.h>
#include <animation/IAnimationBody.h>
#include <animation/RemoteAnimationComponent.h>
#include <animation/ReplayState.h>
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
    // A second swing in a pair that is already busy: leave it alone.
    if (const ActorLock* cpLock = m_locks.Get(*cAttackerId, Payloads::Lock::kKillMove); cpLock && cpLock->Starter == *cAttackerId && cpLock->With == *cVictimId)
        return;
    LockRequest request;
    request.Kind = Payloads::Lock::kKillMove;
    request.Starter = *cAttackerId;
    request.Partner = *cVictimId;
    request.Tick = acAction.Tick;
    request.Detail = acAction.ActionId;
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
    const bool cSwing = acMessage.Why == Payloads::Lock::kCannotPair && (!cVictimForm || !m_actorBridge.IsActorDead(cVictimForm));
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
    const ActorLock* cpLock = m_locks.Get(*cKillerId, Payloads::Lock::kKillMove);
    if (!cpLock || cpLock->Starter != *cKillerId || cpLock->With != *cVictimId)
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
// The Busy(kKillMove) this copy starts, its tick due on the copy's clock.
const ActorLock* StartedBy(const World& acWorld, uint32_t aFormId, uint64_t aTick) noexcept
{
    const uint32_t cActorId = Utils::GetSessionIdByFormId(aFormId).value_or(0);
    const ActorLock* cpLock = acWorld.ctx().at<LockService>().Get(cActorId, Payloads::Lock::kKillMove);
    return cpLock && cpLock->Starter == cActorId && cpLock->Tick <= aTick ? cpLock : nullptr;
}

// The real pair with this game's own actor: off its stream, its graph ready, the partner out of any other pair.
bool StartPairWithOwn(World& aWorld, const CopyActor& acCopy, const OwnedActor& acOwn, RemoteAnimationComponent& aAnim, const ActorLock& acLocks) noexcept
{
    auto& body = aWorld.ctx().at<IAnimationBody&>();
    auto& streams = aWorld.GetGraphStreams();
    if (streams.OnStream(acCopy.FormId()))
    {
        streams.HoldUntilPoint(acCopy.FormId(), acLocks.Tick);
        return false;
    }
    if (!body.GraphReady(acCopy.FormId()))
        return false;
    if (body.InKillMove(acOwn.FormId()))
    {
        spdlog::debug("{:X}'s pair yields to {:X}'s '{}', the host's busy", acOwn.FormId(), acCopy.FormId(), acLocks.Action.EventName);
        body.YieldPair(acCopy, acOwn);
        return false;
    }
    ActionEvent action = acLocks.Action;
    action.TargetId = acOwn.FormId();
    if (body.StartPair(acCopy, acOwn, action))
    {
        aAnim.LastRanAction = action;
        body.SetLatestAnimation(acCopy, action);
    }
    aAnim.KillMoveTick = acLocks.Tick;
    return true;
}
} // namespace

bool CopyKillMove::Due(const World& acWorld, uint32_t aFormId, const RemoteAnimationComponent& acAnim, uint64_t aTick) noexcept
{
    const ActorLock* cpLock = StartedBy(acWorld, aFormId, aTick);
    return cpLock && cpLock->Tick != acAnim.KillMoveTick;
}

bool CopyKillMove::Follow(World& aWorld, const CopyActor& acCopy, RemoteAnimationComponent& aAnim, uint64_t aTick) noexcept
{
    auto& actors = aWorld.ctx().at<IActorBridge&>();
    const uint32_t cFormId = acCopy.FormId();
    if (!CopyKillMove::Due(aWorld, cFormId, aAnim, aTick))
    {
        // Busy over: its end is its own KillMoveEnd (42871) while its pair plays; with no pair it is ended here.
        const ActorStateFields cFields = actors.GetActorStateFields(cFormId);
        const uint32_t cActorId = Utils::GetSessionIdByFormId(cFormId).value_or(0);
        if (cFields.InKillMove && !cFields.InPair && !cFields.Dead && !aWorld.ctx().at<LockService>().Get(cActorId, Payloads::Lock::kKillMove))
            actors.CopyLeaveKillMove(acCopy);
        return true;
    }
    const ActorLock& cLock = *StartedBy(aWorld, cFormId, aTick);
    const uint32_t cPartnerId = Utils::GetFormIdBySessionId(cLock.With);
    const auto& cBody = aWorld.ctx().at<IAnimationBody&>();
    if (const auto cOwn = cPartnerId ? actors.Own(cPartnerId) : std::nullopt)
    {
        if (!cBody.IsMount(cPartnerId))
            return StartPairWithOwn(aWorld, acCopy, *cOwn, aAnim, cLock);
        aAnim.KillMoveTick = cLock.Tick;
        return true;
    }
    // Two copies: no pair plays here, so each is put in its kill move, the partner with its killer.
    if (actors.IsActorDead(cFormId) || !actors.ActorHas3D(cFormId))
        return true;
    aAnim.KillMoveTick = cLock.Tick;
    if (!cBody.InKillMove(cFormId))
        actors.CopyEnterKillMove(acCopy, 0);
    const auto cPartner = cPartnerId ? actors.Copy(cPartnerId) : std::nullopt;
    if (cPartner && !actors.IsActorDead(cPartnerId) && !cBody.InKillMove(cPartnerId))
        actors.CopyEnterKillMove(*cPartner, cFormId);
    return true;
}

bool CopyKillMove::FinishYielded(World& aWorld, const CopyActor& acCopy) noexcept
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
