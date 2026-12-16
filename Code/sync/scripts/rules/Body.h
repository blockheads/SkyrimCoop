#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
enum class StageDelivery : uint8_t
{
    Discard,
    Wait,
    Apply
};
[[nodiscard]] StageDelivery DecideStageDelivery(const ScriptView& aView, const ScriptAction& aOrder, bool aInTransit);
[[nodiscard]] ScriptCause LocalScript(const ScriptView& aView, std::string_view aEvent);
[[nodiscard]] bool ValidMethod(const BodyMethod& aMethod);
[[nodiscard]] bool ReceivesBody(const ScriptView& aView, const ScriptMember& aPlayer,
                                const ScriptCause& aCause, const BodyMethod& aMethod);
[[nodiscard]] bool BodyRecord(ScriptQuest aQuest);
} // namespace Coop
