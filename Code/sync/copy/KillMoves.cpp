#include <copy/KillMoves.h>

#include <ports/IActorBridge.h>
#include <core/DisconnectedEvent.h>
#include <core/UpdateEvent.h>
#include <animation/ActionHolds.h>
#include <animation/ReplayState.h>
#include <Messages/CharacterMessages.h>
#include <copy/HandOver/HoldService.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <physics/BodyService.h>
#include <Values/ActionEvent.h>
#include <core/World.h>

KillMoveService::KillMoveService(World& aWorld, entt::dispatcher& aDispatcher, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_actorBridge(aActorBridge)
{
    Listen<ActionEvent, &KillMoveService::OnAction>(m_connections, aDispatcher, this);
    Listen<NotifyHold, &KillMoveService::OnHold>(m_connections, aDispatcher, this);
    Listen<NotifyHoldEnd, &KillMoveService::OnHoldEnd>(m_connections, aDispatcher, this);
    Listen<NotifyHoldKill, &KillMoveService::OnHoldKill>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &KillMoveService::OnUpdate>(m_connections, aDispatcher, this);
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
    // Both locked, neither taken: the victim's own game plays its half. The hold does the rest (its death at this
    // game's blow, its fall this game's physics').
    const HoldMember cLockAttacker{.ActorId = *cAttackerId, .Take = false};
    const HoldMember cLockVictim{.ActorId = *cVictimId, .Take = false};
    auto hold = m_world.ctx().at<HoldService>().Ask(Payloads::Hold::kKillMove, *cAttacker, acAction.Tick, {cLockAttacker, cLockVictim});
    // None (no session, or a pair already held): nothing to follow.
    if (hold.GetState() != Hold::State::kEnded)
        m_moves.push_back({std::move(hold), {*cAttackerId, acAction.ActorId}, *cVictimId, acAction.TargetId, acAction.ActionId});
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
    switch (aMove.Held.GetState())
    {
    case Hold::State::kPending:
        return false; // the pair plays on
    case Hold::State::kRefused:
        spdlog::info("Kill move of {:X} on {:X} refused by the host ({}): ended here", aMove.Attacker.FormId, aMove.VictimFormId, aMove.Held.Refusal());
        EndPair(aMove);
        // A victim that cannot pair gets the engine's own fallback, a plain swing (42350); a dead one nothing. One in
        // another hold (crossed kill moves): the blow is dropped.
        if (aMove.Held.Refusal() == Payloads::Hold::kCannotTake && !m_actorBridge.IsActorDead(aMove.VictimFormId))
            m_swings.Add(aMove.Attacker, aMove.ActionId, m_world.GetTick());
        return true;
    case Hold::State::kHeld:
    {
        // Held, the victim's copy dies here by its own clip; that death is its death on every game, and its ragdoll
        // this game's physics', which keeps the hold until it rests.
        const auto cVictim = m_actorBridge.Copy(aMove.VictimFormId);
        if (cVictim && !aMove.DiesHere)
            m_actorBridge.CopyDiesByItsClip(*cVictim, aMove.DiesHere = true);
        if (cVictim && !aMove.Killed && m_actorBridge.IsActorDead(aMove.VictimFormId))
        {
            aMove.Killed = true;
            HoldKillRequest request;
            request.VictimId = aMove.VictimId;
            request.KillerId = aMove.Attacker.SessionId;
            m_world.GetTransport().Send(request);
            m_world.ctx().at<BodyService>().TakeRagdoll(aMove.VictimId, m_world.GetTick(), aMove.Held.Share());
        }
        // Done once this game's own actor left its kill move.
        const auto cActor = m_actorBridge.GetActorStateFields(aMove.Attacker.FormId);
        if (cActor.InKillMove || cActor.InPair)
            return false;
        [[fallthrough]];
    }
    case Hold::State::kEnded:
        Over(aMove);
        return true;
    }
    return true;
}

void KillMoveService::Over(const Move& acMove) noexcept
{
    if (const auto cVictim = acMove.DiesHere ? m_actorBridge.Copy(acMove.VictimFormId) : std::nullopt)
        m_actorBridge.CopyDiesByItsClip(*cVictim, false);
}

void KillMoveService::OnUpdate(const UpdateEvent&) noexcept
{
    // A move that is over leaves the list: its hold, let go, gives its members back.
    std::erase_if(m_moves, [this](Move& aMove) { return Run(aMove); });
    m_swings.Run([this](const PlainSwings::Swing& acSwing) { return RunSwing(acSwing); });
    std::erase_if(m_words, [this](Word& aWord) { return RunWord(aWord); });
}

// Every game's holds as the host answered them, for the replays of their actions (ActionHolds).
void KillMoveService::OnHold(const NotifyHold& acMessage) noexcept
{
    std::vector<uint32_t> members;
    for (const auto& cMember : acMessage.Members)
        members.push_back(cMember.ActorId);
    const bool cHeld = acMessage.Reason == Payloads::Hold::kNone;
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, acMessage.HoldId, std::move(members), cHeld, acMessage.Kind});
}

void KillMoveService::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    m_world.GetActionHolds().End(acMessage.HoldId);
}

// The holder's game killed this game's actor: it dies here by that word, after its own half of the clip.
void KillMoveService::OnHoldKill(const NotifyHoldKill& acMessage) noexcept
{
    Word word{acMessage.VictimId, acMessage.KillerId};
    if (!RunWord(word))
        m_words.push_back(word);
}

bool KillMoveService::RunWord(Word& aWord) noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aWord.VictimId);
    const auto cOwn = cFormId ? m_actorBridge.Own(cFormId) : std::nullopt;
    if (!cOwn)
        return true;
    const bool cLive = m_world.GetActionHolds().Holds(aWord.KillerId, aWord.VictimId, Payloads::Hold::kKillMove);
    switch (ReplayState::WordKills(m_actorBridge.IsActorDead(cFormId), m_actorBridge.GetActorStateFields(cFormId).InKillMove, aWord.Waited, cLive))
    {
    case ReplayState::WordKill::kWait:
        aWord.Waited = true;
        return false;
    case ReplayState::WordKill::kNow:
        m_actorBridge.ActorDieBy(*cOwn, Utils::GetFormIdBySessionId(aWord.KillerId));
        return true;
    case ReplayState::WordKill::kNever:
        return true;
    }
    return true;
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
    for (const Move& cMove : m_moves)
        Over(cMove);
    m_moves.clear();
    m_swings.Clear();
    m_words.clear();
    m_world.GetActionHolds().Clear();
}
