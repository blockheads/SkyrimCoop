#pragma once

#include <Messages/CharacterMessages.h>
#include <NoCopyMove.h>
#include <network/ENetInterface.h>

#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <utility>

struct HostCharacters;
struct HostPlayers;
struct HostRouter;

// One player at a time with an actor (docs/design/sync-kinds.md): the host judges each LockRequest, sets both
// actors busy per kind for every game (NotifyLock), or refuses the asker alone (NotifyLockRefused).
struct HostLocks
{
    using ConnectionId_t = Net::ConnectionId_t;
    using Rule = std::function<uint8_t(const LockRequest&)>;
    using SetHook = std::function<void(const LockRequest&, ConnectionId_t)>;
    using ClearHook = std::function<void(uint32_t aStarter, uint32_t aPartner)>;

    HostLocks(HostRouter& aRouter, const HostPlayers& acPlayers, const HostCharacters& acCharacters) noexcept;

    ~HostLocks() noexcept = default;
    NO_COPY_MOVE(HostLocks);

    // The kind's own judgement, returning Payloads::Lock::kNone or a refusal reason.
    void Judge(uint8_t aKind, Rule aRule) noexcept { m_rules[aKind] = std::move(aRule); }
    void OnSet(uint8_t aKind, SetHook aHook) noexcept { m_onSet[aKind] = std::move(aHook); }
    void OnClear(uint8_t aKind, ClearHook aHook) noexcept { m_onClear[aKind] = std::move(aHook); }
    // Clear aKind for aActor (as starter or partner) without a client's LockEndRequest.
    void Release(uint32_t aActor, uint8_t aKind) noexcept;
    // An actor left the session: its entries and its partners' are cleared.
    void OnGone(uint32_t aActor) noexcept;
    // A player left: entries its actors started are cleared.
    void OnPlayerLeft(ConnectionId_t aPlayer) noexcept;
    // Live entries to a game that just received character spawns.
    void SendAll(ConnectionId_t aPlayer) const noexcept;
    // The starter's owner for aActor as partner in aKind, or 0.
    [[nodiscard]] ConnectionId_t PartnerOf(uint32_t aActor, uint8_t aKind) const noexcept;

private:
    struct Entry
    {
        uint32_t With{};
        uint32_t Starter{};
        uint64_t Tick{};
        ConnectionId_t Owner{};
        ActionEvent Action{};
    };
    using Key = std::pair<uint32_t, uint8_t>; // (actor, kind)

    [[nodiscard]] bool IsLocked(uint32_t aActor) const noexcept;
    void OnAsk(const LockRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnEnd(const LockEndRequest& acRequest, ConnectionId_t aSender) noexcept;
    [[nodiscard]] uint8_t WhyNot(const LockRequest& acRequest, ConnectionId_t aSender) const noexcept;
    void Set(const LockRequest& acRequest, ConnectionId_t aSender) noexcept;
    void Clear(uint32_t aStarter, uint32_t aPartner, uint8_t aKind, uint64_t aTick) noexcept;

    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    std::unordered_map<uint8_t, Rule> m_rules;
    std::unordered_map<uint8_t, SetHook> m_onSet;
    std::unordered_map<uint8_t, ClearHook> m_onClear;
    std::map<Key, Entry> m_entries;
};
