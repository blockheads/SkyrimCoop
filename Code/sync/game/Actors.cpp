#include <game/Game.h>
#include <party/rules/Actors.h>
#include <vector>

namespace Coop
{
ActorFacts Game::Host::Facts(SubjectId aId) const
{
    if (const auto* role = actors.Role(aId))
        return {role->body, role->owner, role->player, role->alive, activities.Use(role->body)};
    return {};
}

void Game::Host::Retire(ActorLife aBody)
{
    stealth.Retire(aBody);
    magic.Gone(aBody);
    combat.Retire(aBody);
    StopPair(aBody);
    Drive(mounts.Gone(aBody));
    physics.Retire(aBody);
    motion.Retire(aBody);
    graphs.Retire(aBody);
    holders.Retire(loop, aBody);
    objects.Retire(loop, aBody);
}

void Game::Host::ReportFight(PlayerId aSender, const Fight& aFight)
{
    std::vector<ActorFacts> enemies;
    enemies.reserve(aFight.enemies.size());
    for (const auto enemy : aFight.enemies)
        enemies.push_back(Facts(enemy.actor));
    combat.Report(aSender, aFight, Facts(aFight.body.actor), enemies);
}

void Game::Host::AfterActorReport(PlayerId aSender, const ActorReport& aReport)
{
    const auto* role = actors.Role(aReport.body.actor);
    const auto* record = actors.Record(aReport.body.actor);
    const auto effect = AfterReport(aSender, aReport, role, record);
    if (effect.pools)
    {
        visits.records.UseActorPools(aSender, true);
        tools.Observe(loop, *record);
    }
    if (!effect.stopActivities)
        return;
    magic.Stop(role->body);
    combat.Gone(role->body);
    StopPair(role->body);
    Drive(mounts.Gone(role->body));
}
} // namespace Coop
