#pragma once
#include <Values/PlayerStat.h>
#include <Values/ScriptActions.h>
#include <array>
#include <optional>
#include <party/ActivityTypes.h>
#include <party/PaymentTypes.h>

namespace Coop
{
// Keep the observed filter and its spans alive through the same QuantitySource call for a read or a debit.
class ScriptPayment
{
  public:
    ScriptPayment(ItemId aItem, WatchedItem aWatch);
    ScriptPayment(const ScriptPayment&) = delete;
    ScriptPayment& operator=(const ScriptPayment&) = delete;
    ScriptPayment(ScriptPayment&&) = delete;
    ScriptPayment& operator=(ScriptPayment&&) = delete;
    ~ScriptPayment() = default;
    [[nodiscard]] QuantityContext For(Operation aOperation) const&;

  private:
    std::array<ItemId, 1> m_forms;
    std::array<ItemFilter, 1> m_filters;
};

struct ScriptOrder
{
    std::optional<Operation> charge;
    std::optional<ScriptMenu> menu;
    bool items{}, stage{};
};

[[nodiscard]] ScriptOrder DecideScriptOrder(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest,
                                            const ActorFacts& aPlayer, const ActorFacts& aTarget,
                                            bool aSharedQuest = false);
[[nodiscard]] bool PartyCost(ItemId aItem, WatchedItem aWatch);
[[nodiscard]] bool IsScriptMenu(ScriptOp aOperation);
[[nodiscard]] bool ValidStat(const PlayerStat& aCall);
[[nodiscard]] bool StatExpired(uint64_t aNow, uint64_t aStart);
[[nodiscard]] bool AcceptStat(const PlayerStat& aCall, const StatResult& aReply, PlayerId aOwner, PlayerId aSender,
                              const ActorFacts& aCurrent);
} // namespace Coop
