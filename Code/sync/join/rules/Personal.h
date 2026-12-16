#pragma once
#include <array>
#include <join/CharacterTypes.h>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace Coop::Personal
{
[[nodiscard]] ScriptTimer Timer(UpdateTicks aEntry, uint32_t aNow);
[[nodiscard]] bool StoreField(ScriptField& aField, float aDay, std::string_view aDeclaredBy = {});
[[nodiscard]] std::optional<uint32_t> LoadField(const ScriptField& aSaved, const ScriptField& aHere, float aDay);

[[nodiscard]] bool StoreQuest(QuestStates& aStates, uint32_t aId, PersonalQuest&& aQuest);

enum class FieldResult : uint8_t
{
    Invalid,
    NeedSheet,
    Unchanged,
    Updated
};

// A missing or unsettled sheet still requires a structurally valid report before requesting repair.
[[nodiscard]] FieldResult ApplyScriptFields(QuestStates* apStates, const ScriptUpdates& aUpdates,
                                            bool aPresent = true, bool aSettled = true);
[[nodiscard]] uint32_t UnmatchedRows(const PersonalQuest& aSaved, const PersonalQuest& aHere);
[[nodiscard]] std::optional<std::vector<uint32_t>> LoadFields(const PersonalQuest& aSaved,
                                                              const PersonalQuest& aHere, float aDay);

// Drop observations that cannot travel. A malformed record received from another game instead fails Valid.
[[nodiscard]] std::optional<PersonalState> Capture(PersonalState aSeen);
[[nodiscard]] bool ValidDamage(float aDamage);
[[nodiscard]] bool Valid(const PersonalState& aState);
[[nodiscard]] bool Running(float aElapsed, float aDuration, bool aDispelled);
[[nodiscard]] bool CanCarry(uint32_t aArchetype, uint32_t aCastType, uint32_t aDelivery);
[[nodiscard]] bool CarrySpell(std::span<const SpellEffect> aEffects);
[[nodiscard]] bool FinishCast(uint32_t aCast, uint32_t aCurrent);
[[nodiscard]] PersonalState Advance(PersonalState aState, float aPlayedSeconds);

// After equipment. Clear inherited magic before equipping, replace favorites and globals, then replace timed effects.
[[nodiscard]] std::optional<Restore> Plan(const PersonalState& aState, const Bag& aBag,
                                          const std::array<uint32_t, 3>& aHeld);

// Only for a timed effect of a spell just recast. A missing index means that effect had already ended.
[[nodiscard]] std::optional<float> Resume(const std::map<uint8_t, float>& aElapsed, uint8_t aIndex, float aDuration);

// Read damage again after the recasts. Fortifications may have changed the maximum.
[[nodiscard]] std::optional<Adjustments> AfterEffects(const PersonalState& aState, const std::array<float, 3>& aDamage,
                                                      bool aFirstPerson);
} // namespace Coop::Personal
