#pragma once
#include <Values/ScriptActions.h>
#include <party/ActivityTypes.h>
#include <party/PaymentTypes.h>
#include <optional>

namespace Coop
{
struct ScriptOrder
{
    std::optional<Operation> charge;
    std::optional<ScriptMenu> menu;
};

[[nodiscard]] ScriptOrder DecideScriptOrder(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest,
                                            const ActorFacts& aPlayer, const ActorFacts& aTarget);
[[nodiscard]] bool IsScriptMenu(ScriptOp aOperation);
} // namespace Coop
