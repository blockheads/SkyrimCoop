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
    const auto& view = copies.View(loop);
    std::vector<Leader> party;
    for (const auto& [id, progress] : host->visits.records.Read().playing)
    {
        const auto& player = host->inventory.Player(id);
        auto& leader = party.emplace_back(Leader{id, progress.character, player.body, player.alive});
        if (const auto it = view.actors.find(player.body.actor);
            it != view.actors.end() && it->second.record.actor.body == player.body)
        {
            const auto& row = it->second;
            leader.sneaking = row.record.actor.state.sneaking;
            leader.registration = row.binding ? row.binding->registration : 0;
            leader.ready = row.ready;
        }
    }
    if (host->followers.BetweenFrames(loop, copies.Sources(loop), copies.Teammates(loop), party, aNow))
        static_cast<void>(host->visits.records.Edit());
}
} // namespace Coop
