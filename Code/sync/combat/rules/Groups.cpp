#include <algorithm>
#include <combat/rules/Groups.h>

namespace Coop
{
bool AcceptFight(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor)
{
    if (!aActor.alive || aActor.owner != aSender || aFight.body != aActor.body || aFight.state > 2 ||
        aFight.enemies.size() > 128 || (!aFight.group && (!aFight.enemies.empty() || aFight.target != ActorLife{})))
        return false;
    return aFight.target == ActorLife{} || std::ranges::find(aFight.enemies, aFight.target) != aFight.enemies.end();
}

GroupStep MatchGroup(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget, bool aActive)
{
    if (aController)
        return aWanted && aWanted == aHeld ? GroupStep::Keep : GroupStep::Stop;
    if (!aWanted)
        return GroupStep::Keep;
    if (aShared)
        return GroupStep::Join;
    if (aTarget)
        return GroupStep::Start;
    return aActive ? GroupStep::Empty : GroupStep::Keep;
}
} // namespace Coop
