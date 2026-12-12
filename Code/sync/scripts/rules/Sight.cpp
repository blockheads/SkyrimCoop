#include <scripts/rules/Sight.h>

namespace Coop
{
bool CanCheckSight(const SightCheck& aCheck, ActorLife aLocal)
{
    if (aCheck.ticket == ActionId{} || aCheck.viewer != aLocal || aLocal == ActorLife{})
        return false;
    const auto& target = aCheck.target;
    if (target.placed)
        return target.placed < 0xff000000 && target.placed != 0x14 && target.body == ActorLife{};
    return target.body.actor != SubjectId{} && target.body.life != LifeId{};
}

bool AcceptSight(PlayerId aSender, const ActorFacts& aPlayer, const SightCheck& aPending, const SightReport& aReply)
{
    return aPlayer.player && aPlayer.alive && aPlayer.owner == aSender && CanCheckSight(aPending, aPlayer.body) &&
           aPending == aReply.check && (aReply.ready || !aReply.sees);
}

bool AskAgain(uint64_t aNow, uint64_t aSent, bool aPending)
{
    // Keep one outstanding ticket. A travel hold can discard input even on the reliable lane.
    return aNow >= aSent && aNow - aSent >= (aPending ? 2000u : 100u);
}
} // namespace Coop
