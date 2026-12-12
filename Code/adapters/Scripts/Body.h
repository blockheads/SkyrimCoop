#pragma once
#include <Values/CharacterSheet.h>
#include <string_view>

namespace Coop::Native
{
struct PersonalChecks;
[[nodiscard]] bool ReferencesQuest(uint32_t aSource, uint32_t aTarget);

// VM dispatch on the guest. Both names are borrowed for this call only.
void CountPersonalNpcCall(std::string_view aType, std::string_view aName);

[[nodiscard]] uint64_t SkippedBodyState();

// Between frames. A field sample skips the VM timer heaps and leaves checkpoint diagnostics intact.
enum class BodyRead
{
    Checkpoint,
    FieldsOnly
};
// A missing or changed script never makes the rest of a character unavailable.
[[nodiscard]] QuestStates ReadBodies(const PersonalChecks& aChecks, BodyRead aRead = BodyRead::Checkpoint);
void RestoreBodies(const PersonalChecks& aChecks, const QuestStates& aStates);
} // namespace Coop::Native
