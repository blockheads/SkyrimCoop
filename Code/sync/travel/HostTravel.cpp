#include <Messages/TravelMessages.h>
#include <core/Lookup.h>
#include <travel/HostTravel.h>
#include <travel/rules/Leash.h>
#include <travel/rules/Travel.h>

namespace Coop
{
void HostTravel::Join(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aAtHost)
{
    m_players[aPlayer] = {{aBody, aAlive}, aPlayer != m_host && aAtHost && aAlive};
    // Join runs after the player installed the world. A guest still transferring a save is not a voter.
    if (aAlive && m_check)
    {
        m_check->waiting[aPlayer] = aBody;
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(m_check->trip));
    }
}

void HostTravel::MoveGuest(GameLoop, const GuestMove& aMove)
{
    auto* member = Find(m_players, aMove.player);
    if (!member || aMove.player == m_host || member->player.body != aMove.body || !ValidDestination(aMove.target))
        return;
    member->deed = m_out.NewAction();
    m_out.SendTo(aMove.player,
                 MessageFrom<NotifyPartyTravel>({member->deed, aMove.player, 0, TravelOrder::Deed, aMove.target}));
}

void HostTravel::Leave(GameLoop, PlayerId aPlayer)
{
    m_players.erase(aPlayer);
    if (m_check)
    {
        m_check->waiting.erase(aPlayer);
        if (m_check->trip.leader == aPlayer)
            m_check.reset();
    }
    if (m_trip && m_trip->leader == aPlayer && AwaitingLeader(m_trip->order))
    {
        // There can be no more correction. Let followers finish the already ordered trip.
        m_trip->order = TravelOrder::Settle;
        m_out.Broadcast(MessageFrom<NotifyPartyTravel>(*m_trip), aPlayer);
    }
}

void HostTravel::Observe(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive,
                         const std::optional<Location>& aPlace)
{
    auto* row = Find(m_players, aPlayer);
    if (!row)
        return;
    if (row->player.body != aBody || row->player.alive != aAlive)
    {
        ClearWarning(aPlayer, *row);
        if (row->player.body != aBody)
        {
            row->moving = {};
            row->deed = {};
            row->returning.reset();
            row->dropped.reset();
            row->recall = {};
            row->player.here.reset();
        }
        if (!aAlive)
            row->joining = false;
        row->player.body = aBody;
        row->player.alive = aAlive;
        if (m_check)
        {
            if (m_check->trip.leader == aPlayer)
                Refuse(aPlayer, TravelBlock::Busy);
            else if (!aAlive)
                m_check->waiting.erase(aPlayer);
            else
            {
                m_check->waiting[aPlayer] = aBody;
                m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(m_check->trip));
            }
        }
    }
    // Worldspace changes come from travel. Walking within one uses the accepted motion stream.
    if (aPlace && aPlace != row->sample && row->player.here && !row->joining && row->moving == ActionId{})
        row->player.here->place = *aPlace;
    row->sample = aPlace;
}

void HostTravel::Decline(GameLoop, PlayerId aSender, const TravelRequest& aRequest)
{
    if (HoldsMove(aRequest))
        m_out.SendTo(aSender, MessageFrom<NotifyPartyTravel>({m_out.NewAction(),
                                                              aSender,
                                                              aRequest.number,
                                                              TravelOrder::Refuse,
                                                              {},
                                                              aRequest.event == TravelEvent::Fast,
                                                              aSender,
                                                              TravelBlock::Busy}));
}

TravelEffect HostTravel::OnRequest(GameLoop aLoop, PlayerId aSender, const TravelRequest& aRequest, uint64_t aNow,
                                   std::span<const PlayerId> aFighting)
{
    auto* member = Find(m_players, aSender);
    if (!member || member->player.body != aRequest.body || !m_players.contains(m_host))
    {
        Decline(aLoop, aSender, aRequest);
        return {};
    }
    switch (aRequest.event)
    {
    case TravelEvent::Story:
        if (aSender != m_host)
        {
            Decline(aLoop, aSender, aRequest);
            return {};
        }
        break;
    case TravelEvent::Unreachable:
        if (aSender == m_host || aRequest.trip == ActionId{})
            return {};
        if (member->moving == aRequest.trip && aRequest.trip == m_story)
            member->moving = {};
        else if (member->deed == aRequest.trip && member->moving == ActionId{})
            member->deed = {};
        else
            return {};
        // Use the join recall once the host has landed. A stale failure cannot start a journey.
        ClearWarning(aSender, *member);
        member->joining = member->player.alive;
        return {};
    case TravelEvent::Here:
        if (member->moving == ActionId{} && ValidArrival(aRequest.target))
            member->player.here = aRequest.target;
        return {};
    case TravelEvent::Checked: {
        if (!m_check || aRequest.trip != m_check->trip.trip || aRequest.block > TravelBlock::Busy)
            return {};
        const auto* expected = Find(m_check->waiting, aSender);
        if (!expected || *expected != aRequest.body)
            return {};
        m_check->waiting.erase(aSender);
        if (aRequest.block != TravelBlock::None)
            Refuse(aSender, aRequest.block);
        else if (!aFighting.empty())
            ResolveCheck(aNow, aFighting);
        // Even the last clear answer must wait for later combat reports in this batch.
        return {};
    }
    case TravelEvent::Denied:
        if (aRequest.number > member->last && member->player.alive && aRequest.block > TravelBlock::None &&
            aRequest.block <= TravelBlock::Busy)
        {
            member->last = aRequest.number;
            m_out.Broadcast(MessageFrom<NotifyPartyTravel>(
                {m_out.NewAction(), aSender, aRequest.number, TravelOrder::Refuse, {}, true, aSender, aRequest.block}));
        }
        return {};
    case TravelEvent::Arrived:
        return Arrive(aSender, *member, aRequest);
    case TravelEvent::LeashOn:
    case TravelEvent::LeashOff:
    case TravelEvent::ToggleLeash:
        if (aRequest.number > member->last)
        {
            member->last = aRequest.number;
            m_leash = aRequest.event == TravelEvent::ToggleLeash ? !m_leash : aRequest.event == TravelEvent::LeashOn;
            return {false, m_leash ? "/leash on" : "/leash off"};
        }
        return {};
    default:
        break;
    }
    if (!NewDeparture(aRequest, member->player, member->last))
    {
        Decline(aLoop, aSender, aRequest);
        return {};
    }
    member->last = aRequest.number;
    if (aRequest.event == TravelEvent::Depart)
        member->deed = {};
    Depart(aSender, aRequest, aNow, aFighting);
    if (aRequest.event == TravelEvent::Gather)
        return {true, "/tpa"};
    return {aRequest.event == TravelEvent::Forced};
}

void HostTravel::Depart(PlayerId aLeader, const TravelRequest& aRequest, uint64_t aNow,
                        std::span<const PlayerId> aFighting)
{
    const auto& home = m_players.at(m_host).player.here;
    const auto order = DecideDeparture(aRequest, home.value_or(Destination{}), m_map);
    Journey trip{
        m_out.NewAction(), aLeader, aRequest.number, order, aRequest.target, aRequest.event == TravelEvent::Fast};
    // A new target replaces the same player's pending marker, even for a personal move.
    if (m_check && (order != TravelOrder::Personal || m_check->trip.leader == aLeader))
        Refuse({}, TravelBlock::None);
    if (order == TravelOrder::Personal)
        return m_out.SendTo(aLeader, MessageFrom<NotifyPartyTravel>(trip));
    if (order == TravelOrder::Check)
    {
        m_check.emplace(Check{trip, aNow});
        for (const auto& [id, member] : m_players)
            if (member.player.alive)
                m_check->waiting.emplace(id, member.player.body);
        ResolveCheck(aNow, aFighting);
        if (m_check)
            for (const auto& [id, _] : m_check->waiting)
                m_out.SendTo(id, MessageFrom<NotifyPartyTravel>(trip));
        return;
    }
    if (aRequest.event == TravelEvent::Forced || aRequest.event == TravelEvent::Gather)
        trip.order = TravelOrder::Settle; // The leader is already there.
    Start(trip);
}

void HostTravel::ResolveCheck(uint64_t aNow, std::span<const PlayerId> aFighting)
{
    if (!m_check)
        return;
    const auto waiting = m_check->waiting.empty() ? PlayerId{} : m_check->waiting.begin()->first;
    const auto decision = DecideFastTravel(aFighting, waiting, m_check->since, aNow);
    if (decision.order == TravelOrder::Refuse)
        return Refuse(decision.blocker, decision.block);
    if (decision.order == TravelOrder::Start)
    {
        auto trip = m_check->trip;
        trip.order = TravelOrder::Start;
        Start(trip);
    }
}

void HostTravel::Refuse(PlayerId aBlocker, TravelBlock aReason)
{
    if (!m_check)
        return;
    auto trip = m_check->trip;
    m_check.reset();
    trip.order = TravelOrder::Refuse;
    trip.blocker = aBlocker;
    trip.block = aReason;
    m_out.Broadcast(MessageFrom<NotifyPartyTravel>(trip));
}

void HostTravel::Start(Journey aTrip)
{
    m_check.reset();
    m_trip = aTrip;
    m_story = aTrip.order == TravelOrder::Story ? aTrip.trip : ActionId{};
    for (auto& [id, member] : m_players)
    {
        ClearWarning(id, member);
        member.joining = false;
        member.DropReturn();
        member.recall = {};
        member.moving = aTrip.trip;
    }
    if (aTrip.order == TravelOrder::Settle)
    {
        auto& leader = m_players.at(aTrip.leader);
        leader.moving = {};
        leader.player.here = aTrip.target;
    }
    m_out.Broadcast(MessageFrom<NotifyPartyTravel>(aTrip));
}

TravelEffect HostTravel::Arrive(PlayerId aPlayer, Member& aMember, const TravelRequest& aReport)
{
    if (aReport.trip == ActionId{} || !ValidArrival(aReport.target))
        return {};
    TravelEffect effect{.landed = true};
    if (auto& trip = aMember.returning; trip && aReport.trip == trip->move.trip)
    {
        if (trip->landed || aReport.number || !OnDestination(aReport.target, trip->move.target))
            return {};
        trip->landed = true;
    }
    else if (auto& dropped = aMember.dropped; dropped && aReport.trip == dropped->trip)
    {
        if (aReport.number || !OnDestination(aReport.target, dropped->target))
            return {};
        aMember.returning = ReturnTrip{*dropped, true};
        dropped.reset();
    }
    else if (aReport.trip == aMember.recall && !aReport.number)
    {
        aMember.recall = {};
        aMember.joining = false;
    }
    else
    {
        if (!m_trip || aReport.trip != aMember.moving || aReport.trip != m_trip->trip ||
            aReport.number != m_trip->number)
            return {};
        aMember.moving = {};
        if (LeadsArrival(*m_trip, aPlayer, aReport))
        {
            if (m_trip->fast)
                effect.hours = aReport.hours;
            // 40744 can put the traveller somewhere different from the requested marker.
            m_trip->order = TravelOrder::Settle;
            m_trip->target = aReport.target;
            m_out.Broadcast(MessageFrom<NotifyPartyTravel>(*m_trip), aPlayer);
        }
    }
    aMember.player.here = aReport.target;
    return effect;
}

bool HostTravel::InTransit(PlayerId aPlayer) const
{
    // A vote alone leaves the current camera in place.
    const auto* member = Find(m_players, aPlayer);
    return !member || !member->player.here || member->joining || member->moving != ActionId{} ||
           member->recall != ActionId{} || (member->returning && !member->returning->landed);
}

std::optional<Destination> HostTravel::SettledAt(PlayerId aPlayer) const
{
    const auto* member = Find(m_players, aPlayer);
    // A vote already owns an earlier trip number. Do not overtake it with a private return.
    if (m_check || !member || member->moving != ActionId{} || member->joining || member->recall != ActionId{} ||
        !member->player.here || !ValidArrival(*member->player.here))
        return {};
    return member->player.here;
}

std::optional<ReturnTrip> HostTravel::Returning(PlayerId aPlayer) const
{
    const auto* member = Find(m_players, aPlayer);
    return member ? member->returning : std::nullopt;
}

void HostTravel::ReturnTo(GameLoop, PlayerId aPlayer, const Journey& aMove, uint64_t aNow)
{
    auto& member = m_players.at(aPlayer);
    member.returning = ReturnTrip{aMove};
    member.dropped.reset();
    member.since = aNow;
    m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(aMove));
}

void HostTravel::CancelReturn(GameLoop, PlayerId aPlayer, ActionId aTrip)
{
    auto& member = m_players.at(aPlayer);
    if (!member.returning || member.returning->move.trip != aTrip)
        return;
    member.DropReturn();
    m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>({aTrip, m_host, 0, TravelOrder::CancelRecall}));
}

void HostTravel::ClearWarning(PlayerId aPlayer, Member& aMember, bool aBack)
{
    using Kind = NotifyLeash::Kind;
    if (aMember.leash.phase == Leash::Phase::Counting)
        m_out.SendTo(aPlayer, MessageFrom<NotifyLeash>({aBack ? Kind::kBack : Kind::kOff}));
    if (aMember.recall != ActionId{})
    {
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>({aMember.recall, m_host, 0, TravelOrder::CancelRecall}));
        aMember.recall = {};
    }
    aMember.leash = {};
}

void HostTravel::KeepTogether(PlayerId aPlayer, Member& aMember, const Member& aHost, uint64_t aNow)
{
    if (!aHost.player.here)
        return;
    const bool traveling = aHost.moving != ActionId{} || aMember.moving != ActionId{};
    switch (DecideLeash(aMember.leash, aMember.player, m_map, m_leash, aMember.joining, traveling, aNow))
    {
    case LeashStep::Wait:
        return;
    case LeashStep::Clear:
        return ClearWarning(aPlayer, aMember);
    case LeashStep::Back:
        return ClearWarning(aPlayer, aMember, true);
    case LeashStep::Start:
        aMember.leash = {Leash::Phase::Grace, aNow};
        return;
    case LeashStep::Warn:
        aMember.leash = {Leash::Phase::Counting, aNow};
        return m_out.SendTo(aPlayer, MessageFrom<NotifyLeash>({NotifyLeash::Kind::kOut, 10}));
    case LeashStep::Recall:
        break;
    }
    ClearWarning(aPlayer, aMember);
    aMember.leash = {Leash::Phase::Returning, aNow};
    const Journey move{m_out.NewAction(), m_host, 0, TravelOrder::Recall, *aHost.player.here};
    aMember.recall = move.trip;
    m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(move));
}

void HostTravel::BetweenFrames(GameLoop, TravelPort& aPort, uint64_t aNow, std::span<const PlayerId> aFighting)
{
    ResolveCheck(aNow, aFighting);
    if (m_check)
        return; // A private recall cannot overtake this pending order.
    auto* host = Find(m_players, m_host);
    if (!host || !host->player.here)
        return;
    const auto& home = *host->player.here;
    // Cell attachment can lag behind a crossing. Check again after streaming and at each warning deadline.
    const bool changed = m_center != home.place.cell || m_space != home.space;
    if (changed || (m_refresh && aNow >= *m_refresh))
    {
        m_center = home.place.cell;
        m_space = home.space;
        m_map = home.space ? aPort.Loaded() : Landscape{};
        m_refresh.reset();
        if (home.space && changed)
            m_refresh = aNow + 1000;
    }
    for (auto& [id, member] : m_players)
    {
        if (member.returning && !member.returning->landed && aNow >= member.since && aNow - member.since >= 30000)
            member.DropReturn();
        if (id == m_host)
            continue;
        KeepTogether(id, member, *host, aNow);
        if (const auto due = LeashDeadline(member.leash); due && (!m_refresh || *due < *m_refresh))
            m_refresh = due;
    }
}
} // namespace Coop
