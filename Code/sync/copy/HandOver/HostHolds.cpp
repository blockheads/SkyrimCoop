#include <copy/HandOver/HostHolds.h>

#include <core/HostRouter.h>
#include <characters/HostCharacters.h>
#include <characters/HostCharactersGame.h>
#include <core/HostPlayers.h>

#include <Structs/CharacterMessages.h>

#include <algorithm>

HostHolds::HostHolds(HostRouter& aRouter, const HostPlayers& acPlayers, HostCharacters& aCharacters, const HostCharactersGame& acGame) noexcept
    : m_players(acPlayers)
    , m_characters(aCharacters)
    , m_game(acGame)
{
    aRouter.On(*this, &HostHolds::OnHold);
    aRouter.On(*this, &HostHolds::OnGiveBack);
    aRouter.On(*this, &HostHolds::OnHoldKill);
    // A kill move's hold (kill-moves.md, "Held pairs"): an NPC in it alive, its graph running (kProcessMe).
    SetRule(Payloads::Hold::kKillMove, {.Allows = [this](const Payloads::Hold& acHold) {
        return std::ranges::all_of(acHold.Members, [&](const Payloads::HoldMember& acMember) {
            return m_characters.IsPlayerCharacter(acMember.ActorId) || !m_game.CanPair || m_game.CanPair(acMember.ActorId);
        });
    }});
}

HostHolds::ConnectionId_t HostHolds::HolderOf(uint32_t aActorId) const noexcept
{
    const auto cIn = m_inHold.find(aActorId);
    return cIn == m_inHold.end() ? 0 : m_holds.at(cIn->second).To;
}

void HostHolds::OnHold(const HoldRequest& acRequest, ConnectionId_t aSender) noexcept
{
    const auto cDistinct = [&] {
        for (size_t i = 0; i < acRequest.Members.size(); ++i)
            for (size_t j = i + 1; j < acRequest.Members.size(); ++j)
                if (acRequest.Members[i].ActorId == acRequest.Members[j].ActorId)
                    return false;
        return true;
    };
    if (m_characters.OwnerOf(acRequest.ForId) != aSender || acRequest.Members.empty() || !cDistinct())
    {
        spdlog::warn("HostHolds: {:x} held for {:x}, which it cannot", aSender, acRequest.ForId);
        return;
    }
    // The same hold again (its action retried, as a get-on the engine refused): held already, its rule tells again.
    if (const auto cIn = m_inHold.find(acRequest.Members[0].ActorId); cIn != m_inHold.end())
    {
        const Held& held = m_holds.at(cIn->second);
        if (held.To == aSender && held.Hold.Kind == acRequest.Kind && held.Hold.ForId == acRequest.ForId && held.Hold.Tick == acRequest.Tick &&
            held.Hold.Members == acRequest.Members)
        {
            if (const auto cRule = m_rules.find(acRequest.Kind); cRule != m_rules.end() && cRule->second.Granted)
                cRule->second.Granted(held.Hold, aSender, false);
            return;
        }
    }
    for (const auto& cMember : acRequest.Members)
    {
        if (!m_characters.OwnerOf(cMember.ActorId))
            return Refuse(acRequest, Payloads::Hold::kCannotTake);
        // One hold per actor: two riders, crossed kill moves, or one still on its way back.
        if (m_inHold.contains(cMember.ActorId) || Returning(cMember.ActorId))
            return Refuse(acRequest, Payloads::Hold::kHeld);
    }
    for (const auto& cMember : acRequest.Members)
        if (cMember.Take && (m_characters.OwnerOf(cMember.ActorId) != m_players.Host() || m_characters.IsPlayerCharacter(cMember.ActorId) ||
                             !Takeable(cMember.ActorId, aSender)))
            return Refuse(acRequest, Payloads::Hold::kCannotTake);
    if (const auto cRule = m_rules.find(acRequest.Kind); cRule != m_rules.end() && cRule->second.Allows && !cRule->second.Allows(acRequest))
        return Refuse(acRequest, Payloads::Hold::kCannotTake);
    Grant(acRequest, aSender);
}

// A kill move's victim died on its hold's holder's game: its owner's game kills it by that word.
void HostHolds::OnHoldKill(const HoldKillRequest& acRequest, ConnectionId_t aSender) noexcept
{
    const auto cIn = m_inHold.find(acRequest.VictimId);
    const auto cKillers = m_inHold.find(acRequest.KillerId);
    if (cIn == m_inHold.end() || cKillers == m_inHold.end() || cIn->second != cKillers->second || acRequest.VictimId == acRequest.KillerId)
        return;
    const Held& cHold = m_holds.at(cIn->second);
    if (cHold.To != aSender || cHold.Hold.Kind != Payloads::Hold::kKillMove || cHold.Hold.ForId != acRequest.KillerId)
        return;
    spdlog::info("HostHolds: {:x} killed {:x} in hold {}", acRequest.KillerId, acRequest.VictimId, cIn->second);
    NotifyHoldKill notify;
    static_cast<Payloads::HoldKill&>(notify) = acRequest;
    m_players.SendTo(m_characters.OwnerOf(acRequest.VictimId), notify);
}

void HostHolds::Refuse(const HoldRequest& acRequest, uint8_t aReason) noexcept
{
    spdlog::info("HostHolds: hold for {:x} at {} refused ({})", acRequest.ForId, acRequest.Tick, aReason);
    NotifyHoldRefused refused;
    static_cast<Payloads::Hold&>(refused) = acRequest;
    refused.HoldId = 0;
    refused.Reason = aReason;
    m_players.SendToAll(refused);
}

void HostHolds::Grant(Payloads::Hold aHold, ConnectionId_t aTo) noexcept
{
    aHold.HoldId = ++m_lastHoldId;
    aHold.Reason = Payloads::Hold::kNone;
    bool ownersChanged = false;
    for (const auto& cMember : aHold.Members)
    {
        m_inHold[cMember.ActorId] = aHold.HoldId;
        if (cMember.Take)
            ownersChanged |= m_characters.SetOwner(cMember.ActorId, aTo);
    }
    m_holds[aHold.HoldId] = {aHold, aTo};
    spdlog::info("HostHolds: {:x} holds hold {} for {:x} ({} members)", aTo, aHold.HoldId, aHold.ForId, aHold.Members.size());
    NotifyHold notify;
    static_cast<Payloads::Hold&>(notify) = aHold;
    m_players.SendToAll(notify);
    if (const auto cRule = m_rules.find(aHold.Kind); cRule != m_rules.end() && cRule->second.Granted)
        cRule->second.Granted(aHold, aTo, ownersChanged);
}

bool HostHolds::Takeable(uint32_t aActorId, ConnectionId_t aTo) const noexcept
{
    // Only a move to another game needs the host's game able to take it back: a host player's summon stays its own.
    return m_characters.OwnerOf(aActorId) == aTo || !m_game.Holdable || m_game.Holdable(aActorId);
}

bool HostHolds::PassOn(uint32_t aActorId, ConnectionId_t aTo, uint32_t aForId) noexcept
{
    const auto cIn = m_inHold.find(aActorId);
    if (cIn == m_inHold.end())
        return false;
    Payloads::Hold hold = m_holds.at(cIn->second).Hold;
    for (const auto& cMember : hold.Members)
        if (cMember.Take && !Takeable(cMember.ActorId, aTo))
            return false;
    m_holds.erase(cIn->second);
    for (const auto& cMember : hold.Members)
        m_inHold.erase(cMember.ActorId);
    hold.ForId = aForId;
    Grant(hold, aTo);
    return true;
}

void HostHolds::OnGiveBack(const ActorGiveBackRequest& acRequest, ConnectionId_t aSender) noexcept
{
    // A give-back of another hold (passed on to a passenger, or an older one of the same game) is not the holder's word.
    const auto cIn = m_inHold.find(acRequest.ActorId);
    if (cIn == m_inHold.end() || cIn->second != acRequest.HoldId || m_holds.at(cIn->second).To != aSender)
        return;
    GiveBack(acRequest.HoldId, acRequest.ActorId, acRequest);
}

void HostHolds::Release(uint32_t aActorId) noexcept
{
    if (const auto cIn = m_inHold.find(aActorId); cIn != m_inHold.end())
        GiveBack(cIn->second, aActorId, {});
}

void HostHolds::End(uint32_t aHoldId) noexcept
{
    const auto cHeld = m_holds.find(aHoldId);
    if (cHeld == m_holds.end())
        return;
    const auto cMembers = cHeld->second.Hold.Members;
    for (const auto& cMember : cMembers)
        if (const auto cIn = m_inHold.find(cMember.ActorId); cIn != m_inHold.end() && cIn->second == aHoldId)
            GiveBack(aHoldId, cMember.ActorId, {});
}

void HostHolds::SendHolds(ConnectionId_t aPlayer) const noexcept
{
    for (const auto& [cHoldId, cHeld] : m_holds)
    {
        NotifyHold notify;
        static_cast<Payloads::Hold&>(notify) = cHeld.Hold;
        m_players.SendTo(aPlayer, notify);
    }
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

void HostHolds::Forget(uint32_t aActorId) noexcept
{
    m_returning.erase(aActorId);
    const auto cIn = m_inHold.find(aActorId);
    if (cIn == m_inHold.end())
        return;
    const uint32_t cHoldId = cIn->second;
    m_inHold.erase(cIn);
    const Payloads::Hold cHold = m_holds.at(cHoldId).Hold;
    const bool cOthers = std::ranges::any_of(cHold.Members, [&](const Payloads::HoldMember& acMember) {
        const auto cOther = m_inHold.find(acMember.ActorId);
        return cOther != m_inHold.end() && cOther->second == cHoldId;
    });
    // Others still out: back now, the last of them ending the hold. It was the last out: its end is told here.
    if (cOthers)
        return End(cHoldId);
    NotifyActorGiveBack notify;
    notify.ActorId = aActorId;
    notify.HoldId = cHoldId;
    notify.Ended = true;
    m_players.SendToAll(notify);
    m_holds.erase(cHoldId);
    Ended(cHold);
}

void HostHolds::GiveBack(uint32_t aHoldId, uint32_t aActorId, const Payloads::ActorGiveBack& acGiveBack) noexcept
{
    const auto cHeld = m_holds.find(aHoldId);
    const auto& cMembers = cHeld->second.Hold.Members;
    const auto cMember = std::ranges::find(cMembers, aActorId, &Payloads::HoldMember::ActorId);
    NotifyActorGiveBack notify;
    static_cast<Payloads::ActorGiveBack&>(notify) = acGiveBack;
    notify.ActorId = aActorId;
    notify.HoldId = aHoldId;
    notify.Taken = cMember->Take;
    m_inHold.erase(aActorId);
    if (cMember->Take)
    {
        m_characters.SetOwner(aActorId, m_players.Host());
        m_returning.insert(aActorId);
    }
    notify.Ended = std::ranges::none_of(cMembers, [&](const Payloads::HoldMember& acOther) {
        const auto cIn = m_inHold.find(acOther.ActorId);
        return cIn != m_inHold.end() && cIn->second == aHoldId;
    });
    spdlog::info("HostHolds: {:x} back from hold {}{}", aActorId, aHoldId, notify.Ended ? ", its last" : "");
    m_players.SendToAll(notify);
    if (!notify.Ended)
        return;
    const Payloads::Hold cHold = cHeld->second.Hold;
    m_holds.erase(cHeld);
    Ended(cHold);
}

void HostHolds::Ended(const Payloads::Hold& acHold) noexcept
{
    if (const auto cRule = m_rules.find(acHold.Kind); cRule != m_rules.end() && cRule->second.Ended)
        cRule->second.Ended(acHold);
}
