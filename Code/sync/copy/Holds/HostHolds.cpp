#include <copy/Holds/HostHolds.h>

#include <core/HostRouter.h>
#include <characters/HostCharacters.h>
#include <characters/HostCharactersGame.h>
#include <core/HostPlayers.h>

#include <Messages/CharacterMessages.h>

#include <algorithm>

HostHolds::HostHolds(HostRouter& aRouter, const HostPlayers& acPlayers, HostCharacters& aCharacters, const HostCharactersGame& acGame) noexcept
    : m_players(acPlayers)
    , m_characters(aCharacters)
    , m_game(acGame)
{
    aRouter.On(*this, &HostHolds::OnHold);
    aRouter.On(*this, &HostHolds::OnHoldEnd);
}

HostHolds::ConnectionId_t HostHolds::HolderOf(uint32_t aActorId) const noexcept
{
    const auto cHeld = HoldOf(aActorId);
    return cHeld == m_holds.end() ? 0 : cHeld->second.To;
}

const HostHolds::Rule& HostHolds::RuleOf(uint8_t aKind) const noexcept
{
    static const Rule s_none;
    const auto cRule = m_rules.find(aKind);
    return cRule == m_rules.end() ? s_none : cRule->second;
}

void HostHolds::OnHold(const HoldRequest& acRequest, ConnectionId_t aSender) noexcept
{
    if (m_characters.OwnerOf(acRequest.ForId) != aSender || acRequest.Members.empty())
    {
        spdlog::warn("HostHolds: {:x} held for {:x}, which it cannot", aSender, acRequest.ForId);
        Payloads::Hold refused = acRequest;
        refused.HoldId = 0;
        refused.Reason = Payloads::Hold::kNotOwner;
        m_players.SendTo(aSender, MessageFrom<NotifyHold>(refused));
        return;
    }
    Payloads::Hold hold = acRequest;
    hold.Reason = WhyNot(acRequest, aSender);
    hold.HoldId = hold.Reason == Payloads::Hold::kNone ? ++m_lastHoldId : 0;
    if (hold.HoldId)
    {
        for (const auto& cMember : hold.Members)
            if (cMember.Take)
                m_characters.SetOwner(cMember.ActorId, aSender);
        m_holds[hold.HoldId] = {hold, aSender};
    }
    spdlog::info("HostHolds: {:x} asked a hold for {:x} at {}: hold {}, refusal {}", aSender, hold.ForId, hold.Tick, hold.HoldId, hold.Reason);
    m_players.SendToAll(MessageFrom<NotifyHold>(hold));
    if (const Rule& cRule = RuleOf(hold.Kind); hold.HoldId && cRule.Granted)
        cRule.Granted(hold, aSender);
}

uint8_t HostHolds::WhyNot(const HoldRequest& acRequest, ConnectionId_t aSender) const noexcept
{
    const ConnectionId_t cHost = m_players.Host();
    for (const auto& cMember : acRequest.Members)
    {
        const ConnectionId_t cOwner = m_characters.OwnerOf(cMember.ActorId);
        if (!cOwner)
            return Payloads::Hold::kCannotTake;
        // One hold per actor: two riders, crossed kill moves, a member named twice.
        if (HoldOf(cMember.ActorId) != m_holds.end() || std::ranges::count(acRequest.Members, cMember.ActorId, &HoldMember::ActorId) > 1)
            return Payloads::Hold::kHeld;
        // Taken only from the host, and to another game only what the host's game can take back (a summon stays its own).
        if (cMember.Take && (cOwner != cHost || m_characters.IsPlayerCharacter(cMember.ActorId) ||
                             (aSender != cHost && m_game.Holdable && !m_game.Holdable(cMember.ActorId))))
            return Payloads::Hold::kCannotTake;
    }
    const Rule& cRule = RuleOf(acRequest.Kind);
    return cRule.Allows && !cRule.Allows(acRequest) ? Payloads::Hold::kCannotTake : Payloads::Hold::kNone;
}

void HostHolds::OnHoldEnd(const HoldEndRequest& acRequest, ConnectionId_t aSender) noexcept
{
    // Only its holder's word.
    const auto cHeld = m_holds.find(acRequest.HoldId);
    if (cHeld != m_holds.end() && cHeld->second.To == aSender)
        End(acRequest.HoldId);
}

void HostHolds::Release(uint32_t aActorId) noexcept
{
    if (const auto cHeld = HoldOf(aActorId); cHeld != m_holds.end())
        End(cHeld->first);
}

void HostHolds::End(uint32_t aHoldId) noexcept
{
    const auto cHeld = m_holds.extract(aHoldId);
    if (cHeld.empty())
        return;
    const Payloads::Hold& cHold = cHeld.mapped().Hold;
    for (const auto& cMember : cHold.Members)
        if (cMember.Take)
            m_characters.SetOwner(cMember.ActorId, m_players.Host()); // one gone meanwhile has none to set
    spdlog::info("HostHolds: hold {} for {:x} over", aHoldId, cHold.ForId);
    NotifyHoldEnd notify;
    notify.HoldId = aHoldId;
    m_players.SendToAll(notify);
    if (const Rule& cRule = RuleOf(cHold.Kind); cRule.Ended)
        cRule.Ended(cHold);
}

void HostHolds::SendHolds(ConnectionId_t aPlayer) const noexcept
{
    for (const auto& [cHoldId, cHeld] : m_holds)
        m_players.SendTo(aPlayer, MessageFrom<NotifyHold>(cHeld.Hold));
}

void HostHolds::OnPlayerLeft(ConnectionId_t aPlayer) noexcept
{
    std::vector<uint32_t> held;
    for (const auto& [cHoldId, cHeld] : m_holds)
        if (cHeld.To == aPlayer)
            held.push_back(cHoldId);
    for (const uint32_t cHoldId : held)
        End(cHoldId);
}
