#include <combat/KillMoveService.h>

#include <ports/IActorBridge.h>
#include <core/DisconnectedEvent.h>
#include <core/UpdateEvent.h>
#include <animation/ReplayState.h>
#include <Structs/CharacterMessages.h>
#include <characters/ClaimService.h>
#include <core/SessionIds.h>
#include <Structs/ActionEvent.h>
#include <core/World.h>

namespace
{
constexpr uint64_t cSwingWaitMs = 2000; // a yielded clip that never leaves: no plain swing
}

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
    // Its attacker locked (in one pair at a time); an NPC victim taken, its death the host's (its deferred kill kept); a
    // player victim never changes owner.
    const bool cNpc = !m_actorBridge.IsOtherPlayer(acAction.TargetId);
    auto lease = m_world.ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *cAttacker, acAction.Tick, {{*cAttackerId, false, false}, {*cVictimId, cNpc, cNpc}});
    // None (no session, or a pair already borrowed): nothing to follow.
    if (lease.GetState() != Lease::State::kEnded)
        m_moves.push_back({std::move(lease), *cAttackerId, acAction.ActorId, acAction.TargetId, acAction.ActionId, cNpc});
}

std::optional<OwnedActor> KillMoveService::Attacker(uint32_t aSessionId, uint32_t aFormId) const noexcept
{
    return Utils::GetSessionIdByFormId(aFormId) == aSessionId ? m_actorBridge.Own(aFormId) : std::nullopt;
}

void KillMoveService::EndPair(const Move& acMove) noexcept
{
    if (const auto cAttacker = Attacker(acMove.ActorId, acMove.ActorFormId))
        m_actorBridge.ActorYieldPair(*cAttacker, acMove.VictimFormId);
}

bool KillMoveService::Run(Move& aMove) noexcept
{
    switch (aMove.Claim.GetState())
    {
    case Lease::State::kPending:
        return false; // the pair plays on
    case Lease::State::kRefused:
        spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", aMove.ActorFormId, aMove.VictimFormId, aMove.Claim.Refusal());
        EndPair(aMove);
        // A victim that cannot pair gets the engine's own fallback, a plain swing (42350); a dead one nothing. One in
        // another claim (crossed kill moves): the blow is dropped.
        if (aMove.Claim.Refusal() == Payloads::Claim::kCannotTake && !m_actorBridge.IsActorDead(aMove.VictimFormId))
            m_swings.push_back({aMove.ActorId, aMove.ActorFormId, aMove.ActionId, m_world.GetTick() + cSwingWaitMs});
        return true;
    case Lease::State::kHeld:
    {
        // Not taken here (a player's summon, or gone): the pair ends.
        if (aMove.Npc && !aMove.Claim.Taken())
        {
            spdlog::warn("Kill move of {:X} on {:X} granted, but its victim is not this game's: ended here", aMove.ActorFormId, aMove.VictimFormId);
            EndPair(aMove);
            return true;
        }
        const auto cActor = m_actorBridge.GetActorStateFields(aMove.ActorFormId);
        const auto cVictim = m_actorBridge.GetActorStateFields(aMove.VictimFormId);
        const bool cKilled = aMove.Npc && m_actorBridge.ActorKillCounted(aMove.VictimFormId);
        const bool cQueued = aMove.Npc && m_actorBridge.ActorKillQueued(aMove.VictimFormId);
        if (!ReplayState::PairDone(aMove.Npc, cKilled, cQueued, cVictim.InKillMove || cVictim.InPair, cActor.InKillMove || cActor.InPair))
            return false;
        aMove.Claim.Killed(cKilled);
        return true;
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
    std::erase_if(m_swings, [&](const Swing& acSwing) {
        const auto cState = m_actorBridge.GetActorStateFields(acSwing.FormId);
        const auto cActor = Attacker(acSwing.ActorId, acSwing.FormId);
        if (m_world.GetTick() > acSwing.Until || !cActor)
        {
            spdlog::info("Kill move refused: {:X} never swung plainly (in pair {}, in kill move {})", acSwing.FormId, cState.InPair, cState.InKillMove);
            return true;
        }
        if (cState.InPair || cState.InKillMove || !m_actorBridge.ActorPerformPlainly(*cActor, acSwing.ActionId))
            return false;
        spdlog::info("Kill move refused: {:X} swings plainly (action {:X})", acSwing.FormId, acSwing.ActionId);
        return true;
    });
}

void KillMoveService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_moves.clear();
    m_swings.clear();
}
