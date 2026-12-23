#include <catch2/catch.hpp>
#include <cmath>
#include <fake/FakeMounts.h>
#include <mounts/rules/Boarding.h>
#include <movement/rules/Overlap.h>
#include <utility>

namespace Coop::Tests
{
namespace
{
bool Unregistered(const Interaction& aLink)
{
    return !aLink.press && aLink.action == ActionId{};
}
} // namespace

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

HorseSurvey FakeMounts::Horses() const
{
    HorseSurvey result;
    for (const auto& horse : horses)
    {
        const auto slot = slots.find(horse.horse.actor);
        if (slot == slots.end())
        {
            result.horses.push_back(horse);
            continue;
        }
        const auto& link = slot->second;
        if (Unregistered(link) && link.horse == horse.horse && playback.local.contains(link.rider.actor) &&
            links.contains(link.rider.actor) && links.at(link.rider.actor) == link)
            result.solo = horse;
    }
    return result;
}

std::optional<Interaction> FakeMounts::Adopt(const MountNodes& aNodes, const RidePress& aPress)
{
    const auto rider = links.find(aPress.rider.actor);
    const auto slot = slots.find(aPress.horse.actor);
    if (!Live(aNodes) || rider == links.end() || slot == slots.end())
        return {};
    auto& link = rider->second;
    if (!Unregistered(link) || link.world != aNodes.rider.world || link.rider != aPress.rider ||
        link.horse != aPress.horse || slot->second != link)
        return {};
    link.press = aPress.number;
    slot->second = link;
    m_soloSeat = Saddle{link, aNodes};
    return link;
}

SeatView FakeMounts::Observe(WorldId, ActorLife aRider, ActorLife aHorse) const
{
    SeatView view;
    const auto rider = Key(aRider);
    const auto horse = Key(aHorse);
    if (rider && horse)
        view.nodes = MountNodes{*rider, *horse};
    const auto id = aRider.actor;
    if (links.contains(id) && !Unregistered(links.at(id)))
        view.link = links.at(id);
    if (view.link && view.nodes)
        view.soloSeat = m_soloSeat == Saddle{*view.link, *view.nodes};
    if (slots.contains(aHorse.actor))
        view.slot = slots.at(aHorse.actor);
    if (controllers.contains(id))
        view.controller = controllers.at(id);
    if (graphs.contains(id))
        view.graph = graphs.at(id);
    view.pending = pending;
    view.quickStarted = quickReturn && view.link && view.link->press && view.link->action != ActionId{};
    view.gettingOnOff = gettingOnOff;
    view.horseChanging = horseChanging;
    view.horseCollides = horseCollides;
    view.riderPairClip = riderPairClip;
    view.mounted = links.contains(id);
    view.sitState = view.mounted && !standing.contains(id) ? 3 : 0;
    view.seatedPose = !standing.contains(id);
    if (exiting.contains(id))
    {
        view.sitState = 4;
        view.riderPairClip = true;
        view.seatedPose = false;
    }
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
    // 40063: a seated rider's bones join its horse's group on layer 33.
    playback.saddleBones.insert(link.rider.actor);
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
    if (!Key(aPress.rider) || !Key(aPress.horse) || pairedHorses.contains(aPress.horse.actor))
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
    // A seated rider's capsule collides with nothing (40063).
    playback.positions[aNodes.rider.body.actor].collides = false;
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
    if (m_soloSeat && m_soloSeat->link == link)
        m_soloSeat.reset();
    slots.erase(link.horse.actor);
    links.erase(aRider);
    steering.erase(aRider);
    suppressed.erase(aRider);
    return link;
}

void FakeMounts::Unhorse(SubjectId aMoved)
{
    const auto link = std::ranges::find_if(
        links, [&](const auto& aLink) { return aLink.first == aMoved || aLink.second.horse.actor == aMoved; });
    if (link != links.end())
        unhorsed.push_back(Remove(link->first));
}

void FakeMounts::EndPair(const Interaction& aLink)
{
    if (links.contains(aLink.rider.actor) && links.at(aLink.rider.actor) == aLink)
        pairs.push_back(aLink);
}

void FakeMounts::EndHorsePair(const Interaction& aDriver)
{
    if (Key(aDriver.horse) && (!links.contains(aDriver.rider.actor) || links.at(aDriver.rider.actor) == aDriver) &&
        (!slots.contains(aDriver.horse.actor) || slots.at(aDriver.horse.actor) == aDriver))
    {
        pairedHorses.erase(aDriver.horse.actor);
        horsePairs.push_back(aDriver);
    }
}

void FakeMounts::LeaveSaddle(const Interaction& aLink)
{
    const auto id = aLink.rider.actor;
    const auto seen = Observe(aLink.world, aLink.rider, aLink.horse);
    if (seen.link != aLink || seen.pending)
        return;
    const bool ready = playback.local.contains(id)
                           ? seen.quickStarted && seen.sitState == 3 && !seen.gettingOnOff && !seen.horseChanging
                           : seen.sitState == 4;
    if (!ready)
        return;
    exits.push_back(Remove(id));
    // Riding::LeaveSaddle: FinishDismount at 4, then the exit clip's end puts the bones back.
    if (const auto key = Key(aLink.rider); key && !playback.local.contains(id))
    {
        playback.sits[id] = 4;
        playback.exits.Await(*key, playback.Cell(id));
    }
}

std::vector<CopyExit> FakeMounts::TakeCopyExits()
{
    return playback.exits.Take();
}

ExitReading FakeMounts::ReadCopyExit(const ActorKey& aCopy) const
{
    const auto id = aCopy.body.actor;
    const auto key = Key(aCopy.body);
    if (!key || playback.local.contains(id))
        return {};
    return {key, playback.Cell(id), playback.Sit(id), !playback.distant.contains(id)};
}

void FakeMounts::FinishCopyExit(const ActorKey& aCopy)
{
    playback.LeaveSeat(aCopy.body.actor);
}

SeatView FakeMounts::ObserveLanding(const ActorKey& aRider) const
{
    if (!playback.local.contains(aRider.body.actor) || Key(aRider.body) != aRider)
        return {};
    auto view = Observe(aRider.world, aRider.body, {});
    view.grounded = playback.player && playback.player->grounded;
    view.lying = playback.player && playback.player->lying;
    view.swimming = swimming;
    return view;
}

void FakeMounts::ResetPassengerPose(const ActorKey& aRider)
{
    if (Key(aRider.body) == aRider && !links.contains(aRider.body.actor))
        defaultPoses.push_back(aRider.body);
}

void FakeMounts::StopRiding(const Interaction& aLink)
{
    if (links.contains(aLink.rider.actor) && links.at(aLink.rider.actor) == aLink)
    {
        // Riverwood M7. Mode 2 sends IdleForceDefaultState while the player is still at saddle height.
        if (playback.local.contains(aLink.rider.actor) && !riderPairClip && !pending)
            defaultPoses.push_back(aLink.rider);
        stops.push_back(Remove(aLink.rider.actor));
    }
}

void FakeMounts::LandRider(const Interaction& aLink)
{
    const auto rider = Key(aLink.rider);
    if (rider && rider->world == aLink.world)
        m_overlaps.landings[rider->registration] = aLink.horse;
}

bool FakeMounts::Meets(ActorLife aRider, ActorLife aHorse, Location aPlace, uint32_t aLayer)
{
    // The road in Riverwood. When a solid copy lands inside a horse the solver
    // separates their capsules unless the filter rejects that particular pair.
    const auto rider = Key(aRider);
    REQUIRE(rider);
    const auto id = rider->registration;
    // A passenger's own capsule rests on its horse the same way.
    const bool local = playback.local.contains(aRider.actor);
    const auto& point = local ? playback.player.value() : playback.positions.at(aRider.actor);
    const PlayerCapsule copy{point, 18, 22}, horse{aPlace, 39, 44};
    std::vector<RiderContact> contacts;
    if (const auto landing = m_overlaps.landings.find(id); landing != m_overlaps.landings.end() &&
        landing->second == aHorse && !links.contains(aRider.actor))
        contacts.push_back({id, aHorse, horse});
    const auto before = m_overlaps;
    m_overlaps = DecideOverlaps(m_overlaps, {{id, copy}}, 0, contacts);
    // The player's capsule is a phantom. It keeps the bodies it overlaps until it is filtered again (61323).
    if (!local || LandingChanged(&before, &m_overlaps, id))
        m_filtered[id] = m_overlaps;
    const bool inside = std::hypot(point.x - aPlace.x, point.y - aPlace.y) < copy.radius + horse.radius;
    const auto filter = [](uint32_t aLayer, uint16_t aGroup) { return aLayer | static_cast<uint32_t>(aGroup) << 16; };
    return point.collides && inside && !PassesThrough(m_filtered[id], filter(30, copy.group), filter(aLayer, horse.group));
}

bool FakeMounts::PushesHorse(ActorLife aRider, ActorLife aHorse, Location aPlace)
{
    return Meets(aRider, aHorse, aPlace, 30);
}

bool FakeMounts::RestsOnSeatedRider(ActorLife aRider, ActorLife aHorse, Location aPlace)
{
    // Whoever still sits keeps its own bodies in the world on layer 33, in its horse's group (40063), and a capsule
    // meets that layer.
    return Meets(aRider, aHorse, aPlace, 33);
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
        if (link.world == aWorld && !Unregistered(link))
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
