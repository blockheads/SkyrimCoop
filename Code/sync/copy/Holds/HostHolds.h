#pragma once

#include <network/ENetInterface.h>
#include <NoCopyMove.h>
#include <Messages/CharacterMessages.h>

#include <algorithm>
#include <functional>
#include <unordered_map>

struct HostRouter;
struct HostCharacters;
struct HostCharactersGame;
struct HostPlayers;

// Action holds (one-simulator.md, "Action holds"): one game holds the actors an action involves, all or none; an
// actor is in one hold at a time. A taken member is the holder's game's until the hold ends (every game follows:
// HoldService::Move); a locked one keeps its owner. What a hold is for is its kind's (SetRule).
struct HostHolds
{
    using ConnectionId_t = Net::ConnectionId_t;

    // A kind's own part (a ride's rider and seating, a kill move's victim able to pair).
    struct Rule
    {
        std::function<bool(const Payloads::Hold&)> Allows;
        std::function<void(const Payloads::Hold&, ConnectionId_t aTo)> Granted;
        std::function<void(const Payloads::Hold&)> Ended;
    };

    // Registers its rules with aRouter.
    HostHolds(HostRouter& aRouter, const HostPlayers& acPlayers, HostCharacters& aCharacters, const HostCharactersGame& acGame) noexcept;

    ~HostHolds() noexcept = default;
    NO_COPY_MOVE(HostHolds);

    void SetRule(uint8_t aKind, Rule aRule) noexcept { m_rules[aKind] = std::move(aRule); }
    // The holder's game of a hold on aActorId, or 0.
    [[nodiscard]] ConnectionId_t HolderOf(uint32_t aActorId) const noexcept;
    // The hold aActorId is in ends at once, with no holder's word (its rider gone, the actor itself gone).
    void Release(uint32_t aActorId) noexcept;
    // The live holds, to a game that just got their actors' spawns (a joiner's replays go by them).
    void SendHolds(ConnectionId_t aPlayer) const noexcept;
    // Its holds end.
    void OnPlayerLeft(ConnectionId_t aPlayer) noexcept;

private:
    struct Held
    {
        Payloads::Hold Hold;
        ConnectionId_t To{};
    };

    void OnHold(const HoldRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnHoldEnd(const HoldEndRequest& acRequest, ConnectionId_t aSender) noexcept;
    // Why aSender cannot have the hold it asks for (Payloads::Hold::Refusal), kNone if it can.
    [[nodiscard]] uint8_t WhyNot(const HoldRequest& acRequest, ConnectionId_t aSender) const noexcept;
    // The hold is over, every member back and a taken one the host's again: by its holder's word, or the host's own.
    void End(uint32_t aHoldId) noexcept;
    [[nodiscard]] const Rule& RuleOf(uint8_t aKind) const noexcept;
    // The live hold aActorId is a member of, or the end.
    [[nodiscard]] auto HoldOf(uint32_t aActorId) const noexcept
    {
        return std::ranges::find_if(m_holds, [&](const auto& acHeld) {
            const auto& cMembers = acHeld.second.Hold.Members;
            return std::ranges::find(cMembers, aActorId, &HoldMember::ActorId) != cMembers.end();
        });
    }

    const HostPlayers& m_players;
    HostCharacters& m_characters;
    const HostCharactersGame& m_game;
    std::unordered_map<uint8_t, Rule> m_rules;
    std::unordered_map<uint32_t, Held> m_holds; // by hold id: a handful, searched by member (HoldOf)
    uint32_t m_lastHoldId = 0;
};
