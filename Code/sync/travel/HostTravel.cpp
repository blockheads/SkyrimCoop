#include <Messages/TravelMessages.h>
#include <core/Lookup.h>
#include <travel/HostTravel.h>
#include <travel/rules/Leash.h>
#include <travel/rules/Members.h>

namespace Coop
{
void HostTravel::Join(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aAtHost)
{
    const auto welcome = DecideWelcome(aPlayer, m_host, aAlive, aAtHost, Vote());
    m_players[aPlayer] = {{aBody, aAlive}, welcome.recall};
    if (welcome.vote && m_check)
    {
        m_check->waiting[aPlayer] = aBody;
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(m_check->trip));
    }
}

void HostTravel::MoveGuest(GameLoop, const GuestMove& aMove)
{
    auto* member = Find(m_players, aMove.player);
    if (!CanMoveGuest(aMove, m_host, member))
        return;
    member->deed = m_out.NewAction();
    m_out.SendTo(aMove.player,
                 MessageFrom<NotifyPartyTravel>({member->deed, aMove.player, 0, TravelOrder::Deed, aMove.target}));
}

void HostTravel::Leave(GameLoop, PlayerId aPlayer)
{
    const auto leave = DecideLeave(aPlayer, Vote(), m_trip ? &*m_trip : nullptr);
    m_players.erase(aPlayer);
    if (leave.cancelVote)
        m_check.reset();
    else if (m_check)
        m_check->waiting.erase(aPlayer);
    if (leave.settleTrip && m_trip)
    {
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
    if (const auto change = DecideLifeChange(*row, aPlayer, aBody, aAlive, Vote()); change.changed)
    {
        ClearWarning(aPlayer, *row);
        if (change.replaced)
        {
            row->moving = {};
            row->deed = {};
            row->returning.reset();
            row->recall = {};
            row->player.here.reset();
        }
        row->joining = change.joining;
        row->player.body = aBody;
        row->player.alive = aAlive;
        switch (change.voter)
        {
        case VoterStep::Keep:
            break;
        case VoterStep::Refuse:
            Refuse(aPlayer, TravelBlock::Busy);
            break;
        case VoterStep::Drop:
            if (m_check)
                m_check->waiting.erase(aPlayer);
            break;
        case VoterStep::Ask:
            if (!m_check)
                break;
            m_check->waiting[aPlayer] = aBody;
            m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(m_check->trip));
            break;
        }
    }
    if (WalkedTo(*row, aPlace) && row->player.here && aPlace)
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
    const auto step = DecideRequest(aRequest, aSender, member,
                                    {m_host, m_players.contains(m_host), m_leash, m_story, Vote()}, aFighting);
    switch (step)
    {
    case RequestStep::Ignore:
        return {};
    case RequestStep::Decline:
        Decline(aLoop, aSender, aRequest);
        return {};
    case RequestStep::Rejoin:
    case RequestStep::Abandon:
        // Only one of the two can name this trip.
        (member->moving == aRequest.trip ? member->moving : member->deed) = {};
        ClearWarning(aSender, *member);
        member->joining = step == RequestStep::Rejoin;
        return {};
    case RequestStep::Stand:
        member->player.here = aRequest.target;
        return {};
    case RequestStep::Block:
        Refuse(aSender, aRequest.block);
        return {};
    case RequestStep::Clear:
    case RequestStep::Fight:
        if (m_check)
            m_check->waiting.erase(aSender);
        if (step == RequestStep::Fight)
            ResolveCheck(aNow, aFighting);
        return {};
    case RequestStep::Deny:
        member->last = aRequest.number;
        m_out.Broadcast(MessageFrom<NotifyPartyTravel>(
            {m_out.NewAction(), aSender, aRequest.number, TravelOrder::Refuse, {}, true, aSender, aRequest.block}));
        return {};
    case RequestStep::Arrive:
        return Arrive(aSender, *member, aRequest);
    case RequestStep::LeashOn:
    case RequestStep::LeashOff:
        member->last = aRequest.number;
        m_leash = step == RequestStep::LeashOn;
        return {false, m_leash ? "/leash on" : "/leash off"};
    case RequestStep::Depart:
        break;
    }
    member->last = aRequest.number;
    const auto& home = m_players.at(m_host).player.here;
    const auto opening = PlanJourney(m_out.NewAction(), aSender, aRequest, home.value_or(Destination{}), m_map);
    if (opening.clearDeed)
        member->deed = {};
    Depart(opening.trip, aNow, aFighting);
    return {opening.landed, opening.command};
}

void HostTravel::Depart(const Journey& aTrip, uint64_t aNow, std::span<const PlayerId> aFighting)
{
    if (ReplacesVote(aTrip.order, aTrip.leader, Vote()))
        Refuse({}, TravelBlock::None);
    if (aTrip.order == TravelOrder::Personal)
        return m_out.SendTo(aTrip.leader, MessageFrom<NotifyPartyTravel>(aTrip));
    if (aTrip.order == TravelOrder::Check)
    {
        m_check.emplace(TravelVote{aTrip, aNow});
        for (const auto& [id, member] : m_players)
            if (CanVote(member.player))
                m_check->waiting.emplace(id, member.player.body);
        ResolveCheck(aNow, aFighting);
        if (m_check)
            for (const auto& [id, _] : m_check->waiting)
                m_out.SendTo(id, MessageFrom<NotifyPartyTravel>(aTrip));
        return;
    }
    Start(aTrip);
}

void HostTravel::ResolveCheck(uint64_t aNow, std::span<const PlayerId> aFighting)
{
    if (!m_check)
        return;
    const auto decision = DecideTravelVote(*m_check, aFighting, aNow);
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
        member = JoinTrip(member, id, aTrip);
    }
    m_out.Broadcast(MessageFrom<NotifyPartyTravel>(aTrip));
}

TravelEffect HostTravel::Arrive(PlayerId aPlayer, Member& aMember, const TravelRequest& aReport)
{
    const auto arrival = DecideArrival(aMember, aPlayer, aReport, m_trip ? &*m_trip : nullptr);
    switch (arrival.step)
    {
    case ArrivalStep::Ignore:
        return {};
    case ArrivalStep::Returned:
        if (aMember.returning)
            aMember.returning->landed = true;
        break;
    case ArrivalStep::Recalled:
        aMember.recall = {};
        aMember.joining = false;
        break;
    case ArrivalStep::Landed:
        aMember.moving = {};
        break;
    case ArrivalStep::Led:
        if (!m_trip)
            return {};
        aMember.moving = {};
        // 40744 can put the traveller somewhere different from the requested marker.
        m_trip->order = TravelOrder::Settle;
        m_trip->target = aReport.target;
        m_out.Broadcast(MessageFrom<NotifyPartyTravel>(*m_trip), aPlayer);
        break;
    }
    aMember.player.here = aReport.target;
    return {.landed = true, .hours = arrival.hours};
}

bool HostTravel::InTransit(PlayerId aPlayer) const
{
    return Coop::InTransit(Find(m_players, aPlayer));
}

std::optional<Destination> HostTravel::SettledAt(PlayerId aPlayer) const
{
    return SettledPlace(Find(m_players, aPlayer), Vote());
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
    member.since = aNow;
    m_out.SendTo(aPlayer, MessageFrom<NotifyPartyTravel>(aMove));
}

void HostTravel::CancelReturn(GameLoop, PlayerId aPlayer, ActionId aTrip)
{
    auto& member = m_players.at(aPlayer);
    if (!member.returning || member.returning->move.trip != aTrip)
        return;
    member.returning.reset();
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
        if (!aHost.player.here)
            return;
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
    const auto* host = Find(m_players, m_host);
    if (!CanKeepTogether(host, Vote()) || !host || !host->player.here)
        return;
    const auto& home = *host->player.here;
    const auto survey = DecideSurvey(home, m_center, m_space, m_refresh, aNow);
    if (survey.read)
    {
        m_center = home.place.cell;
        m_space = home.space;
        m_map = home.space ? aPort.Loaded() : Landscape{};
    }
    m_refresh = survey.again;
    for (auto& [id, member] : m_players)
    {
        if (ReturnExpired(member, aNow))
            member.returning.reset();
        if (id == m_host)
            continue;
        KeepTogether(id, member, *host, aNow);
        m_refresh = SurveyBy(m_refresh, member.leash);
    }
}
} // namespace Coop
