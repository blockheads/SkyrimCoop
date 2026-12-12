#pragma once
#include <Values/CharacterSheet.h>
#include <string_view>

namespace Coop::Native
{
struct PersonalChecks;
[[nodiscard]] bool ReferencesQuest(uint32_t aSource, uint32_t aTarget);

// VM dispatch on the guest. Both names are borrowed for this call only.
void CountPersonalNpcCall(std::string_view aType, std::string_view aName);

// Called alongside the personal GLOB records, outside VM callbacks.
// A missing or changed script never makes the rest of a character unavailable.
[[nodiscard]] uint64_t SkippedBodyState();
[[nodiscard]] QuestStates ReadBodies(const PersonalChecks& aChecks);
void RestoreBodies(const PersonalChecks& aChecks, const QuestStates& aStates);
} // namespace Coop::Native
