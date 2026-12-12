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

enum class HolderAction : uint8_t
{
    Take,
    Store,
    Steal
};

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
