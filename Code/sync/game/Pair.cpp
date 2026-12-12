#include <Messages/PairMessages.h>
#include <core/Lookup.h>
#include <game/Game.h>

namespace Coop
{
bool Game::SelectPair(const Attack& aAttack, PairSource aSource)
{
    const auto actors = m_live->copies.Status();
    if (!actors)
        return false;
    const auto* attacker = Find(actors->actors, aAttack.attacker.actor);
    return m_live->kills.Select(loop, aAttack, aSource, attacker ? &attacker->record : nullptr);
}

void Game::Host::EndLife(ActorLife aBody, const Fatality* apCredit)
{
    const auto actor = Facts(aBody.actor);
    if (!deaths.EndLife(actor, aBody, apCredit))
        return;
    actors.Died(aBody);
    combat.Gone(aBody);
    if (actor.player)
    {
        auto player = inventory.Player(actor.owner);
        player.alive = false;
        inventory.SetPlayer(loop, actor.owner, player);
    }
    if (apCredit)
        motion.Fall(*apCredit);
}

void Game::Host::StopPair(ActorLife aBody)
{
    if (const auto confirmed = pairs.Gone(aBody))
        EndLife(*confirmed, nullptr);
}

bool Game::Host::OnPair(PlayerId aSender, const RequestMessage& aRequest)
{
    if (const auto* attack = MessageAs<RequestPair>(aRequest))
        pairs.Select(aSender, *attack, Facts(attack->attacker.actor), Facts(attack->victim.actor));
    else if (const auto* step = MessageAs<RequestPairStep>(aRequest))
    {
        if (const auto confirmed = pairs.Step(aSender, *step, Facts(step->attacker.actor), Facts(step->victim.actor)))
            EndLife(*confirmed, nullptr);
    }
    else if (const auto* blow = MessageAs<RequestBlow>(aRequest))
    {
        if (const auto accepted = pairs.Finish(aSender, *blow, Facts(blow->attacker.actor), Facts(blow->victim.actor)))
            EndLife(accepted->blow.victim, &*accepted);
    }
    else if (const auto* drag = MessageAs<RequestBodyDrag>(aRequest))
        motion.Drag(aSender, actors.Role(drag->dragger.actor), *drag);
    else
        return false;
    return true;
}
} // namespace Coop
