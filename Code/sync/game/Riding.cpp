#include <Messages/RideMessages.h>
#include <game/Game.h>
#include <mounts/rules/Boarding.h>
#include <party/rules/Actors.h>

namespace Coop
{
ActorRole Game::Host::GraphRole(ActorLife aBody) const
{
    const auto* actor = actors.Role(aBody.actor);
    if (!actor || actor->body != aBody)
        return {};
    auto role = *actor;
    role.owner = HorseWriter(mounts.FindHorse(aBody.actor), aBody, role.owner);
    return role;
}

void Game::Host::ReportHorse(PlayerId aSender, const HorseReport& aReport)
{
    const auto horse = aReport.horse;
    const auto npc = aReport.npc ? Facts(aReport.npc->actor) : ActorFacts{};
    if (mounts.Report(aSender, aReport, Facts(horse.actor), npc, aReport.npc && actors.Retired(*aReport.npc)))
        motion.OnEdit(aSender, actors.Role(horse.actor),
                      {MotionChange::Start, {horse, {}, aReport.tick, aReport.place}});
}

void Game::Host::Drive(const std::optional<DriveChange>& aChange)
{
    if (!aChange)
        return;
    followers.Ride(aChange->driver, aChange->horse, aChange->begin);
    // Stream generations are local to a writer. A new driver must begin with its own graph point.
    const auto* driver = actors.Role(aChange->driver.actor);
    const auto* horse = actors.Role(aChange->horse.actor);
    if (RetireHorseGraph(driver, horse))
        graphs.Retire(aChange->horse);
    if (aChange->begin)
        motion.StartDriving(horse, driver);
    else
        motion.StopDriving(aChange->driver, aChange->last);
}

void Game::Live::RideNotice(const NotifyMessage& aNotice)
{
    if (const auto* horse = MessageAs<NotifyHorse>(aNotice))
    {
        const auto owner = copies.View(loop).host;
        animation.Writer(loop, horse->body, HorseWriter(horse, horse->body, owner), owner);
    }
    mounts.OnNotice(loop, aNotice);
}

void Game::Live::CaptureMotion(uint64_t aNow)
{
    const auto population = copies.Sources(loop);
    const auto sources = mounts.Sources(loop, population);
    // A guest records its horse through the copy registration. It never joins the local NPC census.
    mounts.Publish(loop, host ? sources : population, aNow, host.has_value());
    if (const auto last = motion.Capture(loop, sources, copies.View(loop), aNow, mounts.Driving(), mounts.RidingAlong(),
                                         stealth.Light(copies.View(loop).local)))
        mounts.FinalSample(loop, *last);
}
} // namespace Coop
