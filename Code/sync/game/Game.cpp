#include <Messages/ArrivalMessages.h>
#include <Messages/CopyMessages.h>
#include <Wire/Message.h>
#include <game/Game.h>
#include <inventory/rules/Take.h>

namespace Coop
{
Game::Game(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, GamePorts aPorts)
    : m_ports(aPorts), m_hostId(aHost), m_live(std::make_unique<Live>(aWorld, aLocal, aHost, aActor, aPorts)),
      m_load(aWorld, aLocal == aHost, aPorts.saves)
{
}

Game::Live::Live(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, GamePorts aPorts)
    : session(aWorld, aLocal, aHost), inventory(session, aPorts.inventory, aActor),
      copies(session, aHost, aActor, aPorts.copies), motion(session, aPorts.movement),
      animation(session, aPorts.animation), mounts(session, aActor, aPorts.mounts), kills(session, aActor, aPorts.kills)
{
    if (aLocal == aHost)
        host.emplace(session);
}

void Game::Live::Shutdown()
{
    // Native drains may reenter. Keep this world addressable until all readers have returned.
    session.SetPlaying(false);
    inventory.Unpublish();
    copies.Unpublish();
    kills.Shutdown();
    mounts.Shutdown();
    animation.Shutdown();
}

Game::~Game()
{
    m_running = true;
    m_live->Shutdown();
}

std::vector<Packet> Game::Outgoing()
{
    return m_load.Outgoing(m_live->session);
}

void Game::Host::Present(PlayerId aPlayer)
{
    motion.WriteSnapshot(aPlayer);
    graphs.WriteSnapshot(aPlayer);
    mounts.WriteSnapshot(aPlayer);
    pairs.WriteSnapshot(aPlayer);
}

bool Game::Join(PlayerId aPlayer, Taker aTaker, Bag aBag, CharacterId aId, BagSource aSource)
{
    auto& host = m_live->host;
    if (aId == CharacterId{})
        aId = static_cast<CharacterId>(aTaker.body.actor);
    if (Paused() || !host || host->visits.Present(aId) || !CanSeed(aTaker, aBag) ||
        !host->actors.CanJoin(aTaker.body) || !m_live->session.Admit(aPlayer))
        return false;
    host->visits.playing[aPlayer] = {aId, host->visits.rewards.size()};
    host->visits.offline.erase(aId);
    host->inventory.Join(aPlayer, aTaker, std::move(aBag), aSource);
    host->actors.Join(aPlayer, aTaker.body, aTaker.alive);
    host->Present(aPlayer);
    return true;
}

void Game::SetPlayer(PlayerId aPlayer, Taker aTaker)
{
    if (Paused() || !m_live->host)
        return;
    auto& host = *m_live->host;
    const auto facts = host.Facts(aTaker.body.actor);
    if (!aTaker.alive && facts.body == aTaker.body && host.pairs.Confirm(aPlayer, facts))
        return;
    const auto change = host.actors.SetPlayer(aPlayer, aTaker.body, aTaker.alive);
    if (!change)
        return;
    host.inventory.SetPlayer(aPlayer, aTaker);
    if (change->retired)
        host.Retire(*change->retired);
    if (change->stopped)
    {
        host.StopPair(*change->stopped);
        host.Drive(host.mounts.Gone(*change->stopped));
        host.motion.DriverGone(*change->stopped);
    }
}

void Game::Leave(PlayerId aPlayer)
{
    if (!m_live->host || aPlayer == m_live->session.Local())
        return;
    auto& visits = m_live->host->visits;
    if (visits.playing.contains(aPlayer))
    {
        auto current = m_live->host->Current(aPlayer);
        visits.offline[current.id] = std::move(current);
        visits.playing.erase(aPlayer);
    }
    if (visits.capture && visits.capture->recipient == aPlayer)
    {
        visits.capture.reset();
        visits.saving = SaveResult::Failed;
    }
    visits.visitors.erase(aPlayer);
    m_live->session.Leave(aPlayer);
    m_live->host->motion.WriterLeft(aPlayer);
    m_live->host->inventory.Leave(aPlayer);
    if (const auto body = m_live->host->actors.Leave(aPlayer))
        m_live->host->Retire(*body);
}

void Game::Update(bool aFrozen)
{
    UpdateAt(m_now, aFrozen);
}

void Game::UpdateAt(uint64_t aNow, bool aFrozen)
{
    if (aFrozen || m_running)
        return;
    m_running = true;
    m_now = aNow;
    if (const auto loaded = m_load.Complete(m_live->session))
    {
        if (m_live->host)
            ReplaceHost(*m_live->host, *loaded);
        else
            Install(loaded->records);
    }
    if (!Paused())
    {
        auto& live = *m_live;
        live.inventory.Complete(HostItems());
        live.motion.SendSamples();
        live.copies.Update();
        live.mounts.Update();
        live.kills.Update();
        if (live.host)
            live.host->visits.PickUp(m_files.Drain(), m_now);
        for (const auto& input : live.session.Drain())
        {
            if (input.request && live.host)
            {
                if (const auto* reply = MessageAs<RequestEntry>(*input.request))
                    Reply(*live.host, input.sender, *reply);
                else
                    live.host->OnRequest(input.sender, *input.request, live.inventory);
            }
            if (input.notice)
            {
                if (const auto* reload = MessageAs<NotifyReload>(*input.notice))
                {
                    Reload(*reload);
                    break;
                }
                Notice(*input.notice);
            }
        }
        if (m_live->host)
            m_live->host->visits.Transfer(m_now);
        m_load.Finish(m_live->session, m_live->inventory.Settled());
        m_live->copies.Publish();
        m_live->inventory.Publish();
        m_live->motion.Advance(aNow);
        m_live->animation.Capture();
        m_live->copies.Play(
            [this](const PlaybackActor& aActor) { m_live->animation.Play(aActor, m_live->motion.Playback()); });
    }
    m_running = false;
}

void Game::Notice(const NotifyMessage& aNotice)
{
    if (const auto* status = MessageAs<NotifyEntry>(aNotice))
        return m_load.Receive(m_live->session, *status);
    if (const auto* piece = MessageAs<NotifySaveChunk>(aNotice))
        return m_load.Receive(m_live->session, *piece);
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice))
        m_live->inventory.SetLife(*body);
    m_live->inventory.OnNotice(aNotice);
    m_live->copies.OnNotice(aNotice);
    m_live->motion.OnNotice(aNotice, m_now);
    m_live->animation.OnNotice(aNotice);
    m_live->mounts.OnNotice(aNotice);
    m_live->kills.OnNotice(aNotice);
}

void Game::BetweenFrames()
{
    if (m_running)
        return;
    m_running = true;
    const auto bag = m_load.BetweenFrames();
    if (!Paused())
    {
        if (bag)
            m_live->inventory.InstallBag(bag->selected, bag->loaded);
        m_live->inventory.ObserveHand(m_now);
        m_live->inventory.BetweenFrames(HostItems());
        m_live->kills.BetweenFrames(m_live->motion.Playback());
        if (m_ports.mounts)
            m_live->mounts.BetweenFrames(m_live->animation.Played());
        m_live->copies.BetweenFrames(m_live->mounts.Retained());
        m_live->motion.Present(*m_live->copies.Status(), m_live->mounts.Attached(), m_live->kills.Paired());
        m_live->animation.BetweenFrames();
        if (m_live->host)
            CaptureSave(*m_live->host);
    }
    m_running = false;
}
} // namespace Coop
