#include <game/Game.h>

namespace Coop
{
void Game::Live::PhysicsBetweenFrames(uint64_t aNow)
{
    physics.BetweenFrames(loop, copies.View(loop), copies.Sources(loop), motion, host ? &host->physics : nullptr, aNow);
}
} // namespace Coop
