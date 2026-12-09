#include <copy/KillMoves.h>

#include <ports/IActorBridge.h>
#include <core/DisconnectedEvent.h>
#include <core/UpdateEvent.h>
#include <animation/ReplayState.h>
#include <Structs/CharacterMessages.h>
#include <copy/HandOver/ClaimService.h>
#include <core/SessionIds.h>
#include <Structs/ActionEvent.h>
#include <core/World.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &KillMoveService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &KillMoveService::OnDisconnected>(m_connections, aDispatcher, this);
}

// An accepted action of this game's own actor with a target event: 32803 started a pair (38949). A kill move on an
// actor of another game is borrowed at once; the pair plays on meanwhile.
void KillMoveService::OnAction(const ActionEvent& acAction) noexcept
{
    if (acAction.TargetEventName.empty() || !ReplayState::EntersKillMove(acAction.EventName))
        return;
    const auto cAttacker = m_actorBridge.Own(acAction.ActorId);
    const auto cAttackerId = Utils::GetSessionIdByFormId(acAction.ActorId);
    const auto cVictimId = Utils::GetSessionIdByFormId(acAction.TargetId);
    // Mine on a copy that is here: both mine needs no claim, and a victim gone since the action has none to make.
    if (!cAttacker || !cAttackerId || !cVictimId || !m_actorBridge.Copy(acAction.TargetId))
        return;
    // Both locked, neither taken: the victim's own game plays its half and kills it.
    const Lease::Target cLockAttacker{.SessionId = *cAttackerId, .Take = false};
    const Lease::Target cLockVictim{.SessionId = *cVictimId, .Take = false};
    auto lease = m_world.ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *cAttacker, acAction.Tick, {cLockAttacker, cLockVictim});
    // None (no session, or a pair already borrowed): nothing to follow.
    if (lease.GetState() != Lease::State::kEnded)
        m_moves.push_back({std::move(lease), {*cAttackerId, acAction.ActorId}, acAction.TargetId, acAction.ActionId});
}

std::optional<OwnedActor> KillMoveService::Find(const KillMoveAttacker& acAttacker) const noexcept
{
    return Utils::GetSessionIdByFormId(acAttacker.FormId) == acAttacker.SessionId ? m_actorBridge.Own(acAttacker.FormId) : std::nullopt;
}

void KillMoveService::EndPair(const Move& acMove) noexcept
{
    if (const auto cAttacker = Find(acMove.Attacker))
        m_actorBridge.ActorYieldPair(*cAttacker, acMove.VictimFormId);
}

bool KillMoveService::Run(Move& aMove) noexcept
{
    switch (aMove.Claim.GetState())
    {
    case Lease::State::kPending:
        return false; // the pair plays on
    case Lease::State::kRefused:
        spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", aMove.Attacker.FormId, aMove.VictimFormId, aMove.Claim.Refusal());
        EndPair(aMove);
        // A victim that cannot pair gets the engine's own fallback, a plain swing (42350); a dead one nothing. One in
        // another claim (crossed kill moves): the blow is dropped.
        if (aMove.Claim.Refusal() == Payloads::Claim::kCannotTake && !m_actorBridge.IsActorDead(aMove.VictimFormId))
            m_swings.Add(aMove.Attacker, aMove.ActionId, m_world.GetTick());
        return true;
    case Lease::State::kHeld:
    {
        // Done once this game's own actor left its kill move.
        const auto cActor = m_actorBridge.GetActorStateFields(aMove.Attacker.FormId);
        return !cActor.InKillMove && !cActor.InPair;
    }
    case Lease::State::kEnded:
        return true;
    }
    return true;
}

void KillMoveService::OnUpdate(const UpdateEvent&) noexcept
{
    // A move that is over leaves the list: its lease, let go, gives its members back.
    std::erase_if(m_moves, [this](Move& aMove) { return Run(aMove); });
    m_swings.Run([this](const PlainSwings::Swing& acSwing) { return RunSwing(acSwing); });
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

void KillMoveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_moves.clear();
    m_swings.Clear();
}
