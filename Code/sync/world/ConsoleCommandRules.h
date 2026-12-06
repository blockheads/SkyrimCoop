#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// Engine Script::LookupFunction (21963) table split: < 0x1000 are local console/debug commands, >= 0x1000 are script/world functions.
inline constexpr uint32_t kScriptFunctionOpcodeBase = 0x1000;

// Where a typed console line executes when a guest runs it.
enum class ConsoleRoute
{
    kLocal,
    kHost,
};

// Strips a leading `<target>.` prefix before the first whitespace and trims outer ASCII spaces.
[[nodiscard]] std::string StripConsoleTargetPrefix(std::string_view aLine);

// Returns true for world-creating console spawn commands (`placeatme`, `placeleveledactoratme`).
[[nodiscard]] bool IsConsoleSpawnCommand(std::string_view aName) noexcept;

// Decides whether a guest's console command runs locally or routes to the host. aPlayersProgress: its handler's own
// code changes this game's player's progression (TeachWord, UnlockWord: docs/re/systems/console.md). aNamesOwnQuest:
// the line names a quest of this game's own (PlayerNatives::IsOwnQuest, SystemQuests) or its global.
[[nodiscard]] ConsoleRoute ClassifyConsoleCommand(uint32_t aOpcode, std::string_view aName, bool aReferenceFunction,
                                                  bool aConditionFunction, bool aTargetIsLocalPlayer,
                                                  bool aPlayersProgress = false, bool aNamesOwnQuest = false) noexcept;

// Whether a guest's console line changes a quest of this game's own: a 'set' (opcode 0x15) by its destination global
// alone (`set TimesAsked to PlayerIsVampire` writes a shared global), a function by its form params.
template <class TIsOwnQuest, class TIsOwnGlobal>
[[nodiscard]] bool NamesOwnQuest(uint32_t aOpcode, uint32_t aDestination, std::span<const uint32_t> aForms,
                                 TIsOwnQuest&& aIsOwnQuest, TIsOwnGlobal&& aIsOwnGlobal) noexcept
{
    if (aOpcode == 0x15)
        return aDestination && aIsOwnGlobal(aDestination);
    for (const uint32_t cForm : aForms)
        if (cForm && aIsOwnQuest(cForm))
            return true;
    return false;
}
