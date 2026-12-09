#pragma once

#include <Values/GameId.h>
#include <Wire/Archive.h>

#include <cstdint>
#include <vector>

// A reference whose change record holds these flags (TESObjectREFR::ChangeFlags) in the sender's game.
struct ChangedReference
{
    GameId Id;
    uint32_t Flags{};

    bool operator==(const ChangedReference&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Flags); }
};

// World state from the host's game (docs/design/world-state-sync.md, step 4).
struct GlobalValue
{
    GameId Id;
    float Value{};

    bool operator==(const GlobalValue&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Value); }
};

// A quest's objective with a state other than hidden (0 hidden, 1 displayed, 2/3 completed, 4/5 failed).
struct QuestObjective
{
    uint16_t Index{};
    uint8_t State{};

    bool operator==(const QuestObjective&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Index, State); }
};

// What fills a reference alias: none, a reference (by id), or one the host's game created (Created: its id is
// that game's own, so it cannot be sent by id).
// A reference alias's fill. A reference the host's game created goes by its session id (ObjectChange::kCreatedModId)
// once it went out; one never sent is HostOnly (a guest leaves the role). A plugin's names where it lives (Cell: its
// cell, or outdoors its worldspace and grid cell) for a guest whose game has to read it from the plugin.
struct QuestAliasFill
{
    uint32_t AliasId{};
    GameId Ref;
    bool HostOnly{};
    GameId Cell;
    int16_t GridX{};
    int16_t GridY{};
    uint32_t ActorId{}; // a created actor's session id, resolved to its existing copy

    bool operator==(const QuestAliasFill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(AliasId, Ref, HostOnly, Cell, Wire::As<uint16_t>(GridX), Wire::As<uint16_t>(GridY), ActorId); }
};

// A location alias's fill (none: cleared).
struct QuestLocationFill
{
    uint32_t AliasId{};
    GameId Location;

    bool operator==(const QuestLocationFill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(AliasId, Location); }
};

// A quest as the host's game holds it: flags Running (0x1), Completed (0x2), Failed (0x40), StageWait (0x80), the stage, the
// stages done (ascending), objectives, and every reference alias while it runs.
struct QuestState
{
    // The TESQuest flags it carries: running (0x1), completed (0x2), failed (0x40), starting (StageWait, 0x80).
    static constexpr uint16_t kFlags = 0x1 | 0x2 | 0x40 | 0x80;

    GameId Id;
    uint16_t Flags{};
    uint16_t CurrentStage{};
    std::vector<uint16_t> DoneStages;
    std::vector<QuestObjective> Objectives;
    std::vector<QuestAliasFill> Aliases;
    std::vector<QuestLocationFill> Locations;

    // Skyrim has about 1500 quests; more than this per quest is a corrupt count.
    static constexpr uint64_t kMaxPerQuest = 0x1000;
    bool operator==(const QuestState&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Id, Flags, CurrentStage, Wire::List(DoneStages, kMaxPerQuest), Wire::List(Objectives, kMaxPerQuest),
                 Wire::List(Aliases, kMaxPerQuest), Wire::List(Locations, kMaxPerQuest));
    }
};
