#pragma once
#include <Values/Holder.h>
#include <Values/WorldObject.h>
#include <atomic>
#include <core/ActorTypes.h>
#include <functional>
#include <memory>
#include <span>
#include <vector>
#include <world/ObjectTypes.h>

namespace Coop
{
enum class HolderStack : uint8_t
{
    Ignore,
    Ordinary,
    Binding
};

enum class SelectionStep : uint8_t
{
    Native,
    ReadHandle,
    Consume,
    Post,
    Gift
};

struct SelectionFacts
{
    bool playing{}, fromPlayer{}, toPlayer{}, moving{}, dropping{};
    HolderReason reason{};
    bool actor{}, giftOpen{}, nativeWaiting{}, containerOpen{};
    std::optional<uint32_t> handle;
    uint32_t provider{}, menu{};
};

enum class LootWorld : uint8_t
{
    Home,
    Joining, // still in the solo world until destructive preparation
    Guest
};

enum class LootStep : uint8_t
{
    Initialize,
    Leveled,
    Death
};

enum class LootOwner : uint8_t
{
    Container,
    Npc,
    Player,
    Copy
};

// One list, including a hidden read before choosing a gift. The same handle can reopen during a read.
struct HolderList
{
    explicit HolderList(uint32_t aHandle, uint64_t aGift = 0) : handle(aHandle), gift(aGift)
    {
    }
    const uint32_t handle;
    const uint64_t gift;
    std::atomic<bool> ready;
};

struct HolderMenu
{
    uint32_t form{};
    uint32_t handle{};
    bool actor{};
    bool operator==(const HolderMenu&) const = default;
};

struct Lesson
{
    HolderMenu trainer;
    int32_t paid{};
};

// The value comes from host readback. An ordered close may follow a refused selection.
struct GiftProgress
{
    uint64_t ticket{};
    int32_t value{};
    bool closed{};
};

enum class GiftStep : uint8_t
{
    Preparing,
    StockRefused,
    Opening,
    Open,
    Hiding,
    Draining
};

struct GiftWindow
{
    GiftOffer offer;
    GiftStep step{};
    std::optional<uint64_t> since;
    std::optional<GiftOffer> next; // The host resumed the script while Skyrim is still closing this movie.
};

struct HolderInput
{
    HolderMenu menu;
    std::optional<HolderMove> move;
    bool unreadable{};
    std::optional<BarterPrice> barter;
    float speech{}; // local only, earned on acceptance
    std::shared_ptr<HolderList> list;
};

struct HolderTarget
{
    HolderId id;
    uint32_t form{};
    uint32_t handle{};
    std::optional<ActorKey> copy;
};

struct CreatedContainers
{
    std::function<ObjectId(uint32_t)> shared;
    std::function<std::optional<ObjectAddress>(ObjectId)> here;
    [[nodiscard]] std::optional<HolderTarget> Resolve(HolderId aHolder) const;
};

struct OpenHolder
{
    ActorLife actor;
    HolderId id;
    uint32_t handle{};
    uint64_t opening{};
    bool resend{};
};

struct HolderRead
{
    uint32_t handle{};
    ItemId owner{};
    Bag items;
    bool process{};
    // The number actually passed to Skyrim, zero for an inspection or a failed precondition.
    int32_t attempted{};
    // Whole native lists. Never reconcile a binding by deleting or synthesizing its items.
    std::vector<Quantity> bindings;
    uint32_t vendorChest{}; // placed reference, zero when the merchant holds the till
    std::vector<Quantity> playerBindings; // only on readback of an attempted bound move
    bool dead{}; // observed on the local actor whose menu Skyrim is using
    int32_t giftUnit{}; // value of one item from the exact native entry just moved
};

// Difference between ordinary lists after folding the copy's worn slots.
struct LootMismatch
{
    StackKey item;
    int64_t missing{}; // host minus local
    bool canSubmit{}; // the host still checks every selection
};

struct HolderEdit
{
    StackKey item;
    int32_t before{};
    int32_t delta{};
    // Host personal transfers and all quest lists move directly to or from Skyrim's player.
    std::optional<HolderAction> player;
    // Quest transfers recheck both lists at the last moment, while native handles are valid.
    bool (*recheck)(const HolderMove&, std::span<const Quantity>, std::span<const Quantity>){};
    std::optional<uint32_t> giftFilter; // engaged for a scripted gift. Zero means no list.
    bool operator==(const HolderEdit&) const = default;
};
} // namespace Coop
