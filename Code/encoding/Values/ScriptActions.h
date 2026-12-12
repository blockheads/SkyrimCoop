#pragma once
#include <Values/Identity.h>

namespace Coop
{
enum class ScriptOp : uint8_t
{
    Price,
    Personal,
    Barter,
    Inventory,
    Training
};

// Populated only after the calling quest's live player alias matched this item.
struct WatchedItem
{
    uint32_t quest{}, slot{};
    template <class T> void Fields(T& a) noexcept
    {
        a(quest, slot);
    }
    bool operator==(const WatchedItem&) const = default;
};

// Submitted only by the host VM, including for a guest's conversation.
struct ScriptAction
{
    ScriptOp operation{};
    PlayerId player{};
    ActorLife character{}, target{};
    ItemId item{};
    uint32_t count{};
    WatchedItem watch;
    template <class T> void Fields(T& a) noexcept
    {
        a(operation, player, character, target, item, count, watch);
    }
    bool operator==(const ScriptAction&) const = default;
};

struct ScriptMenu
{
    ScriptOp operation{};
    ActorLife character{}, target{};
    template <class T> void Fields(T& a) noexcept
    {
        a(operation, character, target);
    }
    bool operator==(const ScriptMenu&) const = default;
};
} // namespace Coop
