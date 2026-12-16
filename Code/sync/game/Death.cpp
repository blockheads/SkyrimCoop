#include <Messages/DeathMessages.h>
#include <death/rules/Life.h>
#include <game/Game.h>
#include <party/rules/Actors.h>

namespace Coop
{
void Game::Host::Fall(PlayerId aSender, const PlayerFall& aReport)
{
    const auto victim = Facts(aReport.body.actor);
    if (!AcceptFall(aSender, victim, aReport.body) || pairs.Confirm(aSender, victim))
        return;
    const auto killer = Facts(aReport.killer.actor);
    EndLife(victim.body, nullptr, PlayerKiller(killer, aReport.killer));
}

void Game::Host::EndLife(ActorLife aBody, const Fatality* apCredit, ActorLife aKiller)
{
    const auto actor = Facts(aBody.actor);
    if (!deaths.EndLife(actor, aBody, apCredit, aKiller))
        return;
    actors.Died(aBody);
    magic.Stop(aBody);
    combat.Gone(aBody);
    const auto effect = AfterDeath(actor, apCredit != nullptr);
    if (effect.player)
    {
        auto player = inventory.Player(actor.owner);
        player.alive = false;
        inventory.SetPlayer(loop, actor.owner, player);
        tools.Life(loop, actor.owner, aBody, false);
        Drive(mounts.Gone(aBody));
    }
    if (effect.credited && apCredit)
        motion.Fall(*apCredit);
    if (effect.fall)
        motion.Fall(aBody, *effect.fall);
    if (effect.stopPair)
        StopPair(aBody);
}

bool Game::Host::Wait(PlayerId aPlayer, const Character& aChoice)
{
    if (!visits.Wait(aPlayer, aChoice))
        return false;
    tools.Wait(loop, aPlayer, aChoice.body, aChoice.sheet);
    HostOutput(session).SendTo(aPlayer, MessageFrom<NotifyRecovery>({aChoice.body, RecoveryStage::Waiting}));
    return true;
}

void Game::RecoverPlayers()
{
    auto& live = *m_live;
    const bool paused = live.deaths.Observe(loop, live.copies.View(loop));
    if (!live.host || !live.host->deaths.Active())
        return;
    auto& host = *live.host;
    std::vector<PartyLife> party;
    for (const auto player : host.inventory.JoinOrder())
    {
        const auto& actor = host.inventory.Player(player);
        party.push_back({player, actor.body, actor.alive, PartyCombat(actor.alive, host.combat.Fighting(actor.body)),
                         host.travel.SettledAt(player), host.travel.Returning(player)});
    }
    for (const auto& order : host.deaths.Update(party, m_now, paused))
    {
        switch (order.step)
        {
        case RecoveryStep::Travel:
            host.travel.ReturnTo(loop, order.player, order.move, m_now);
            break;
        case RecoveryStep::Cancel:
            host.travel.CancelReturn(loop, order.player, order.move.trip);
            break;
        case RecoveryStep::Stand:
            SetPlayer(order.player, {order.body});
            if (const auto* role = host.actors.Role(order.body.actor); role && role->body == order.body)
            {
                live.deaths.AwaitCaster(loop, live.copies.View(loop), order.player, order.body);
                host.motion.Restore(*role, {ActorSample{order.body, {}, 0, order.move.target.place}});
            }
            break;
        case RecoveryStep::Wait:
            break;
        }
    }
}
} // namespace Coop
