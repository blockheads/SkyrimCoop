#pragma once
#include <Values/Identity.h>
#include <atomic>
#include <core/Posted.h>
#include <holders/HolderTypes.h>
#include <memory>
#include <time/TimeTypes.h>

namespace Coop
{
class Game;
class RideInputs;
class TravelGate;
// A callback holds an inbox for one world, never a Game or an engine reference.
struct GameInput
{
    Posted<SubjectId> pickups;
    Posted<SubjectId> appeared;
    Posted<ItemId> changed;
    std::atomic<std::shared_ptr<TravelGate>> travel;
    Posted<HolderInput> holders;
    Posted<uint32_t> holderChanges;
    std::atomic<bool> readersFinished;
    std::atomic<std::shared_ptr<RideInputs>> rides;
    Posted<std::optional<RestChoice>> rest; // no choice means Cancel
    // Load notifications reach this inbox during transfer. Local actions require an installed seat.
    std::atomic<bool> replaced;
    std::atomic<bool> playing;
    [[nodiscard]] bool CanAct() const noexcept
    {
        return playing && !replaced;
    }

    void Deliver(Game& aGame, bool aReady);
};
} // namespace Coop
