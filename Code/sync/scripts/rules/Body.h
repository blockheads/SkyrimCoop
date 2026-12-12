#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
[[nodiscard]] ScriptCause LocalScript(const ScriptView& aView, std::string_view aEvent);
[[nodiscard]] bool ValidMethod(const BodyMethod& aMethod);
[[nodiscard]] bool ReceivesBody(const ScriptView& aView, const ScriptMember& aPlayer,
                                const ScriptCause& aCause, const BodyMethod& aMethod);
[[nodiscard]] bool BodyRecord(std::string_view aEditorId);
} // namespace Coop
