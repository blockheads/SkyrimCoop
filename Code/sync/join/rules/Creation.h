#pragma once
#include <cstdint>

namespace Coop
{
// Start at Begin. Act once when the step changes, between frames. An unchanged step waits.
enum class CreationStep : uint8_t
{
    Begin,
    ReturnToMenu,
    EnterRoom,
    Dress,
    OpenMenu,
    Customize,
    Finalize,
    AddRaceSpells,
    Complete,
    Failed
};

struct CreationFacts
{
    bool available{};
    bool mainMenu{};
    bool loading{};
    bool inRoom{}; // The new player has a model in the start cell.
    bool dressed{};
    bool raceMenu{};
    bool naming{}; // Message box or text entry.
    bool named{};
    bool spellsGiven{};
    bool refused{};
    bool expired{}; // Start a fresh engine deadline on entering Finalize.
};

[[nodiscard]] CreationStep DecideCreation(CreationStep aStep, const CreationFacts& aFacts);
} // namespace Coop
