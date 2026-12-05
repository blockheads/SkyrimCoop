#pragma once

#include <network/ENetInterface.h>
#include <Structs/GameId.h>

#include <array>
#include <string_view>
#include <map>
#include <optional>
#include <unordered_map>

struct HostCharacters;
struct HostItemsGame;
struct HostPlayers;
struct RequestInventoryChanges;

// The party's income (a gain reaches every player, a spend only its spender; "Gold") and alias-held items, kept on the
// host's player; keys and story gifts copied to every player (inventory-changes.md, "Party items").
struct HostPartyItems
{
    using ConnectionId_t = Net::ConnectionId_t;

    HostPartyItems(const HostPlayers& acPlayers, const HostCharacters& acCharacters, const HostItemsGame& acGame) noexcept;

    // What a player did with the gold it spent, as every game's chat tells it ("Lydia devoured 40 gold"; the user's words).
    static constexpr std::array<std::string_view, 10> cSpendWords{
        "siphoned", "funneled", "stole", "coveted", "devoured", "tax-evaded", "donated to the chatholic church",
        "iatethosefood", "me -> ur mom", "uhm guys?"};

    // True for a change of gold or a party stack on a player's character: the party's, not relayed as an item.
    // aInFinderPack false: a grant the finder's game has not added yet (a container take), so no rename is asked of it.
    [[nodiscard]] bool Change(const RequestInventoryChanges& acFound, ConnectionId_t aSender, bool aInFinderPack = true) noexcept;
    // A guest found the quest item the host's player now holds for the party: chat names it at the arrival (0 forgets).
    void FoundBy(const GameId& acItem, ConnectionId_t aFinder) noexcept
    {
        if (aFinder)
            m_finders[acItem] = aFinder;
        else
            m_finders.erase(acItem);
    }
    // The real stack the host's player dropped for that player's drop of its mirror, taken once (HostItems: its twin);
    // an empty id: the drop was refused.
    [[nodiscard]] std::optional<GameId> TakeDropped(ConnectionId_t aPlayer, const GameId& acItem) noexcept
    {
        const auto it = m_dropped.find({aPlayer, acItem.LogFormat()});
        if (it == m_dropped.end())
            return std::nullopt;
        const GameId cObject = it->second;
        m_dropped.erase(it);
        return cObject;
    }
    // Every game's players carry every party item, no stale one (a join).
    void Send() const noexcept;

  private:
    // A key or the story's gift to every player but its finder (NotifyItemGift), and told in chat.
    void Gift(const RequestInventoryChanges& acFound) const noexcept;
    // A guest's mirror sold or given: the host's player's real stack put into that target. None: not one; false: the
    // target took nothing (gone), the real stack kept.
    [[nodiscard]] std::optional<bool> PutWhereMoved(const RequestInventoryChanges& acRequest) const noexcept;
    // A guest's purchase of the party's item from a host's NPC: its real stack taken to the host's player.
    [[nodiscard]] bool TookWhereMoved(const RequestInventoryChanges& acRequest) const noexcept;
    void TellSpent(ConnectionId_t aPlayer, int32_t aGold) const noexcept;
    void TellFound(const RequestInventoryChanges& acRequest, ConnectionId_t aPlayer) const noexcept;

    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    const HostItemsGame& m_game;
    std::unordered_map<GameId, ConnectionId_t> m_finders;
    std::map<std::pair<ConnectionId_t, uint64_t>, GameId> m_dropped; // (player, item) -> the real stack it dropped
    std::map<std::pair<ConnectionId_t, uint64_t>, int32_t> m_refused; // (player, item) -> refused drops still coming back
};
