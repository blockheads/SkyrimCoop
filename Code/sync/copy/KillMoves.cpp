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
#include <physics/BodyService.h>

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
    const auto cVictim = m_actorBridge.IsOtherPlayer(acAction.TargetId) ? KillMoveVictim::kPlayer : KillMoveVictim::kNpc;
    const Lease::Target cLockAttacker{.SessionId = *cAttackerId, .Take = false};
    const Lease::Target cClaimVictim{.SessionId = *cVictimId, .Take = cVictim == KillMoveVictim::kNpc};
    auto lease = m_world.ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *cAttacker, acAction.Tick, {cLockAttacker, cClaimVictim});
    // None (no session, or a pair already borrowed): nothing to follow.
    if (lease.GetState() != Lease::State::kEnded)
        m_moves.push_back({std::move(lease), {*cAttackerId, acAction.ActorId}, acAction.TargetId, acAction.ActionId, cVictim});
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
        const bool cTaken = aMove.Victim == KillMoveVictim::kNpc;
        // Not taken here (a player's summon, or gone): the pair ends.
        if (cTaken && !aMove.Claim.Taken())
        {
            spdlog::warn("Kill move of {:X} on {:X} granted, but its victim is not this game's: ended here", aMove.Attacker.FormId, aMove.VictimFormId);
            EndPair(aMove);
            return true;
        }
        if (aMove.DiedAt)
            return KeepCorpse(aMove);
        const auto cActor = m_actorBridge.GetActorStateFields(aMove.Attacker.FormId);
        const auto cVictim = m_actorBridge.GetActorStateFields(aMove.VictimFormId);
        const bool cQueued = cTaken && m_actorBridge.ActorKillQueued(aMove.VictimFormId);
        if (!ReplayState::PairDone(cTaken, cVictim.Dead, cQueued, cVictim.InKillMove || cVictim.InPair, cActor.InKillMove || cActor.InPair))
            return false;
        // A victim that lived goes back now; a dead one is kept until it rests, its attacker's lock ending with the pair.
        if (!cTaken || !cVictim.Dead)
            return true;
        aMove.DiedAt = m_world.GetTick();
        if (const auto cAttackerId = Utils::GetSessionIdByFormId(aMove.Attacker.FormId))
            aMove.Claim.Release(*cAttackerId);
        return KeepCorpse(aMove);
    }
    case Lease::State::kEnded:
        return true;
    }
    return true;
}

bool KillMoveService::KeepCorpse(Move& aMove) noexcept
{
    // Gone from this game (unloaded, deleted) or alive again: back as it is.
    if (!m_actorBridge.ActorExists(aMove.VictimFormId) || !m_actorBridge.IsActorDead(aMove.VictimFormId))
        return true;
    auto rests = KeptCorpse::RestOf(m_actorBridge.ReadActorRagdoll(aMove.VictimFormId), aMove.Still, m_world.GetTick());
    switch (KeptCorpse::Next(rests.has_value(), aMove.DiedAt, m_world.GetTick()))
    {
    case KeptCorpse::Step::kKeep:
        return false;
    case KeptCorpse::Step::kGiveUp:
        spdlog::warn("Kill move victim {:X}: its body still moves {} ms after its death, given back as it is", aMove.VictimFormId,
                     m_world.GetTick() - aMove.DiedAt);
        return true;
    case KeptCorpse::Step::kRested:
        break;
    }
    std::vector<BodyPose> rest = std::move(rests).value_or(std::vector<BodyPose>{});
    spdlog::info("Kill move victim {:X}: at rest {} ms after its death ({} bodies), given back", aMove.VictimFormId, m_world.GetTick() - aMove.DiedAt,
                 rest.size());
    // Its rest is its ragdoll's record part, sent before the give-back: the host's copy is put there first.
    const auto cVictimId = Utils::GetSessionIdByFormId(aMove.VictimFormId);
    auto* pBodies = m_world.ctx().find<BodyService>();
    if (!cVictimId || rest.empty() || !pBodies)
        return true;
    for (BodyPose& body : rest)
        body.Key.Actor = *cVictimId;
    pBodies->DeclareRagdolls(m_world.GetTick(), rest, {});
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
