#include <copy/KillMoves.h>

#include <animation/ReplayState.h>
#include <characters/ActorDeathChangeEvent.h>
#include <copy/Holds/HoldService.h>
#include <core/DisconnectedEvent.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <core/UpdateEvent.h>
#include <core/World.h>
#include <Messages/ActorStateMessages.h>
#include <Messages/CharacterMessages.h>
#include <physics/BodyService.h>
#include <ports/IActorBridge.h>
#include <Values/ActionEvent.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<HoldEvent, &KillMoveService::OnHold>(m_connections, aDispatcher, this);
    Listen<ActorDeathChangeEvent, &KillMoveService::OnDeath>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &KillMoveService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<NotifyActorKill, &KillMoveService::OnActorKill>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &KillMoveService::OnDisconnected>(m_connections, aDispatcher, this);
}

// An accepted action of this game's own actor with a target event: 32803 started a pair (38949). A kill move on an
// actor of another game asks for its hold at once; the pair plays on meanwhile.
void KillMoveService::OnAction(const ActionEvent& acAction) noexcept
{
    if (acAction.TargetEventName.empty() || !ReplayState::EntersKillMove(acAction.EventName))
        return;
    const auto cAttacker = m_actorBridge.Own(acAction.ActorId);
    const auto cAttackerId = Utils::GetSessionIdByFormId(acAction.ActorId);
    const auto cVictimId = Utils::GetSessionIdByFormId(acAction.TargetId);
    // Mine on a copy that is here: both mine needs no hold, and a victim gone since the action has none to make.
    if (!cAttacker || !cAttackerId || !cVictimId || !m_actorBridge.Copy(acAction.TargetId))
        return;
    // A second swing in a pair that runs: its move is kept already.
    if (std::ranges::any_of(m_moves, [&](const KillMove& acMove) { return acMove.Attacker.SessionId == *cAttackerId && acMove.VictimId == *cVictimId; }))
        return;
    auto hold = m_world.ctx().at<HoldService>().Ask(Payloads::Hold::kKillMove, *cAttacker, acAction.Tick,
                                                    {{.ActorId = *cAttackerId, .Take = false}, {.ActorId = *cVictimId, .Take = false}});
    // None (no session): nothing to follow.
    if (hold.GetState() != Hold::State::kEnded)
        m_moves.push_back({std::move(hold), {*cAttackerId, acAction.ActorId}, *cVictimId, acAction.TargetId, acAction.ActionId, false});
}

void KillMoveService::OnHold(const HoldEvent& acEvent) noexcept
{
    const auto cMove = std::ranges::find_if(m_moves, [&](const KillMove& acMove) { return acMove.Held.Is(acEvent.Heard); });
    if (cMove == m_moves.end())
        return;
    switch (cMove->Held.GetState())
    {
    case Hold::State::kHeld:
        if (const auto cCopy = m_actorBridge.Copy(cMove->VictimFormId))
            m_actorBridge.CopyDiesByItsClip(*cCopy, true);
        return;
    case Hold::State::kRefused:
        Refused(*cMove);
        break;
    case Hold::State::kPending:
    case Hold::State::kEnded: // the host ended it: a member gone
        break;
    }
    m_moves.erase(cMove);
}

// The pair ends here. A victim that cannot pair gets the engine's own fallback, a plain swing (42350); a dead one
// nothing; one in another hold (crossed kill moves), its blow dropped.
void KillMoveService::Refused(const KillMove& acMove) noexcept
{
    spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", acMove.Attacker.FormId, acMove.VictimFormId, acMove.Held.Refusal());
    if (const auto cAttacker = Find(acMove.Attacker))
        m_actorBridge.ActorYieldPair(*cAttacker, acMove.VictimFormId);
    if (acMove.Held.Refusal() == Payloads::Hold::kCannotTake && !m_actorBridge.IsActorDead(acMove.VictimFormId))
        m_swings.Add(acMove.Attacker, acMove.ActionId, m_world.GetTick());
}

// A held move's victim's copy died by its clip here: that is its death on every game, and its ragdoll this game's.
void KillMoveService::OnDeath(const ActorDeathChangeEvent& acEvent) noexcept
{
    if (acEvent.Resurrected || acEvent.Reanimated)
        return;
    const auto cMove = std::ranges::find_if(m_moves, [&](const KillMove& acMove) {
        return acMove.Held.GetState() == Hold::State::kHeld && !acMove.Reported && acMove.VictimFormId == acEvent.FormId;
    });
    if (cMove == m_moves.end())
        return;
    cMove->Reported = true;
    ActorKillRequest request;
    request.Id = cMove->VictimId;
    request.KillerId = cMove->Attacker.SessionId;
    m_world.GetTransport().Send(request);
    m_world.ctx().at<BodyService>().TakeRagdoll(cMove->VictimId, m_world.GetTick());
}

void KillMoveService::OnUpdate(const UpdateEvent&) noexcept
{
    // An answered move is over once its attacker left its clip (the engine has no event for it): its hold is let go.
    std::erase_if(m_moves, [this](const KillMove& acMove) {
        const auto cActor = m_actorBridge.GetActorStateFields(acMove.Attacker.FormId);
        return acMove.Held.GetState() != Hold::State::kPending && !cActor.InKillMove && !cActor.InPair;
    });
    m_swings.Run([this](const PlainSwings::Swing& acSwing) { return RunSwing(acSwing); });
}

std::optional<OwnedActor> KillMoveService::Find(const KillMoveAttacker& acAttacker) const noexcept
{
    return Utils::GetSessionIdByFormId(acAttacker.FormId) == acAttacker.SessionId ? m_actorBridge.Own(acAttacker.FormId) : std::nullopt;
}

bool KillMoveService::RunSwing(const PlainSwings::Swing& acSwing) noexcept
{
    const auto cActor = Find(acSwing.By);
    const auto cState = m_actorBridge.GetActorStateFields(acSwing.By.FormId);
    switch (PlainSwings::Next(acSwing, m_world.GetTick(), cActor.has_value(), cState.InPair || cState.InKillMove))
    {
    case PlainSwings::Step::kWait:
        return false;
    case PlainSwings::Step::kGiveUp:
        spdlog::info("Kill move refused: {:X} never swung plainly (in pair {}, in kill move {})", acSwing.By.FormId, cState.InPair, cState.InKillMove);
        return true;
    case PlainSwings::Step::kSwing:
        if (!cActor || !m_actorBridge.ActorPerformPlainly(*cActor, acSwing.ActionId)) // Next saw it here
            return false;
        spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acSwing.By.FormId, acSwing.ActionId);
        return true;
    }
    return true;
}

// The holder's game killed this game's actor: it dies here at once (in its kill move as its clip's end would, 38614).
void KillMoveService::OnActorKill(const NotifyActorKill& acMessage) noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(acMessage.Id);
    if (const auto cOwn = cFormId ? m_actorBridge.Own(cFormId) : std::nullopt)
        m_actorBridge.ActorDieBy(*cOwn, Utils::GetFormIdBySessionId(acMessage.KillerId));
}

void KillMoveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_moves.clear();
    m_swings.Clear();
}
