#pragma once
#include <array>
#include <join/CharacterTypes.h>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

struct PlayerCharacter;

namespace Coop::Native
{
// Bind the matching Personal rules once. Skyrim can change the effect list inside a cast or dispel.
struct PersonalChecks
{
    std::vector<uint32_t> (&quests)();
    ScriptTimer (&timer)(Personal::UpdateTicks, uint32_t);
    bool (&store)(ScriptField&, float, std::string_view);
    bool (&storeQuest)(QuestStates&, uint32_t, PersonalQuest&&);
    uint32_t (&unmatched)(const PersonalQuest&, const PersonalQuest&);
    std::optional<std::vector<uint32_t>> (&load)(const PersonalQuest&, const PersonalQuest&, float);
    bool (&running)(float, float, bool);
    bool (&canCarry)(uint32_t, uint32_t, uint32_t, int32_t);
    bool (&finishCast)(uint32_t, uint32_t);
    std::optional<float> (&resume)(const std::map<uint8_t, float>&, uint8_t, float);
};

// Local player only, between frames. FormState must have its checks and scoped form ID hooks installed.
// Operations report submission. On failure after a mutation, reread the player before taking further action.
[[nodiscard]] std::optional<PersonalState> ReadPersonal(PlayerCharacter& aPlayer, const PersonalChecks& aChecks);
[[nodiscard]] std::array<uint32_t, 3> HeldMagic(const PlayerCharacter& aPlayer);
[[nodiscard]] bool SelectMagic(PlayerCharacter& aPlayer, uint32_t aSlot, uint32_t aForm);
[[nodiscard]] bool RestoreFavorites(const PlayerCharacter& aPlayer, std::span<const Favorite> aFavorites);
[[nodiscard]] bool RestoreGlobals(const PlayerCharacter& aPlayer, const PersonalState& aState,
                                  const PersonalChecks& aChecks);
[[nodiscard]] bool RestoreEffects(PlayerCharacter& aPlayer, std::span<const uint32_t> aCasts,
                                  const std::map<uint32_t, std::map<uint8_t, float>>& aElapsed,
                                  const PersonalChecks& aChecks);

[[nodiscard]] std::optional<PersonalCondition> ReadPersonalCondition(const PlayerCharacter& aPlayer);
[[nodiscard]] bool RestoreCondition(PlayerCharacter& aPlayer, const PersonalState& aState,
                                    const std::array<float, 3>& aDeltas, std::optional<bool> aFirstPerson);
} // namespace Coop::Native
