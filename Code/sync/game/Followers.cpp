#include <game/Game.h>

namespace Coop
{
void Game::FollowerChanged(FollowerEvent aEvent)
{
    if (m_live->host && AcceptingInput())
        m_live->host->followers.Changed(aEvent);
}

void Game::Live::FollowersBetweenFrames(uint64_t aNow)
{
    if (!host || !session.AcceptingInput())
        return;
    std::vector<Leader> party;
    for (const auto& [id, progress] : host->visits.records.Read().playing)
    {
        const auto& player = host->inventory.Player(id);
        party.push_back({id, progress.character, player.body, player.alive});
    }
    if (host->followers.BetweenFrames(loop, copies.Sources(loop), party, aNow))
        static_cast<void>(host->visits.records.Edit());
}
} // namespace Coop
