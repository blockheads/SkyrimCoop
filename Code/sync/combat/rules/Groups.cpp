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

std::optional<Fight> ResolveFight(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor,
                                  std::span<const ActorFacts> aEnemies)
{
    if (!AcceptFight(aSender, aFight, aActor) || aFight.enemies.size() != aEnemies.size())
        return {};
    Fight active{aFight.body, aFight.state, aFight.group};
    for (size_t i = 0; i < aEnemies.size(); ++i)
    {
        const auto& foe = aEnemies[i];
        if (foe.body != aFight.enemies[i] || !foe.alive || foe.body == aActor.body || (foe.player && aActor.player) ||
            std::ranges::find(active.enemies, foe.body) != active.enemies.end())
            continue;
        active.enemies.push_back(foe.body);
        if (aFight.target == foe.body)
            active.target = foe.body;
    }
    return active;
}

bool InFight(const Fights& aFights, ActorLife aPlayer)
{
    return std::ranges::any_of(aFights, [&](const auto& aRow) {
        const auto& fight = aRow.second;
        return fight.state &&
               (fight.body == aPlayer || std::ranges::find(fight.enemies, aPlayer) != fight.enemies.end());
    });
}

bool SamplesFight(const ActorRecord& aRecord, PlayerId aHere)
{
    return aRecord.owner == aHere && !aRecord.actor.state.dead;
}

bool ReportsFight(const Fight* apSeen, const Fight& aFight)
{
    // An actor that has never fought has nothing to say.
    return apSeen ? *apSeen != aFight : aFight.state || aFight.group;
}

bool BlockCombat(ActorMode aMode, bool aPresenting)
{
    return !aPresenting && aMode != ActorMode::Local;
}

bool HoldGroup(size_t aMembers, size_t aCopies)
{
    return aMembers && aMembers == aCopies;
}

CombatStep DecideCombatUpdate(ActorMode aMode, bool aSearches)
{
    if (aMode == ActorMode::Local)
        return CombatStep::Native;
    return aSearches ? CombatStep::Search : CombatStep::Skip;
}

bool RestoreStopped(CombatSide aSide)
{
    return aSide == CombatSide::OtherPlayer || aSide == CombatSide::NpcCopy;
}

AttackQuery JudgeAttack(CombatSide aOther, uint8_t aFlags, bool aPresenting, bool aProvoked)
{
    if (aPresenting || aProvoked)
        return {true, aFlags};
    // 0xFF treats a non-player's own list of foes as evidence against it.
    // A player's mirrored list must not start a reciprocal fight.
    if (aFlags == 0xFF && aOther == CombatSide::OtherPlayer)
        return {false, 0};
    return {false, aFlags};
}

bool ShowsFight(const Representation& aRow, PlayerId aHere)
{
    return aRow.binding && aRow.record.owner != aHere;
}

bool DisplayChanged(const FightDisplay& aShown, const Representation& aRow)
{
    return aShown.binding != aRow.binding || aShown.dead != aRow.record.actor.state.dead || aShown.ready != aRow.ready;
}

bool RefreshFight(const ActorRecord& aRecord, const Fight* apFight, const std::set<SubjectId>& aChanged,
                  const FightGroups& aGroups)
{
    if (aChanged.contains(aRecord.actor.body.actor))
        return true;
    if (aChanged.empty() || !apFight)
        return false;
    // A group shares its target array. A flagged player's synthetic group
    // also depends on the NPCs listing that player as an enemy.
    return (aRecord.player && !apFight->group) ||
           (apFight->group && aGroups.contains({aRecord.owner, *apFight->group})) ||
           std::ranges::any_of(apFight->enemies, [&](ActorLife aBody) { return aChanged.contains(aBody.actor); });
}

DisplayPlan PlanDisplay(uint64_t aUntil, bool aRefresh, uint64_t aNow)
{
    if (!aRefresh && !aUntil)
        return {};
    const auto until = aUntil ? aUntil : aNow + 1000;
    if (aNow >= until)
        return {0, false, true};
    return {until, true, false};
}

ActorLife OpeningTarget(const Fight& aFight, std::span<const ActorLife> aPresent)
{
    const auto present = [&](ActorLife aBody) { return std::ranges::find(aPresent, aBody) != aPresent.end(); };
    if (present(aFight.target))
        return aFight.target;
    const auto enemy = std::ranges::find_if(aFight.enemies, present);
    return enemy == aFight.enemies.end() ? ActorLife{} : *enemy;
}

ActorLife GroupToJoin(SubjectId aActor, uint64_t aWanted, std::span<const GroupHolder> aHolders)
{
    const auto holder = std::ranges::find_if(aHolders, [&](const GroupHolder& aHolder) {
        return aHolder.body.actor != aActor && aHolder.group == aWanted && aHolder.native;
    });
    return holder == aHolders.end() ? ActorLife{} : holder->body;
}

GroupWork AfterGroup(bool aGroup)
{
    // A native refusal can leave a member without a controller. Do not
    // create a second group on a timer. Wait for a new owner observation.
    return aGroup ? GroupWork::Fill : GroupWork::Done;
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
