#pragma once
#include <Values/ScriptActions.h>
#include <dialogue/DialogueTypes.h>
#include <map>
#include <memory>
#include <string_view>
#include <vector>

namespace Coop
{
// The line's player and character also identify the doer of an ordinary event.
// A story can address one person without spending only that person's gold.
struct ScriptCause
{
    WorldId world{};
    LineCause line;
    int32_t stage{-1};
    bool personal{}, timer{}, departed{};
};

struct ScriptMember
{
    PlayerId player{};
    ActorLife body{};
    std::optional<ActorKey> copy;
    uint16_t level{};
    float speech{};
    std::map<uint32_t, uint8_t> perks;
    uint32_t handle{};
    bool alive{true};
    bool operator==(const ScriptMember&) const = default;
};

struct ScriptBalances
{
    uint64_t version{};
    int64_t gold{};
    std::map<ItemId, int64_t> spendable;
    std::map<PlayerId, std::map<ItemId, int64_t>> bags;
};

struct ScriptView
{
    WorldId world{};
    PlayerId local{}, host{};
    std::vector<ScriptMember> party;
    std::shared_ptr<const ScriptBalances> balances;
    std::map<uint32_t, ActorLife> targets;
};

enum class UpdateEvent : uint8_t
{
    None, RealTime, GameTime
};
enum class Registration : uint8_t
{
    None, Once, Repeat, Stop
};
struct TimerChange
{
    UpdateEvent event{};
    Registration action{};
};

struct ScriptEvent
{
    uint64_t handle{};
    std::string_view name;
    bool fromPlugin{};
    [[nodiscard]] static bool Plugin(uintptr_t aSender, uintptr_t aBegin, uintptr_t aEnd);
};

enum class NativeTask : uint8_t
{
    Other, Player, Alias, Story, Count, Remove, Barter, Inventory, Training, Gift, Bribe, Perk, Level, Cast, FineCheck, Speech
};

struct NativeKind
{
    NativeKind() = default;
    NativeKind(std::string_view aType, std::string_view aName);
    NativeTask task{};
    TimerChange timer;
    bool utility{}, gold{};
};

struct NativeCall
{
    NativeKind kind;
    uint32_t self{}, form{};
    bool transfer{};
    WatchedItem watch;
    std::string_view value;
};

struct NativePlan
{
    NativeTask task{};
    ScriptCause cause;
    std::optional<int32_t> answer;
    std::optional<float> skill;
    bool debit{}, remote{}, suppress{}, open{};
};

struct ScriptInvocation
{
    std::shared_ptr<const ScriptView> view;
    ScriptCause cause;
    [[nodiscard]] NativePlan Plan(NativeCall aCall) const;
};

struct DelayedScript
{
    uint32_t stack{};
    ScriptCause cause;
    bool debit{};
    WatchedItem watch;
};
} // namespace Coop
