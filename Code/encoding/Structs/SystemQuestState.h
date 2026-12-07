#pragma once

#include <Structs/GameId.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>

#include <string>
#include <vector>

// A player's own instances of the system quests (docs/design/system-quests.md), as its record keeps them
// (PlayerRecord::Extras[kExtra], sync/core/SystemQuestBlob.h): each quest's scripts' variables and its update
// registrations, and the globals the quests' scripts hold.
struct SystemQuestState
{
    static constexpr const char* kExtra = "system-quests";
    static constexpr uint64_t kMaxEntries = 4096;

    struct Variable
    {
        std::string Script;
        std::string Name;
        ScriptValue Value;

        bool operator==(const Variable&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Script, Name, Value); }
    };

    // A registration as its native set it (RegisterForUpdateGameTime, 12).
    struct Timer
    {
        std::string Native;
        float Interval{};

        bool operator==(const Timer&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Native, Interval); }
    };

    struct Quest
    {
        GameId Id{};
        std::vector<Variable> Variables;
        std::vector<Timer> Timers;

        bool operator==(const Quest&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Wire::List(Variables, kMaxEntries), Wire::List(Timers, kMaxEntries)); }
    };

    struct Global
    {
        GameId Id{};
        float Value{};

        bool operator==(const Global&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Value); }
    };

    std::vector<Quest> Quests;
    std::vector<Global> Globals;

    bool operator==(const SystemQuestState&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Quests, kMaxEntries), Wire::List(Globals, kMaxEntries)); }
};
