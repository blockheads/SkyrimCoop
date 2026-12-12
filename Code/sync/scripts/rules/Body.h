#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
// Skyrim.esm. Add-on quests are identified by their installed records.
inline constexpr uint32_t kVampireQuest = 0xeafd5, kWerewolfQuest = 0x2ba16, kCureQuest = 0x5c625;

[[nodiscard]] ScriptCause LocalScript(const ScriptView& aView, std::string_view aEvent);
[[nodiscard]] bool ReceivesBody(const ScriptView& aView, const ScriptMember& aPlayer,
                                const ScriptCause& aCause, BodyAction aAction);
[[nodiscard]] bool EquipmentEvent(std::string_view aName);
[[nodiscard]] bool DeliverEquipment(const ScriptView& aView, uint32_t aWearer);
[[nodiscard]] bool BodyMethod(std::string_view aType);
[[nodiscard]] BodyAction VampireAction(std::string_view aName);
[[nodiscard]] bool BodyRecord(std::string_view aEditorId);
} // namespace Coop
