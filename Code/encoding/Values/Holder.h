#pragma once
#include <Values/Holdings.h>

namespace Coop
{
// A placed container has no life. An NPC, including a corpse, has the life of its current registration.
struct HolderId
{
    SubjectId object{};
    LifeId life{};
    template <class T> void Fields(T& a) noexcept
    {
        a(object, life);
    }
    auto operator<=>(const HolderId&) const = default;
};

// Direction and Skyrim's removal reason are independent. Never infer one from the other.
enum class HolderReason : uint8_t
{
    Remove = 0,
    Steal = 1,
    Container = 4,
    Teammate = 5
};

struct HolderAction
{
    bool store{};
    HolderReason reason{};
    template <class T> void Fields(T& a) noexcept
    {
        a(store, reason);
    }
    bool operator==(const HolderAction&) const = default;
};

namespace HolderActions
{
inline constexpr HolderAction Take{false, HolderReason::Remove};
inline constexpr HolderAction Steal{false, HolderReason::Steal};
inline constexpr HolderAction Store{true, HolderReason::Container};
} // namespace HolderActions

struct HolderMove
{
    HolderAction action{};
    Quantity stack;
    template <class T> void Fields(T& a) noexcept
    {
        a(action, stack);
    }
    bool operator==(const HolderMove&) const = default;
};

struct HolderRequest
{
    ActorLife actor;
    HolderId holder;
    uint64_t press{};
    std::optional<HolderMove> move; // absent on open, empty holder on close
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, holder, press, move);
    }
    bool operator==(const HolderRequest&) const = default;
};

struct HolderContents
{
    HolderId holder;
    ActionId revision{};
    Bag items;
    template <class T> void Fields(T& a) noexcept
    {
        a(holder, revision, Wire::List(items, 65536));
    }
    bool operator==(const HolderContents&) const = default;
};
} // namespace Coop
