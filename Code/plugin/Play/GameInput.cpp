#include <game/Game.h>
#include <plugin/Play/GameInput.h>

namespace Coop
{
void GameInput::Deliver(Game& aGame, bool aReady)
{
    for (const auto object : appeared.Drain())
        aGame.Items().Appeared(aGame.World(), object);
    for (const auto item : changed.Drain())
        aGame.Items().StackChanged(item);
    if (aReady)
        for (const auto object : pickups.Drain())
            aGame.Items().PickUp(object);
}
} // namespace Coop
