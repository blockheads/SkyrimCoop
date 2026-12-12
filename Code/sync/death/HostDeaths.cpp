#include <Messages/PairMessages.h>
#include <death/HostDeaths.h>
#include <death/rules/Life.h>

namespace Coop
{
bool HostDeaths::EndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit)
{
    if (!CanEndLife(aCurrent, aVictim, apCredit))
        return false;
    // Late arrivals get the actor's dead state. This one-time event is only for current games.
    if (apCredit)
        m_out.Broadcast(MessageFrom<NotifyPairDeath>(*apCredit));
    return true;
}
} // namespace Coop
