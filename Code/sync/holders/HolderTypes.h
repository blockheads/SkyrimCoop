#pragma once
#include <Values/Holder.h>
#include <Values/WorldObject.h>
#include <algorithm>
#include <atomic>
#include <core/ActorTypes.h>
#include <functional>
#include <memory>
#include <span>
#include <vector>
#include <world/ObjectTypes.h>

namespace Coop
{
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

// One ContainerMenu show. The UI may close it or reopen the same handle while a read is pending.
struct HolderList
{
    explicit HolderList(uint32_t aHandle) : handle(aHandle)
    {
    }
    const uint32_t handle;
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
    bool answer{true};
};

// 16059 keeps a taken roll's list at zero. Use the entry delta, never 16108's fallback to one.
// Listed includes even unsupported or bound lists so a loose removal cannot spill into one.
struct HolderCounts
{
    int64_t base{};
    int32_t delta{};
    int64_t listed{};
    bool rolled{};
    [[nodiscard]] int32_t Total() const
    {
        return static_cast<int32_t>(std::clamp<int64_t>((rolled ? 0 : base) + delta, 0, INT32_MAX));
    }
    [[nodiscard]] int32_t Loose() const
    {
        return static_cast<int32_t>(std::max<int64_t>(0, Total() - listed));
    }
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
};

// Difference between ordinary lists after folding the copy's worn slots.
struct LootMismatch
{
    StackKey item;
    int64_t missing{}; // host minus local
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
    bool operator==(const HolderEdit&) const = default;
};
} // namespace Coop
