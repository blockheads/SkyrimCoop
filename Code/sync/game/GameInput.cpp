#include <game/Game.h>
#include <game/GameInput.h>

namespace Coop
{
void GameInput::Deliver(Game& aGame, bool aReady)
{
    const auto current = aReady ? aGame.Rides().Inputs() : nullptr;
    if (rides.load() != current)
        rides.store(current);
    for (const auto object : appeared.Drain())
        aGame.Items().Appeared(aGame.World(), object);
    for (const auto item : changed.Drain())
        aGame.Items().StackChanged(item);
    if (aReady)
        for (const auto object : pickups.Drain())
            aGame.Items().PickUp(object);
}
} // namespace Coop
