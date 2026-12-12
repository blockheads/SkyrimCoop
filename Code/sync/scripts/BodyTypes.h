#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
enum class BodyDrop : uint8_t
{
    State,
    Result,
    Arity,
    Member,
    Argument,
    Owner,
    Travelling,
    Rejected,
    StageLimit,
    Stat,
    Count
};

inline constexpr std::array<std::string_view, static_cast<size_t>(BodyDrop::Count)> kBodyDropNames{
    "state", "return_value", "arity", "member", "argument", "owner",
    "travelling", "rejected", "stage_limit", "player_stat"};

// Last capture and last installation are independent. A row is one scalar field on a bound quest.
struct ScriptCapture
{
    uint32_t candidates{}, quests{}, rows{};
    uint32_t omittedQuests{}, overflowQuests{}; // Bound but not carried. Overflow is included in omissions.
};

// Field-only reads between frames. Counts and elapsed times accumulate for one loaded plugin.
struct ScriptSamples
{
    ScriptCapture last;
    uint64_t count{}, lastMicros{}, totalMicros{}, peakMicros{};
};

struct ScriptRestore
{
    uint32_t unrestoredQuests{}, unrestoredRows{}, unmatchedRows{};
};

struct ScriptMethodCount
{
    std::string type, name;
    uint64_t calls{};
};

// Called with the adapter's leaf lock. Only the first observation of a name allocates.
struct NpcMethods
{
    static constexpr size_t kLimit = 64;
    std::vector<ScriptMethodCount> named;
    uint64_t other{};

    void Count(std::string_view aType, std::string_view aName)
    {
        for (auto& row : named)
            if (row.type == aType && row.name == aName)
            {
                ++row.calls;
                return;
            }
        if (named.size() == kLimit || aType.empty() || aType.size() > 128 || aName.empty() || aName.size() > 128)
            ++other;
        else
            named.push_back({std::string(aType), std::string(aName), 1});
    }
};

struct ScriptStatus
{
    std::vector<uint32_t> learned;
    std::array<uint64_t, kBodyDropNames.size()> dropped{};
    uint64_t skippedState{}, refusedFields{};
    ScriptCapture capture;
    ScriptSamples samples;
    ScriptRestore restore;
    NpcMethods npcMethods;
    [[nodiscard]] uint64_t Count(BodyDrop aReason) const
    {
        return dropped[static_cast<size_t>(aReason)];
    }
};
} // namespace Coop
