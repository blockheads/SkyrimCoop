#pragma once
#include <Values/Arrival.h>
#include <cstddef>
#include <cstdint>
#include <join/AdmissionTypes.h>
#include <join/RoomTypes.h>
#include <join/SaveTypes.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
enum class JoinState : uint8_t
{
    Idle,
    Hosting,
    Connecting,
    Checking,
    ChoosingCharacter,
    CreatingCharacter,
    ReceivingWorld,
    Loading,
    Joined,
    Leaving,
    Refused,
    Ended
};

enum class JoinReason : uint8_t
{
    None,
    Refused,
    HostFailed,
    Unreachable,
    WrongBuild,
    WrongGame,
    ModsDiffer,
    Full,
    CreationUnavailable,
    CreationFailed,
    TransferFailed,
    TimedOut,
    Ended,
    HostLeft,
    LostConnection,
    HostLoadFailed,
    HostResumeFailed
};

// Local prerequisites shared by hosting and joining. An empty result allows admission.
[[nodiscard]] std::string_view SessionRefusal(bool aDeleteQueueReady, bool aPairHooksReady, uint32_t aMissingHooks) noexcept;

// After admission checks, the remaining unverified sites allow play with limited features.
[[nodiscard]] std::string SessionWarning(uint32_t aUnverifiedCallers);

// Stable names for the UI and copied diagnostics.
[[nodiscard]] std::string_view JoinStateName(JoinState aState) noexcept;
[[nodiscard]] std::string_view JoinReasonName(JoinReason aReason) noexcept;
[[nodiscard]] std::string_view JoinReasonText(JoinReason aReason) noexcept;

// Strings and rows are borrowed for one call. The resulting panel owns its labels and picks.
struct JoinFacts
{
    RoomState room{};
    bool hasGame{};    // NetworkGame::Playing() exists, even before entry is ready.
    bool hasOffer{};   // NetworkGame::Offer() exists, even with no saved characters.
    bool choiceSent{}; // Choose() succeeded and the host may still be admitting another guest.
    bool hasGuests{};  // NetworkGame::HasGuests() now.
    bool inGame{};     // The player's own game is loaded.
    bool mainMenu{};   // The main menu can stay up while the guest waits for the host.
    bool readingItems{};
    EntryPhase entry{};
    LoadResult loading{};
    float progress{-1.f};
    bool creating{}; // Native creation can outlive a failed join.
    bool leaving{};
    bool stalled{};
    uint32_t unverifiedCallers{};
    // Retain the local refusal or end reason across Close() and Stop(), until the next attempt.
    JoinReason reason{};
    std::string_view message; // A sentence or the full DescribeMismatch answer.
    std::span<const std::string> details;
    std::string_view host;
    std::span<const PickRow> rows; // Choices() in offer order.
    // Change on a new attempt, offer (even identical labels), or notice. Keep stable across frames.
    uint64_t revision{};
    std::optional<uint64_t> dismissed; // Set to the panel's revision on Dismiss.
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
    std::optional<uint64_t> revision;  // Panel decisions can outlive the catalogue they describe.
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
    JoinState state{};
    float progress{-1.f};
    JoinReason reason{};
    std::string message;
    std::vector<std::string> details;
    std::vector<JoinRow> choices;
    JoinAction back{};
    bool readingItems{}, stalled{};
};

struct JoinControls
{
    bool guardGuest{}; // Apply only while the live save gate is in guest mode.
    bool cancelWait{};
};

[[nodiscard]] JoinPanel DescribeJoin(const JoinFacts& aFacts);
[[nodiscard]] JoinControls DecideJoinControls(const JoinPanel& aPanel, bool aBlockingMenu) noexcept;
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
struct PartyPanel
{
    JoinPanel panel;
    bool session{};
    bool picker{};
};
[[nodiscard]] PartyPanel ShowParty(const JoinFacts& aFacts, bool aParty, bool aWaiting, bool aLeaving);
[[nodiscard]] JoinReason EndedReason(JoinReason aMenu, JoinReason aNetwork, std::string_view aProblem);
enum class SendInvite : uint8_t { Wait, Direct, Overlay };
[[nodiscard]] SendInvite NextInvite(std::optional<uint64_t> aFriend, RoomState aState);
[[nodiscard]] std::string_view InviteResult(SendInvite aAction, bool aSent);
} // namespace Coop
