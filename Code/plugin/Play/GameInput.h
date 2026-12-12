#pragma once
#include <Values/Identity.h>
#include <atomic>
#include <core/Posted.h>

namespace Coop
{
class Game;
// A callback holds an inbox for one world, never a Game or an engine reference.
struct GameInput
{
    Posted<SubjectId> pickups;
    Posted<SubjectId> appeared;
    Posted<ItemId> changed;
    std::atomic<bool> replaced;

    void Deliver(Game& aGame, bool aReady);
};
} // namespace Coop
