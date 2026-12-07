#pragma once

#include <Structs/PlayerRecord.h>
#include <GameClock.h>

#include <chrono>
#include <map>
#include <unordered_map>
#include <optional>
#include <string>
#include <string_view>

// Where the host's game last showed this character: none when the host's save has no place for it.
[[nodiscard]] inline bool HasPlace(const PlayerRecord& acRecord) noexcept
{
    return acRecord.Cell || acRecord.WorldSpace;
}

/**
 * @brief The players' characters a save keeps (docs/design/join-flow.md, "As built"), by id: read from the loaded
 * save's co-save, kept up to date by the host's game from its guests, written into its saves. No engine.
 */
struct CharacterRecords
{
    // The co-save's record version (SKSE's per-record version).
    // 4: items carry their owner (Inventory::Entry::ExtraOwner); a version 3 co-save still reads.
    // 5: records by character id; an older one's key ("<account>" or "<account>/<n>") becomes its account and id.
    static constexpr uint32_t kVersion = 5;

    using Clock = std::chrono::steady_clock;

    // A guest's record; the place stays the one the host's game set (SetPlace): a guest's record carries none.
    void Put(PlayerRecord aRecord) noexcept;
    // A joined guest's record as it arrived: its timed state ages from then in what Encode writes, until Settle.
    void Put(PlayerRecord aRecord, Clock::time_point aReceived) noexcept;
    // That guest left: its timed state aged to aNow and kept so while it is away.
    void Settle(uint64_t aId, Clock::time_point aNow) noexcept;
    [[nodiscard]] const PlayerRecord* Find(uint64_t aId) const noexcept;
    [[nodiscard]] const std::map<uint64_t, PlayerRecord>& All() const noexcept { return m_records; }
    // A loaded record's place, from where the host's game shows that player now.
    void SetPlace(uint64_t aId, const GameId& acWorldSpace, const GameId& acCell, const std::array<float, 3>& acPosition) noexcept;
    void Clear() noexcept
    {
        m_records.clear();
        m_received.clear();
        m_storySpells.clear();
    }
    // Story spell grants/removals persist independently of which players were present.
    void SetStorySpell(const GameId& acSpell, bool aAdded) noexcept;
    void ApplyStorySpells(PlayerRecord& aRecord) const noexcept;
    // A character the save no longer keeps.
    void Remove(uint64_t aId) noexcept;

    // Every record, as the co-save holds them: a joined guest's timed state as of aNow.
    [[nodiscard]] std::string Encode(Clock::time_point aNow = GameClock::Now()) const noexcept;
    // Replaces the records with acData's; false (and none) when it is not a record list of aVersion.
    bool Decode(std::string_view aData, uint32_t aVersion) noexcept;
    // One record as a guest's machine keeps it (JoinService's character files); none when it is not one of this build's.
    [[nodiscard]] static std::string EncodeOne(const PlayerRecord& acRecord) noexcept;
    [[nodiscard]] static std::optional<PlayerRecord> DecodeOne(std::string_view aData) noexcept;

private:
    std::map<uint64_t, PlayerRecord> m_records;
    std::map<uint64_t, Clock::time_point> m_received;
    std::unordered_map<GameId, bool> m_storySpells;
};
