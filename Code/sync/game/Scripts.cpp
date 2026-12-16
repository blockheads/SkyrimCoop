#include <Messages/CharacterSheetMessages.h>
#include <Messages/StoryCallMessages.h>
#include <core/Lookup.h>
#include <game/Game.h>
#include <party/rules/Delivery.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
void Game::Live::PublishScripts()
{
    std::vector<ScriptProfile> profiles;
    uint64_t version{};
    int64_t gold{};
    if (host)
    {
        const auto input = scripts.Input();
        input->refusedFields.store(host->rewards.Refusals(), std::memory_order_relaxed);
        const auto& items = host->inventory;
        profiles.reserve(items.JoinOrder().size());
        for (const auto id : items.JoinOrder())
        {
            const auto& player = items.Player(id);
            ScriptProfile profile{id, player.body, items.Contents(id), player.alive};
            if (id != session.Local())
            {
                profile.travelling = travel.Enabled() && host->travel.InTransit(id);
                if (const auto* record = Find(host->visits.records.Read().playing, id))
                    profile.counters = record->counters;
            }
            profiles.push_back(std::move(profile));
        }
        version = items.RosterVersion();
        const auto previous = input->View()->balances;
        if (!previous || previous->version != version)
            gold = items.QuantityFor(session.Local(), kGold, {Operation::WorldScript});
    }
    scripts.Publish(loop, copies.View(loop), copies.Sources(loop), profiles, version, gold);
}

void Game::Live::RunScripts(uint64_t aNow, WorldPort* apObjects)
{
    // A delivered method captures its player when Skyrim queues the VM query.
    if (session.AcceptingInput())
        PublishScripts();
    if (!scripts.Present(loop, copies.View(loop), aNow))
        tools.Refuse("The character is unavailable. Try talking to them again.");
    if (!session.AcceptingInput())
        return;
    scripts.Stats(loop, copies.View(loop), aNow);
    if (host)
        scripts.Gifts(loop, holders.Available() ? &copies.View(loop) : nullptr);
    const ScriptObjects links{
        [this](ObjectAddress address) {
            const auto id = host->objects.Id(address.form);
            return host->objects.CreatedAddress(id) == address ? id : ObjectId{};
        },
        [this](ObjectId id) { return objects.ReplicaOf(id); },
        [this, apObjects](ObjectId id) {
            if (apObjects)
                host->objects.DisablePlaced(loop, *apObjects, id);
        },
        [this](ObjectAddress address) { host->objects.DiscardPlaced(loop, address); }};
    scripts.Placements(loop, copies.View(loop), copies.Sources(loop), links, aNow);
}

void Game::CollectGrants(Host& aHost)
{
    if (const auto sheet = aHost.rewards.TakeSheet())
    {
        const auto& local = aHost.visits.records.Read().playing.at(m_hostId);
        aHost.RecordCharacter(m_hostId, local.character, aHost.inventory.Player(m_hostId).body, *sheet, 0);
    }
    for (auto& grant : m_live->scripts.Input()->DrainGrants())
    {
        const auto* owner = Find(aHost.visits.records.Read().playing, grant.only);
        const auto body = owner ? std::optional{aHost.inventory.Player(grant.only).body} : std::nullopt;
        const auto destination = DirectGrant(grant.only, grant.body, body);
        if (destination == GrantDestination::Party)
            static_cast<void>(Grant({.change = std::move(grant.reward)}));
        else if (destination == GrantDestination::Personal)
        {
            const Payloads::RewardDelivery direct{owner->character, 0, std::move(grant.reward), false, grant.body};
            HostOutput(aHost.session).SendTo(grant.only, MessageFrom<NotifyStoryReward>(direct));
        }
    }
}

void Game::OrderScript(Host& aHost, PlayerId aSender, const ScriptAction& aRequest)
{
    const auto* current = aHost.inventory.FindPlayer(aRequest.player);
    const auto player = current ? aHost.Facts(current->body.actor) : ActorFacts{};
    const auto order = DecideScriptOrder(m_hostId, aSender, aRequest, player, aHost.Facts(aRequest.target.actor),
                                         m_live->quests.Input()->Shared(aRequest.stage.quest));
    if (order.stage)
        m_live->scripts.RequestStage(loop, aRequest, m_live->travel.Enabled() && aHost.travel.InTransit(aSender));
    if (order.charge || order.items)
        aHost.holders.Script(loop, aRequest, order.charge);
    if (order.menu)
        HostOutput(m_live->session).SendTo(aRequest.player, MessageFrom<NotifyScriptMenu>(*order.menu));
}
} // namespace Coop
