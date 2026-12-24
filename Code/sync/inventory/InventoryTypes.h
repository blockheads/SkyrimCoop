#pragma once
#include <Values/Holdings.h>
#include <map>
#include <vector>

namespace Coop
{
enum class BagSource : uint8_t
{
    Selected,
    AlreadyLoaded,
    HostImage
};

enum class InventoryImage : uint8_t
{
    Ordinary, // A party record on save or host departure.
    Fresh,  // A new private capture.
    Loaded  // A projection onto the file the host just loaded.
};

// Both values are local to a native world. Neither crosses the wire.
struct NativeDrop
{
    uint32_t form{}, handle{};
    auto operator<=>(const NativeDrop&) const = default;
};

struct GroundStack
{
    Quantity stack;
    DropSite site;
};

enum class DropState : uint8_t
{
    Bound,
    Unloaded,
    Failed
};

struct DropRead
{
    DropState state{DropState::Failed};
    uint32_t form{};
};

struct Tuition
{
    ActorLife trainer;
    int32_t paid{};
    StackKey gold{kGold};
};

struct Taker
{
    ActorLife body;
    bool alive{true};
    bool controlsLocked{};
    bool operator==(const Taker&) const = default;
};

// The same reference can leave and reenter the same hand between two frames.
struct NativeGrip
{
    SubjectId object{};
    uint64_t press{};
    bool operator==(const NativeGrip&) const = default;
};

enum class Placement : uint8_t
{
    None,
    Free,
    Pending,
    Unloaded
};

enum class BodyAccess : uint8_t
{
    Placed,
    Absent,
    Unloaded,
    Busy
};

struct LocalObject
{
    std::optional<SubjectId> held;
    std::optional<bool> inWorld;
    std::optional<Quantity> stack;
    bool leveled{};
    bool removed{};
    bool deleted{}; // Gone for good. A placed item only disabled has a world record and can come back.
    bool blocked{}; // A script's BlockActivation: only its OnActivate answers a press.
};

struct HostHand
{
    uint64_t lastPress{};
    SubjectId holding{};
    uint64_t heard{};
};

// The hand's poses from a grab press until the host's grant, for one claim. A tick is the writer's frame time.
struct EarlyHold
{
    SubjectId object{};
    uint64_t claim{};
    std::vector<Pose> poses;
};

// A copy's held pose at this game's presentation tick (PlaybackClock).
struct TimedPose
{
    Pose pose;
    uint64_t at{};
};

// Another game's hold of one item, played on its writer's clock.
struct HeldPlay
{
    Grip grip;
    std::vector<TimedPose> points;
    std::optional<uint64_t> released; // This game's time the release arrived. The rest is then the last point.
};

struct HeldShow
{
    size_t played{}; // Points behind the presentation tick, now done with.
    std::optional<Pose> pose;
};

enum class HeldEnd : uint8_t
{
    Keep,
    Rest, // The writer let go: finish the played poses and end at the rest.
    Drop
};

struct Attempt
{
    uint64_t number{};
    std::optional<Pose> released;
};
enum class FollowUp : uint8_t
{
    Done,
    Next,
    Wait
};
enum class ClearStep : uint8_t
{
    Release,
    WatchGrip,
    Remove,
    Wait,
    Done
};
enum class Receipt : uint8_t
{
    Ignore,
    Shared,
    Remove,
    Collect
};
// The item menu open in this game. Barter is the one shop we watch, alone and with no reader inside it.
enum class OpenBag : uint8_t
{
    None,
    Barter,
    Other
};

// Whether a pickup may run with this menu open.
[[nodiscard]] bool CanCollect(OpenBag aMenu, bool aBought);
enum class PickupStep : uint8_t
{
    Wait,
    Collect,
    Reject
};
// A relative host change starts from the last known native count. An absolute snapshot replaces it.
struct PendingAdjustment
{
    std::optional<int64_t> before;
    bool waiting{};
};

struct InventoryView
{
    WorldId world{};
    PlayerId player{};
    std::map<SubjectId, LooseItem> objects;
    // Another game's hold as this copy shows it, until its played poses (and a release's rest) are done.
    std::map<SubjectId, Pose> held;
    std::map<StackKey, int64_t> amounts;
    std::optional<AliasMoved> lastMove;
    std::optional<Unavailable> refusal;
    [[nodiscard]] int64_t CountStack(const StackKey& aItem) const
    {
        const auto it = amounts.find(aItem);
        return it == amounts.end() ? 0 : it->second;
    }
};
} // namespace Coop
