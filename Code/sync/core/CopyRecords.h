#pragma once

#include <Structs/RecordPart.h>

#include <entt/signal/dispatcher.hpp>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

// The part of aKind among a spawn's, or none.
[[nodiscard]] const RecordPart* FindPart(const RecordParts& acParts, RecordKind aKind) noexcept;

// The part to hold once acChange arrives over apHeld: its bytes as they are, or for a kItems change of only some stacks,
// apHeld's merged with it. None: that change cannot be merged (no part held, or one other than the version just before):
// its owner is asked for the whole part (R3).
[[nodiscard]] std::optional<std::string> MergedPart(const RecordPart* apHeld, const RecordPart& acChange) noexcept;

// A copy's apply: taken, or not yet (its 3D, the engine refused): tried again next frame.
enum class Applied : uint8_t
{
    Done,
    Later,
};
// Which of this game's actors have a row.
enum class Who : uint8_t
{
    Actors,
    Players,
};

// What a copy takes from its owner, one row a kind (core/Follows.h spells it; Code/engine/Copy/ holds them). The owner's
// game reads it on its trigger, a copy's game applies it; CopyRecords owns the rest.
struct Row
{
    using Changed_t = std::function<void(uint32_t aFormId)>;
    // Connects the row's event to a read of the actor it names; none: read every frame.
    using Listen_t = entt::scoped_connection (*)(entt::dispatcher&, Changed_t&);

    RecordKind Kind{};
    Who Of{};
    Listen_t Listen{};
    // One of this game's actors as it is now (none: not this game's).
    std::function<std::optional<std::string>(uint32_t aFormId)> Read;
    // A part on the copy aFormId.
    std::function<Applied(uint32_t aFormId, const std::string& acBytes)> Apply;
};
// Every row this binary's engine declared as it started (core/Follows.h adds them).
[[nodiscard]] std::vector<Row>& CopyRows() noexcept;

// Every actor's last declared state, in versioned parts by session id; a part waits for its copy and for the actors it
// names (docs/design/one-simulator.md, piece 1).
struct CopyRecords
{
    // Puts a part on the copy of aId. Returns the session ids its bytes name that are not on this game yet; empty when
    // applied, and when aId itself has no copy here (OnSessionId applies it then).
    using Apply_t = std::function<std::vector<uint32_t>(uint32_t aId, const std::string& acBytes)>;
    // One of this game's actors' part as it is now (none: nothing to declare).
    using Read_t = std::function<std::optional<std::string>(uint32_t aFormId)>;
    using Send_t = std::function<void(uint32_t aId, const RecordPart& acPart)>;
    using Ask_t = std::function<void(uint32_t aId, RecordKind aKind)>;

    // A kind of part, once, by its service.
    void Register(RecordKind aKind, Apply_t aApply, Read_t aRead = {});
    // A row's kind: read, sent when changed, applied, tried again, all here.
    void Follow(const Row& acRow);
    // Where a row finds the actor of a session id on this game (its form id; 0: not here).
    void FindWith(std::function<uint32_t(uint32_t aId)> aFind) { m_find = std::move(aFind); }
    [[nodiscard]] const std::vector<Row>& Rows() const noexcept { return m_rows; }
    // Where an owner's declared part goes (the host, for every other game).
    void SendWith(Send_t aSend) { m_send = std::move(aSend); }
    // Where a part that cannot be merged asks its owner for the whole one (R3).
    void AskWith(Ask_t aAsk) { m_ask = std::move(aAsk); }

    // This game owns aId and its part changed: kept under the next version (a kItems change merged) and sent as given.
    void Declare(uint32_t aId, RecordKind aKind, std::string aBytes);
    // This game announces its actor aFormId as aId: every kind it has (aPlayer: a player's too) read and kept, for the
    // announcement to carry.
    [[nodiscard]] RecordParts ReadAll(uint32_t aId, uint32_t aFormId, bool aPlayer);
    // One of this game's actors, a row's trigger: its part read, and declared when it differs from the one held (true).
    bool Read(uint32_t aId, uint32_t aFormId, bool aPlayer, RecordKind aKind);
    // A frame: every row read every frame, on one of this game's actors. Returns the kinds declared.
    [[nodiscard]] std::vector<RecordKind> ReadEveryFrame(uint32_t aId, uint32_t aFormId, bool aPlayer);
    // A frame: the rows a copy took Later, tried again.
    void Retry();
    // The part this game holds goes out again under a new version (another game asked, R3). False: none held.
    bool DeclareAgain(uint32_t aId, RecordKind aKind);

    // A part from aId's owner. False: not newer than the one held, or a change that cannot be merged (its owner asked).
    bool Take(uint32_t aId, const RecordPart& acPart);
    // The actor of aId is on this game now (a copy made, or an actor a part names): its parts apply, and those of
    // the actors waiting for it.
    void OnSessionId(uint32_t aId);
    // aId's part of aKind applied again now (its copy changed by its own engine).
    void ApplyAgain(uint32_t aId, RecordKind aKind) { TryApply(aId, aKind); }
    // aId's part of aKind is applied again when aNamed appears (an Apply that ran later than Take, its stream behind).
    void WaitFor(uint32_t aId, RecordKind aKind, uint32_t aNamed);
    // The actor left the session.
    void Forget(uint32_t aId);
    void Clear();

    [[nodiscard]] const RecordPart* Find(uint32_t aId, RecordKind aKind) const noexcept;
    [[nodiscard]] RecordParts PartsOf(uint32_t aId) const;
    // Every held part of aKind: acVisit(session id, bytes).
    template <class TVisit> void ForEach(RecordKind aKind, const TVisit& acVisit) const
    {
        for (const auto& [cId, cParts] : m_records)
            if (const auto it = cParts.find(aKind); it != cParts.end())
                acVisit(cId, it->second.Bytes);
    }

private:
    struct Kind
    {
        Apply_t Apply;
        Read_t Read;
        Who Of{};
    };
    using Waiter = std::pair<uint32_t, RecordKind>;

    RecordPart& Next(uint32_t aId, RecordKind aKind, std::string aBytes);
    void TryApply(uint32_t aId, RecordKind aKind);

    std::map<RecordKind, Kind> m_kinds;
    std::unordered_map<uint32_t, std::map<RecordKind, RecordPart>> m_records;
    // By the session id named: the parts to apply again when it appears.
    std::unordered_map<uint32_t, std::set<Waiter>> m_waitsFor;
    std::vector<Row> m_rows;
    // The rows' parts a copy took Later.
    std::set<Waiter> m_later;
    std::function<uint32_t(uint32_t)> m_find;
    Send_t m_send;
    Ask_t m_ask;
};
