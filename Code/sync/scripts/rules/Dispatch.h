#pragma once
#include <copy/CopyTypes.h>
#include <scripts/DispatchTypes.h>
#include <scripts/rules/Body.h>

namespace Coop
{
[[nodiscard]] BodyDestination RouteBodyCall(const ScriptView& aView, ActorLife aBody, bool aActive);
[[nodiscard]] std::optional<uint32_t> ComparedPlayer(uint32_t aLeft, uint32_t aRight);
[[nodiscard]] bool MatchesPlayer(const ScriptView& aView, std::optional<ScriptCause> aCause, uint32_t aForm);
[[nodiscard]] std::optional<ScriptAction> CompletedDress(const ScriptView& aView, const NativePlan& aPlan);
[[nodiscard]] std::optional<ScriptAction> RemovedItem(const ScriptView& aView, const ScriptCause& aCause, ItemId aItem,
                                                      uint32_t aCount, WatchedItem aWatch);
[[nodiscard]] std::optional<ScriptAction> OpenMenu(const ScriptView& aView, const ScriptCause& aCause, NativeTask aTask,
                                                   uint32_t aTarget);

enum class MenuDelivery : uint8_t
{
    Ignore,
    Fail,
    Wait,
    Show
};
struct ScriptMenuPlan
{
    MenuDelivery step{};
    uint64_t since{};
    std::optional<ActorKey> target;
};
[[nodiscard]] ScriptMenuPlan DeliverScriptMenu(const CopyView& aView, const ScriptMenu& aMenu, bool aActive, bool aPort,
                                               std::optional<uint64_t> aWaiting, uint64_t aNow);
} // namespace Coop
