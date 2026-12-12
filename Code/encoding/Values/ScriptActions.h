#pragma once
#include <Values/Identity.h>

namespace Coop
{
enum class ScriptOp : uint8_t
{
    Price, Personal, Fine, Barter, Inventory, Training
};

// Submitted only by the host VM, including for a guest's conversation.
struct ScriptAction
{
    ScriptOp operation{};
    PlayerId player{};
    ActorLife character{}, target{};
    ItemId item{};
    uint32_t count{};
    template <class T> void Fields(T& a) noexcept
    {
        a(operation, player, character, target, item, count);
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
