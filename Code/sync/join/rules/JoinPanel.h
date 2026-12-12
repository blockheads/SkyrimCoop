#pragma once
#include <Values/Arrival.h>
#include <cstddef>
#include <cstdint>
#include <join/AdmissionTypes.h>
#include <join/SaveTypes.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
enum class JoinStage : uint8_t
{
    Idle,
    Hosting,
    Joining,
    Checking,
    Choosing, // A catalogue is present, even if it has no saved records.
    Entering,
    Joined,       // Playing as a guest.
    Reconnecting, // Explicit progress only. A lost connection never initiates a retry here.
    Leaving,
    Refused,
    Ended
};

// Strings and rows are borrowed for one call. The resulting panel owns its labels and picks.
struct JoinFacts
{
    JoinStage stage{};
    // Change on a new attempt, offer (even identical labels), or notice. Keep stable across frames.
    uint64_t revision{};
    std::optional<uint64_t> dismissed; // Set to the panel's revision on Dismiss.
    bool creating{};                   // Native creation can outlive a failed join.
    bool inGame{};                     // The player's own game is loaded.
    bool hasGuests{};
    std::string_view host;
    std::span<const PickRow> rows; // Choices() in offer order.
    EntryPhase entry{};            // Entering only, from the guest's Entry() and Loading().
    LoadResult loading{};
    float progress{-1.f};
    std::string_view reason;  // Stable code for copied diagnostics.
    std::string_view message; // A sentence or the full DescribeMismatch answer.
    std::span<const std::string> details;
};

enum class JoinAction : uint8_t
{
    Ignore,
    Choose,
    Create,
    Cancel,
    Dismiss,
    Join,
    LeaveThenJoin,
    Leave,
    Invite,
    HostThenInvite,
    Notify
};

struct JoinDecision
{
    JoinAction action{};
    std::optional<PickRow> character; // Choose passes this exact preview to Pick().
    std::string_view notice;          // Local Notify text with static lifetime.
};

struct JoinRow
{
    std::string name, source;
    std::optional<PickRow> character; // Only the final New character row has no record.
};

struct JoinPanel
{
    uint64_t revision{};
    bool visible{};
    std::string state{"idle"};
    float progress{-1.f};
    std::string reason, message;
    std::vector<std::string> details;
    std::vector<JoinRow> choices;
    JoinAction back{};
};

[[nodiscard]] JoinPanel DescribeJoin(const JoinFacts& aFacts);
// Pass the current panel and the input's revision. A missing row means Back or Escape.
[[nodiscard]] JoinDecision DecideJoinAction(const JoinPanel& aCurrent, uint64_t aRevision, std::optional<size_t> aRow);

// Join accepts a Steam invite. Invite sends one. The caller holds the lobby or friend ID.
enum class JoinCommand : uint8_t
{
    Join,
    Leave,
    Invite
};
[[nodiscard]] JoinDecision DecideJoinCommand(const JoinFacts& aFacts, JoinCommand aCommand) noexcept;
} // namespace Coop
