#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
[[nodiscard]] const ScriptMember* ScriptPlayer(const ScriptView& aView, uint32_t aForm);
[[nodiscard]] const ScriptMember* Addressed(const ScriptView& aView, const ScriptCause& aCause);
[[nodiscard]] ScriptCause CurrentDeed(const ScriptView& aView, ScriptCause aCause);
[[nodiscard]] UpdateEvent UpdateFor(std::string_view aName);
[[nodiscard]] TimerChange RegistrationFor(std::string_view aName);
[[nodiscard]] std::optional<ScriptCause> DeliverScript(const ScriptView& aView, ScriptEvent aEvent,
                                                      std::optional<ScriptCause> aParent,
                                                      std::optional<ScriptCause> aTimer);
[[nodiscard]] ScriptCause Invocation(const ScriptView& aView, std::optional<ScriptCause> aParent,
                                     uint64_t aSelf, uint32_t aArgument);
[[nodiscard]] NativePlan PlanScriptItems(const ScriptView& aView, const NativeCall& aCall, const ScriptMember* apDoer,
                                         NativePlan aPlan);
[[nodiscard]] std::optional<ScriptAction> CompletedItem(const ScriptView& aView, const DelayedScript& aJob,
                                                        ItemId aItem, uint32_t aCount);
[[nodiscard]] NativePlan PlanNative(const ScriptView& aView, ScriptCause aCause, NativeCall aCall);
[[nodiscard]] std::optional<int32_t> ScriptQuantity(const ScriptView& aView, const ScriptCause& aCause, ItemId aItem,
                                                    WatchedItem aWatch = {});
} // namespace Coop
