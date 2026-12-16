#pragma once
#include <Values/Holdings.h>
#include <map>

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

struct OriginalDrop
{
    NativeDrop ref;
    GroundStack ground;
    std::optional<Reason> failure;
};

enum class DropPlacement : uint8_t
{
    Invalid,
    Original,
    Image,
    Spawn,
    MoveBinding
};

enum class DropWithdrawal : uint8_t
{
    Discard,
    Recover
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
};

struct HostHand
{
    uint64_t lastPress{};
    SubjectId holding{};
    uint64_t heard{};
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
