#include <Messages/StoryCallMessages.h>
#include <game/Game.h>
#include <scripts/rules/Orders.h>

namespace Coop
{
void Game::Live::RunScripts()
{
    if (!session.AcceptingInput())
        return;
    std::vector<ScriptProfile> profiles;
    uint64_t version{};
    int64_t gold{};
    if (host)
    {
        const auto& items = host->inventory;
        const auto& playing = host->visits.records.Read().playing;
        profiles.reserve(items.JoinOrder().size());
        for (const auto id : items.JoinOrder())
        {
            const auto it = playing.find(id);
            const auto* sheet = it != playing.end() && it->second.sheet ? &*it->second.sheet : nullptr;
            const auto& player = items.Player(id);
            profiles.push_back({id, player.body, items.Contents(id), sheet, player.alive});
        }
        version = items.RosterVersion();
        const auto previous = scripts.Input()->View()->balances;
        if (!previous || previous->version != version)
            gold = items.QuantityFor(session.Local(), kGold, {Operation::WorldScript});
    }
    scripts.Publish(loop, copies.View(loop), copies.Sources(loop), profiles, version, gold);
    scripts.Present(loop, copies.View(loop));
}

void Game::OrderScript(PlayerId aSender, const ScriptAction& aRequest)
{
    auto& host = *m_live->host;
    const auto* current = host.inventory.FindPlayer(aRequest.player);
    const auto player = current ? host.Facts(current->body.actor) : ActorFacts{};
    const auto order = DecideScriptOrder(m_hostId, aSender, aRequest, player, host.Facts(aRequest.target.actor));
    if (order.charge)
    {
        const ScriptPayment payment(aRequest.item, aRequest.watch);
        host.inventory.Charge(aRequest.player, aRequest.item, aRequest.count, payment.For(*order.charge));
    }
    if (order.menu)
        HostOutput(m_live->session).SendTo(aRequest.player, MessageFrom<NotifyScriptMenu>(*order.menu));
}
} // namespace Coop
