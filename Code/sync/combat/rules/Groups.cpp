#include <algorithm>
#include <combat/rules/Groups.h>

namespace Coop
{
const ActorRecord* LivingCombatant(const CopyView& aView, ActorLife aBody)
{
    const auto it = aView.actors.find(aBody.actor);
    if (it == aView.actors.end() || it->second.record.actor.body != aBody || it->second.record.actor.state.dead)
        return nullptr;
    return &it->second.record;
}

bool FightingNow(const CopyView& aView, const Fights& aFights, PlayerId aPlayer)
{
    const auto concerned = [&](ActorLife aBody) {
        const auto* actor = LivingCombatant(aView, aBody);
        return actor && actor->player && (aPlayer == PlayerId{} || actor->owner == aPlayer);
    };
    for (const auto& [id, fight] : aFights)
        if (LivingCombatant(aView, fight.body) &&
            ((fight.state && concerned(fight.body)) || std::ranges::any_of(fight.enemies, concerned)))
            return true;
    return false;
}

Fight CopyFight(const CopyView& aView, const Fights& aFights, const ActorRecord& aRecord)
{
    const auto body = aRecord.actor.body;
    const auto it = aFights.find(body.actor);
    if (aRecord.actor.state.dead || it == aFights.end() || it->second.body != body)
        return {body};
    Fight show = it->second;
    if (aRecord.player && show.state && !show.group)
    {
        // 41238 can flag a player with no group. Its foes are the NPCs targeting it.
        show.group = UINT32_MAX;
        for (const auto& [id, battle] : aFights)
        {
            const auto* foe = LivingCombatant(aView, battle.body);
            if (foe && !foe->player && std::ranges::find(battle.enemies, body) != battle.enemies.end())
                show.enemies.push_back(battle.body);
        }
    }
    return show;
}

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
