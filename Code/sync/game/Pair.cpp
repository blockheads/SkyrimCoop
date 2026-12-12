#include <Messages/PairMessages.h>
#include <game/Game.h>

namespace Coop
{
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
