#pragma once
#include <Values/CharacterSheet.h>

namespace Coop::Native
{
struct PersonalChecks;
[[nodiscard]] bool ReferencesQuest(uint32_t aSource, uint32_t aTarget);

// Called alongside the personal GLOB records, outside VM callbacks.
// A missing or changed script never makes the rest of a character unavailable.
[[nodiscard]] uint64_t SkippedBodyState();
[[nodiscard]] QuestStates ReadBodies(const PersonalChecks& aChecks);
void RestoreBodies(const PersonalChecks& aChecks, const QuestStates& aStates);
} // namespace Coop::Native
