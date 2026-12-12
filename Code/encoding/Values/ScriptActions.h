#pragma once
#include <Values/Identity.h>

namespace Coop
{
// A live call into the recipient's own instance. No VM names, pointers or saved calls cross games.
enum class BodyAction : uint8_t
{
    None,
    Feed,
    Change,
    Cure
};

struct BodyCall
{
    ActorLife body{};
    BodyAction action{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, action);
    }
    bool operator==(const BodyCall&) const = default;
};

enum class ScriptOp : uint8_t
{
    Price,
    Personal,
    Barter,
    Inventory,
    Training,
    Add,
    Store,
    Take,
    Gift,
    Dress,
    ReopenCure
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

// Only ReopenCure may originate on a guest, with no user-supplied quest or stage.
// Store and Take name the guest's bag and the other end
// of the move. A placed chest uses its form and no life. Add has no other end.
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
