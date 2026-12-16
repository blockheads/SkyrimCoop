#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <string>
#include <vector>

namespace Coop
{
// No VM handles, raw form arguments or function pointers. Player means the receiving game's local character.
enum class ArgumentKind : uint8_t
{
    Player,
    Boolean,
    Integer,
    Float
};

struct BodyArgument
{
    ArgumentKind kind{};
    uint32_t bits{};
    template <class T> void Fields(T& a) noexcept
    {
        a(kind, bits);
    }
    bool operator==(const BodyArgument&) const = default;
};

inline constexpr uint32_t kBodyArguments = 8;

struct BodyMethod
{
    uint32_t quest{};
    std::string script, name;
    std::vector<BodyArgument> arguments;
    template <class T> void Fields(T& a) noexcept
    {
        a(quest, Wire::Blob(script, 128), Wire::Blob(name, 128), Wire::List(arguments, kBodyArguments));
    }
    bool operator==(const BodyMethod&) const = default;
};

struct BodyCall
{
    ActorLife body{};
    BodyMethod method;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, method);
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
    Stage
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

struct StageRequest
{
    uint32_t source{}, quest{};
    uint16_t stage{};
    template <class T> void Fields(T& a) noexcept
    {
        a(source, quest, stage);
    }
    bool operator==(const StageRequest&) const = default;
};

// Only Stage may originate on a guest. The host checks the link on its own installed script.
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
    StageRequest stage;
    template <class T> void Fields(T& a) noexcept
    {
        a(operation, player, character, target, item, count, watch);
        if (operation == ScriptOp::Stage)
            a(stage);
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
