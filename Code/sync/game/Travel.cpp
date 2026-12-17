#include <Messages/TravelMessages.h>
#include <game/Game.h>
#include <travel/rules/Travel.h>

namespace Coop
{
void Game::MoveGuest(const GuestMove& aMove)
{
    if (!m_live->host || !m_live->session.AcceptingInput() || aMove.world != World())
        return;
    auto& host = *m_live->host;
    const auto* role = host.actors.Role(aMove.body.actor);
    if (role && role->player && role->owner == aMove.player && role->body == aMove.body)
    {
        host.travel.Observe(loop, aMove.player, role->body, role->alive, host.motion.Position(role->body));
        host.travel.MoveGuest(loop, aMove);
    }
}

void Game::Host::OnTravel(PlayerId aSender, const TravelRequest& aRequest, uint64_t aNow)
{
    const auto* actor = actors.Role(aRequest.body.actor);
    if (!actor || !actor->player || actor->owner != aSender || actor->body != aRequest.body)
        return travel.Decline(loop, aSender, aRequest);
    travel.Observe(loop, aSender, actor->body, actor->alive, motion.Position(actor->body));
    std::vector<PlayerId> fighting;
    if (aRequest.event == TravelEvent::Fast || (aRequest.event == TravelEvent::Checked && travel.Checking()))
    {
        for (const auto player : inventory.JoinOrder())
            if (Fighting(inventory.Player(player)))
                fighting.push_back(player);
    }
    const auto effect = travel.OnRequest(loop, aSender, aRequest, aNow, fighting);
    if (effect.hours > 0)
        time.Travel(loop, aSender, static_cast<uint64_t>(aRequest.trip), effect.hours);
    if (!effect.command.empty())
        tools.Command(loop, aSender, effect.command);
    if (effect.landed)
    {
        // Invalidate all pre-trip samples, including the previous writer of a fallen body.
        if (aSender == session.Local())
            followers.Landed(aRequest.trip, aRequest.target);
        physics.Landed(*actor);
        motion.Restore(*actor, {ActorSample{actor->body, {}, 0, aRequest.target.place}});
    }
}

void Game::TravelNotice(const NotifyMessage& aNotice)
{
    m_live->travel.OnNotice(loop, aNotice, m_now);
    if (const auto* trip = MessageAs<NotifyPartyTravel>(aNotice);
        trip && trip->order == TravelOrder::Refuse && trip->block != TravelBlock::None)
        m_live->tools.Refuse(trip->fast ? TravelRefusal(m_live->tools.Name(trip->blocker), trip->block)
                                        : "Travel is unavailable. Try again.");
    if (const auto* leash = MessageAs<NotifyLeash>(aNotice); leash && leash->State == NotifyLeash::Kind::kBack)
        m_live->tools.Refuse("You're back with the party.");
}

void Game::TravelBetweenFrames()
{
    if (!m_ports.travel || !m_live->session.AcceptingInput())
        return;
    if (auto& host = m_live->host)
    {
        std::vector<PlayerId> fighting;
        for (const auto player : host->inventory.JoinOrder())
        {
            const auto& actor = host->inventory.Player(player);
            const auto body = actor.body;
            if (const auto* role = host->actors.Role(body.actor); role && role->body == body)
                host->travel.Observe(loop, player, body, role->alive, host->motion.Position(body));
            if (host->travel.Checking() && host->Fighting(actor))
                fighting.push_back(player);
        }
        host->travel.BetweenFrames(loop, *m_ports.travel, m_now, fighting);
    }
    if (const auto departure = m_live->travel.TakeDeparture(loop))
    {
        if (!departure->personal)
            m_live->dialogue.Depart(loop, m_live->copies.View(loop).local);
        if (m_live->host)
            m_live->host->followers.Departing(*departure);
        if (m_ports.companions)
            m_ports.companions->Departing(*departure);
    }
    m_live->travel.BetweenFrames(loop, m_live->copies.View(loop).local, m_now);
    // Before RecoverPlayers in this update, so a return stands up where it landed.
    if (const auto landed = m_live->travel.TakeLanding(loop))
        m_live->deaths.Landed(loop, *landed);
}
} // namespace Coop
