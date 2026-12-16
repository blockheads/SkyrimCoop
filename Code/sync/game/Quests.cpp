#include <game/Game.h>

namespace Coop
{
void Game::Live::QuestsBetweenFrames(QuestPort& aPort, uint64_t aNow)
{
    if (!session.AcceptingInput())
        return;
    if (host)
        host->quests.BetweenFrames(loop, aPort, *quests.Input(), *scripts.Input()->View(), copies.View(loop),
                                   [this](uint32_t form) { return host->objects.Id(form); }, aNow);
    else
        quests.BetweenFrames(loop, copies.View(loop), [this](ObjectId id) { return objects.ReplicaOf(id); }, aNow);
}
} // namespace Coop
