#include <copy/KillMoves.h>

#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <Values/ActionEvent.h>
#include <actorstate/ActorLeftKillMoveEvent.h>
#include <animation/ReplayState.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <properties/BusyService.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge, const BusyService& acBusy) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
    , m_busy(acBusy)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<NotifyBusyRefused, &KillMoveService::OnRefused>(m_connections, aDispatcher, this);
    Listen<BusyChangedEvent, &KillMoveService::OnBusy>(m_connections, aDispatcher, this);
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
    if (const Busy* cpBusy = m_busy.Get(*cAttackerId, Payloads::Busy::kKillMove); cpBusy && cpBusy->Starter == *cAttackerId && cpBusy->With == *cVictimId)
        return;
    BusyRequest request;
    request.Kind = Payloads::Busy::kKillMove;
    request.Starter = *cAttackerId;
    request.Partner = *cVictimId;
    request.Tick = acAction.Tick;
    request.Detail = acAction.ActionId;
    request.Action = acAction;
    request.Action.TargetId = 0;
    m_world.GetTransport().Send(request);
}

// Denied: yield the pair, and if the victim cannot pair and is alive, try a plain swing once (42350).
void KillMoveService::OnRefused(const NotifyBusyRefused& acMessage) noexcept
{
    if (acMessage.Kind != Payloads::Busy::kKillMove)
        return;
    const auto cAttacker = Own(acMessage.Starter);
    if (!cAttacker)
        return;
    spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", acMessage.Starter, acMessage.Partner, acMessage.Why);
    const uint32_t cVictimForm = Utils::GetFormIdBySessionId(acMessage.Partner);
    if (cVictimForm && m_actorBridge.ActorExists(cVictimForm))
        m_actorBridge.ActorYieldPair(*cAttacker, cVictimForm);
    const bool cSwing = acMessage.Why == Payloads::Busy::kCannotPair && (!cVictimForm || !m_actorBridge.IsActorDead(cVictimForm));
    if (cSwing && m_actorBridge.ActorPerformPlainly(*cAttacker, acMessage.Detail))
        spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acMessage.Starter, acMessage.Detail);
}

// Granted (Set) and Over (cleared): allow or disallow the victim's copy dying by its clip here.
void KillMoveService::OnBusy(const BusyChangedEvent& acEvent) noexcept
{
    if (acEvent.Entry.Kind != Payloads::Busy::kKillMove || acEvent.Actor != acEvent.Entry.Starter || !Own(acEvent.Actor))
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
    const Busy* cpBusy = m_busy.Get(*cKillerId, Payloads::Busy::kKillMove);
    if (!cpBusy || cpBusy->Starter != *cKillerId || cpBusy->With != *cVictimId)
        return;
    spdlog::debug("Kill move of {:X} on {:X}: blow reported", *cKillerId, *cVictimId);
    ActorKillRequest request;
    request.Id = *cVictimId;
    request.KillerId = *cKillerId;
    m_world.GetTransport().Send(request);
    m_world.ctx().at<BodyService>().TakeRagdoll(*cVictimId, m_world.GetTick());
}

// Over: attacker left its kill move clip; tell the host.
void KillMoveService::OnLeft(const ActorLeftKillMoveEvent& acEvent) noexcept
{
    if (!m_world.GetTransport().IsConnected() || !Own(acEvent.SessionId))
        return;
    BusyEndRequest request;
    request.Kind = Payloads::Busy::kKillMove;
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
