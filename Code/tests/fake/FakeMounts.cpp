#include <catch2/catch.hpp>
#include <fake/FakeMounts.h>
#include <mounts/rules/Boarding.h>
#include <utility>

namespace Coop::Tests
{
std::optional<ActorKey> FakeMounts::Key(ActorLife aBody) const
{
    if (hidden.contains(aBody.actor))
        return {};
    if (const auto it = playback.local.find(aBody.actor); it != playback.local.end() && it->second.body == aBody)
        return it->second;
    const auto& rows = playback.copies.actors;
    if (const auto it = rows.find(aBody.actor); it != rows.end() && it->second.key.body == aBody)
        return it->second.key;
    return {};
}

bool FakeMounts::Live(const MountNodes& aNodes) const
{
    return Key(aNodes.rider.body) == aNodes.rider && Key(aNodes.horse.body) == aNodes.horse;
}

SeatView FakeMounts::Observe(WorldId, ActorLife aRider, ActorLife aHorse) const
{
    SeatView view;
    const auto rider = Key(aRider);
    const auto horse = Key(aHorse);
    if (rider && horse)
        view.nodes = MountNodes{*rider, *horse};
    const auto id = aRider.actor;
    if (links.contains(id))
        view.link = links.at(id);
    if (slots.contains(aHorse.actor))
        view.slot = slots.at(aHorse.actor);
    if (controllers.contains(id))
        view.controller = controllers.at(id);
    if (graphs.contains(id))
        view.graph = graphs.at(id);
    view.pending = pending;
    view.nativeStarted = quickReturn;
    view.gettingOnOff = gettingOnOff;
    view.riderPairClip = riderPairClip;
    view.mounted = links.contains(id);
    view.sitState = view.mounted && !standing.contains(id) ? 3 : 0;
    view.seatedPose = !standing.contains(id);
    view.exitPlaying = exiting.contains(id);
    view.steering = steering.contains(id);
    view.tick = tick;
    return view;
}

void FakeMounts::Attach(const MountNodes& aNodes, ActionId aAction, uint64_t aPress)
{
    if (!Live(aNodes) || links.contains(aNodes.rider.body.actor))
        return;
    ++attaches;
    const Interaction link{aNodes.rider.world, aNodes.rider.body, aNodes.horse.body, ++serial, aPress, aAction};
    links.emplace(link.rider.actor, link);
    slots.emplace(link.horse.actor, link);
    suppressed.insert(link.rider.actor);
}

// Occupied horses enter through Activate. For a free horse Skyrim calls 37905 and can attach before it returns.
bool FakeMounts::Activate(Game& aGame, ActorLife aRider, ActorLife aHorse)
{
    const auto* horse = aGame.Rides().Current(aHorse.actor);
    const auto world = aGame.World();
    const auto before = Observe(world, aRider, aHorse);
    if (!horse || !aGame.AcceptingInput() || !CanApproach(before) || before.pending)
        return false;
    const auto input = aGame.Rides().Inputs();
    if (const auto* ride = std::get_if<Driven>(&horse->state))
        return input->Board(world, aHorse, ride->driver.body, true);
    const auto press = input->Begin(world, aRider, aHorse);
    if (!press)
        return false;
    const bool started = Start(*press);
    const auto after = Observe(world, aRider, aHorse);
    input->Started(world, *press, started, after.link);
    return RideStarted(world, *press, started, after.link);
}

bool FakeMounts::Start(const RidePress& aPress)
{
    ++starts;
    if (!Key(aPress.rider) || !Key(aPress.horse))
        return false;
    if (attachStart)
        FinishApproach(aPress);
    return startReturn;
}

void FakeMounts::FinishApproach(const RidePress& aPress)
{
    const auto rider = Key(aPress.rider);
    const auto horse = Key(aPress.horse);
    REQUIRE(rider);
    REQUIRE(horse);
    const MountNodes nodes{*rider, *horse};
    Attach(nodes, {}, aPress.number);
    SeatOnMount({links.at(aPress.rider.actor), nodes});
    steering.insert(aPress.rider.actor);
}

void FakeMounts::PutOnMount(const MountNodes& aNodes, const Boarding& aOffer)
{
    ++quick;
    Attach(aNodes, aOffer.id, aOffer.press);
    if (quickReturn && links.contains(aOffer.rider.actor))
        SeatOnMount({links.at(aOffer.rider.actor), aNodes});
    if (const auto run = std::exchange(nested, {}))
        run();
}

void FakeMounts::Link(const MountNodes& aNodes, ActionId aAction)
{
    Attach(aNodes, aAction, 0);
}

void FakeMounts::SeatOnMount(const Saddle& aSeat)
{
    if (const auto run = std::exchange(onSeat, {}))
        run();
    const auto rider = aSeat.link.rider.actor;
    if (!Live(aSeat.nodes) || !links.contains(rider) || links.at(rider) != aSeat.link)
        return;
    seated.push_back(aSeat);
    if (controller)
        controllers[rider] = aSeat;
    if (graph)
        graphs[rider] = aSeat;
    suppressed.erase(rider);
}

Interaction FakeMounts::Remove(SubjectId aRider)
{
    auto link = links.at(aRider);
    slots.erase(link.horse.actor);
    links.erase(aRider);
    steering.erase(aRider);
    suppressed.erase(aRider);
    return link;
}

void FakeMounts::EndPair(const Interaction& aLink)
{
    if (links.contains(aLink.rider.actor) && links.at(aLink.rider.actor) == aLink)
        pairs.push_back(aLink);
}

void FakeMounts::EndHorsePair(const Interaction& aDriver)
{
    if (slots.contains(aDriver.horse.actor) && slots.at(aDriver.horse.actor) == aDriver)
        horsePairs.push_back(aDriver);
}

void FakeMounts::StopRiding(const Interaction& aLink)
{
    if (links.contains(aLink.rider.actor) && links.at(aLink.rider.actor) == aLink)
        stops.push_back(Remove(aLink.rider.actor));
}

void FakeMounts::SetSteering(const Interaction& aLink, bool aEnabled)
{
    if (!links.contains(aLink.rider.actor) || links.at(aLink.rider.actor) != aLink)
        return;
    if (aEnabled)
        steering.insert(aLink.rider.actor);
    else
        steering.erase(aLink.rider.actor);
}

void FakeMounts::RestoreSlot(const Interaction& aDriver)
{
    if (links.contains(aDriver.rider.actor) && links.at(aDriver.rider.actor) == aDriver &&
        slots.emplace(aDriver.horse.actor, aDriver).second)
        repairs.push_back(aDriver);
}

void FakeMounts::UnbindGraph(const Saddle& aSeat)
{
    const auto id = aSeat.link.rider.actor;
    if (graphs.contains(id) && graphs.at(id) == aSeat)
    {
        unbound.push_back(aSeat);
        graphs.erase(id);
    }
}

void FakeMounts::ReleaseController(const Saddle& aSeat)
{
    const auto id = aSeat.link.rider.actor;
    if (controllers.contains(id) && controllers.at(id) == aSeat)
    {
        released.push_back(aSeat);
        controllers.erase(id);
    }
}

uint32_t FakeMounts::Readers(const Saddle& aSeat) const
{
    return reading == aSeat ? 1U : 0U;
}

void FakeMounts::DrainReaders()
{
    ++drains;
    reading.reset();
}

std::vector<Interaction> FakeMounts::Links(WorldId aWorld) const
{
    std::vector<Interaction> result;
    for (const auto& [id, link] : links)
        if (link.world == aWorld)
            result.push_back(link);
    return result;
}

void FakeMounts::Retire(WorldId aWorld)
{
    for (const auto& link : Links(aWorld))
        static_cast<void>(Remove(link.rider.actor));
    std::erase_if(controllers, [aWorld](const auto& aRow) { return aRow.second.link.world == aWorld; });
    std::erase_if(graphs, [aWorld](const auto& aRow) { return aRow.second.link.world == aWorld; });
}
} // namespace Coop::Tests
