#pragma once
#include <Values/Holder.h>
#include <scripts/ScriptTypes.h>

namespace Coop
{
[[nodiscard]] bool Named(std::string_view aName, std::string_view aExpected);
[[nodiscard]] const ScriptMember* ScriptPlayer(const ScriptView& aView, uint32_t aForm);
[[nodiscard]] const ScriptMember* Addressed(const ScriptView& aView, const ScriptCause& aCause);
[[nodiscard]] bool RemoteOwner(const ScriptView& aView, PlayerId aPlayer, ActorLife aBody);
[[nodiscard]] bool GiftParticipants(const ScriptView& aView, PlayerId aPlayer, const GiftOffer& aOffer, uint32_t aForm);
[[nodiscard]] int32_t GiftTotal(int32_t aTotal, int32_t aValue);
[[nodiscard]] ScriptCause CurrentDeed(const ScriptView& aView, ScriptCause aCause);
[[nodiscard]] ScriptCause MarkSetup(ScriptCause aCause, std::string_view aName);
[[nodiscard]] UpdateEvent UpdateFor(std::string_view aName);
[[nodiscard]] TimerChange RegistrationFor(std::string_view aName);
[[nodiscard]] std::optional<ScriptCause> DeliverScript(const ScriptView& aView, ScriptEvent aEvent,
                                                      std::optional<ScriptCause> aParent,
                                                      std::optional<ScriptCause> aTimer);
[[nodiscard]] ScriptCause Invocation(const ScriptView& aView, std::optional<ScriptCause> aParent,
                                     uint64_t aSelf, uint32_t aArgument);
[[nodiscard]] NativePlan PlanScriptItems(const ScriptView& aView, const NativeCall& aCall, const ScriptMember* apDoer,
                                         NativePlan aPlan, PlayerId aSeller);
[[nodiscard]] std::optional<ScriptAction> CompletedItem(const ScriptView& aView, const DelayedScript& aJob,
                                                        ScriptItemRun aRun);
[[nodiscard]] NativePlan PlanNative(const ScriptView& aView, ScriptCause aCause, NativeCall aCall,
                                     PlayerId aSeller = {});
[[nodiscard]] std::optional<int32_t> ScriptQuantity(const ScriptView& aView, const ScriptCause& aCause, ItemId aItem,
                                                    WatchedItem aWatch = {});
} // namespace Coop
