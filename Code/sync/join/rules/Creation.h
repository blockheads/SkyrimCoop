#pragma once
#include <cstdint>
#include <join/CreationTypes.h>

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
    Settle,
    Closing, // An operation was refused or the join ended while Skyrim owned a menu.
    Complete,
    Failed
};

struct CreationFacts
{
    CreationMenus menus;
    bool available{};
    bool inRoom{}; // The new player has a model in the start cell.
    bool dressed{};
    bool named{};
    bool spellsGiven{};
    uint64_t settlingMs{}; // Since the race spell call returned in the start room.
    uint64_t quietMs{};    // Since the last observed progress change in that window.
    bool cancelled{};
    bool expired{};
};

[[nodiscard]] CreationStep DecideCreation(CreationStep aStep, const CreationFacts& aFacts) noexcept;
struct CreationReads
{
    uint64_t since{};
    bool room{}, outfit{}, spells{}, availability{}, name{}, startup{};
};
[[nodiscard]] CreationReads ObserveCreation(CreationStep aStep, const CreationMenus& aMenus, bool aCancelled,
                                             bool aWasLoading, uint64_t aSince, uint64_t aNow);
struct PerformedCreation
{
    CreationStep next{};
    bool displaced{};
};
[[nodiscard]] PerformedCreation AfterCreationStep(CreationStep aRequested, bool aAccepted);
[[nodiscard]] StarterOutfit CreationOutfit();
} // namespace Coop
