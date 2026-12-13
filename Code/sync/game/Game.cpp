#include <Messages/ArrivalMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/StoryCallMessages.h>
#include <Wire/Message.h>
#include <core/Lookup.h>
#include <game/Game.h>
#include <holders/rules/Transfer.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
Game::Game(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, const GamePorts& aPorts)
    : m_ports(aPorts), m_hostId(aHost), m_live(std::make_unique<Live>(aWorld, aLocal, aHost, aActor, aPorts)),
      m_load(aWorld, aLocal == aHost, aActor, aPorts.saves, aPorts.movement, *aPorts.library)
{
}

Game::Live::Live(WorldId aWorld, PlayerId aLocal, PlayerId aHost, ActorLife aActor, GamePorts aPorts,
                 std::optional<uint32_t> aDifficulty)
    : session(aWorld, aLocal, aHost), tools(session, aHost), time(session, aHost, aPorts.time),
      inventory(session, aPorts.inventory, aActor), copies(session, aHost, aActor, aPorts.copies),
      motion(session, clock, aPorts.movement), animation(session, clock, aPorts.animation),
      mounts(session, aActor, aPorts.mounts), kills(session, aActor, aPorts.kills), holders(session, aPorts.holders),
      combat(session, aPorts.combat), magic(session, aPorts.magic), stealth(session, aPorts.stealth),
      tracking(aPorts.tracking), travel(session, aPorts.travel), dialogue(session, aPorts.dialogue),
      deaths(session, aPorts.death), physics(session, clock, aPorts.physics), objects(session, aHost, aPorts.objects),
      scripts(session, aHost, aActor, aPorts.scripts), crime(session, aPorts.crime),
      followers(session, aLocal == aHost ? nullptr : aPorts.followers), quests(session, aHost, aPorts.quests),
      maps(session, aHost, aPorts.maps, aPorts.movement), scenes(session, aLocal == aHost, aPorts.scenes)
{
    quests.Input()->personalQuest = [calls = scripts.Input()](uint32_t id) { return calls->BodyQuest(id); };
    if (aLocal == aHost)
        host.emplace(session, kills, aPorts).tools.RestoreDifficulty(loop, aDifficulty);
}

bool Game::Live::NativeSettled() const
{
    return inventory.Settled(loop) && scripts.Settled() && kills.Settled() && !scenes.Input()->WaitingFor() &&
           (!host || (host->pairs.Settled() && host->holders.Settled() &&
                      host->objects.Settled() && host->crime.Settled() && crime.Settled() && host->rewards.Settled()));
}

void Game::Live::EndActivities(bool aReplaced, bool aDisconnecting)
{
    session.SetPlaying(false);
    holders.EndGift(loop, aReplaced);
    scripts.Shutdown(loop, aReplaced);
    if (host)
        host->followers.Shutdown(loop, aReplaced);
    maps.Shutdown(loop);
    travel.Shutdown(loop, aReplaced);
    physics.Clear(aReplaced);
    crime.Shutdown(loop);
    tracking.Shutdown(loop);
    stealth.Shutdown(loop);
    combat.Shutdown(loop);
    scenes.Shutdown(loop, host ? &host->scenes : nullptr, aReplaced);
    dialogue.Shutdown(loop, aReplaced);
    kills.Shutdown(loop, aReplaced);
    mounts.Shutdown(loop, aReplaced);
    // Stop riders first. A guest can adopt the next session before Skyrim replaces the old world.
    if (aDisconnecting && !aReplaced)
        deaths.Leave(loop, copies.View(loop));
    deaths.Shutdown(loop, aReplaced);
    objects.Shutdown(loop, copies.View(loop), aReplaced);
    magic.Shutdown(loop, aReplaced);
}

void Game::Live::Shutdown(bool aReplaced)
{
    // Native drains may reenter. Keep this world addressable until all readers have returned.
    EndActivities(aReplaced);
    inventory.Unpublish(loop);
    copies.Unpublish(loop);
    animation.Shutdown(loop);
}

Game::~Game()
{
    m_running = true;
    m_live->Shutdown(m_cleanup != CopyCleanup::Leave);
}

std::map<PlayerId, BodyTraffic> Game::BodyTrafficByViewer() const
{
    if (m_live->host)
        return m_live->host->physics.Traffic();
    return {};
}

std::vector<Packet> Game::Outgoing(const std::function<bool(PlayerId)>& aCanSendBackground)
{
    if (m_live->host && !Paused() && m_live->session.AcceptingInput())
        m_live->host->visits.AdvanceBackground(m_now, aCanSendBackground);
    return m_load.Outgoing(m_live->session, m_now);
}

void Game::Host::Present(PlayerId aPlayer, const Visitor* apVisit)
{
    const auto save = apVisit ? apVisit->status.key.action : ActionId{};
    const auto& player = inventory.Player(aPlayer);
    deaths.Life(aPlayer, player.body, player.alive);
    travel.Join(loop, aPlayer, player.body, player.alive, !apVisit || !apVisit->selected.position);
    for (const auto member : inventory.JoinOrder())
    {
        const auto& current = inventory.Player(member);
        tools.Snapshot(loop, aPlayer, member, current.alive, actors.Record(current.body.actor));
    }
    maps.Snapshot(loop, aPlayer);
    time.Join(loop, aPlayer);
    objects.Join(loop, aPlayer, player.body, save);
    motion.WriteSnapshot(aPlayer);
    physics.WriteSnapshot(aPlayer, save);
    mounts.WriteSnapshot(aPlayer);
    followers.WriteSnapshot(aPlayer);
    quests.WriteSnapshot(aPlayer, apVisit ? apVisit->journalRevision : 0);
    graphs.WriteSnapshot(aPlayer);
    pairs.WriteSnapshot(aPlayer);
    combat.WriteSnapshot(aPlayer);
    magic.WriteSnapshot(aPlayer);
    crime.Snapshot(loop, aPlayer);
    dialogue.Present(loop, aPlayer, inventory.Player(aPlayer).alive);
    scenes.Join(loop, aPlayer, apVisit ? std::span(apVisit->screenImages) : std::span<const uint32_t>{});
}

bool Game::Seats::Join(PlayerId aPlayer, Taker aTaker, Bag aBag, CharacterId aId, BagSource aSource) const
{
    auto& host = m_live.host;
    if (!host || aId == CharacterId{} || host->visits.Present(aId) || !CanSeed(aTaker, aBag) ||
        !host->actors.CanJoin(aTaker.body) || host->crime.Returning(aId))
        return false;
    auto& authority = *host;
    m_live.UpdateCrime(authority);
    if (!m_live.session.Admit(aPlayer))
        return false;
    auto& roster = authority.visits.records.Edit();
    auto& progress = roster.playing[aPlayer];
    progress = {aId, roster.rewards.size()};
    if (const auto saved = roster.offline.extract(aId))
    {
        progress.account = saved.mapped().account;
        progress.SetSheet(std::move(saved.mapped().sheet));
    }
    authority.inventory.Join(loop, aPlayer, aTaker, std::move(aBag), aSource);
    authority.actors.Join(aPlayer, aTaker.body, aTaker.alive);
    authority.tools.Join(loop, aPlayer, aTaker.body, aTaker.alive, progress.sheet, nullptr, true);
    authority.Present(aPlayer, nullptr);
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
    host.deaths.Life(aPlayer, aTaker.body, aTaker.alive);
    host.inventory.SetPlayer(loop, aPlayer, aTaker);
    host.tools.Life(loop, aPlayer, aTaker.body, aTaker.alive);
    if (change->retired)
    {
        host.Retire(*change->retired);
        host.objects.Join(loop, aPlayer, aTaker.body);
    }
    if (change->stopped)
    {
        host.magic.Stop(*change->stopped);
        host.combat.Gone(*change->stopped);
        host.StopPair(*change->stopped);
        host.Drive(host.mounts.Gone(*change->stopped));
        host.motion.DriverGone(*change->stopped);
    }
}

void Game::Leave(PlayerId aPlayer)
{
    if (!m_live->host || aPlayer == m_live->session.Local())
        return;
    // A native removal can call back before its result has reached the character's bag.
    if (m_leaveAfterTransfer)
    {
        m_leaveAfterTransfer->insert(aPlayer);
        return;
    }
    auto& host = *m_live->host;
    auto& visits = host.visits;
    if (visits.Playing(aPlayer))
    {
        // A native fine or sentence applies to the party which received it.
        m_live->UpdateCrime(host);
        auto current = host.Current(aPlayer);
        auto& roster = visits.records.Edit();
        roster.offline[current.id] = std::move(current);
        roster.playing.erase(aPlayer);
    }
    host.rewards.Leave(aPlayer);
    visits.Leave(aPlayer);
    m_live->session.Leave(aPlayer);
    host.scenes.Leave(loop, aPlayer);
    host.deaths.Leave(aPlayer);
    host.tools.Leave(loop, aPlayer);
    host.time.Leave(loop, aPlayer);
    host.travel.Leave(loop, aPlayer);
    host.physics.Leave(aPlayer);
    host.motion.WriterLeft(aPlayer);
    host.crime.Leave(loop, aPlayer);
    host.holders.Leave(loop, aPlayer);
    m_live->scripts.Leave(loop, aPlayer);
    host.inventory.Leave(loop, aPlayer);
    if (const auto body = host.actors.Leave(aPlayer))
        host.Retire(*body);
}

void Game::UpdateAt(uint64_t aNow, bool aFrozen)
{
    if (m_running)
        return;
    if ((aFrozen || Paused()) && m_live->host)
        m_live->host->deaths.Pause();
    if (aFrozen)
        return;
    m_running = true;
    m_now = aNow;
    if (const auto loaded = m_load.Complete(m_live->session))
    {
        m_cleanup = CopyCleanup::RetireSurvivors;
        Install(*loaded);
    }
    if (!Paused())
    {
        SubmitInputs();
        for (const auto& input : m_live->session.Drain())
        {
            if (input.request && m_live->host)
                RouteRequest(*m_live->host, input.sender, *input.request);
            if (!input.notice)
                continue;
            if (const auto* reload = MessageAs<NotifyReload>(*input.notice))
            {
                // Reload can replace the entire world. Drain leaves later packets in the inbox.
                Reload(*reload);
                break;
            }
            Notice(*input.notice);
        }
        if (m_live->host)
            FinishRequests(*m_live->host);
        const bool settled = m_live->NativeSettled() && (!m_live->host || !m_live->scripts.Input()->SavePending());
        m_load.Finish(m_live->session, settled);
        m_live->PublishFrame(aNow);
    }
    m_running = false;
}

void Game::SubmitInputs()
{
    auto& live = *m_live;
    const auto bindings = live.inventory.Complete(loop, HostItems());
    // Announce committed bindings before later requests can change the finder or audience.
    if (live.host)
        for (const auto& taken : bindings)
        {
            const auto& item = taken.stack.item;
            const auto form = m_ports.inventory.DescribeItem(item.base, ItemNames::All);
            live.host->tools.PartyItem(loop, item, form.name, taken.winner);
        }
    live.copies.Update(loop, m_now);
    live.objects.Update(loop, live.host ? &live.host->objects : nullptr, live.copies.View(loop).local);
    live.kills.Update(loop, m_now);
    live.crime.Update(loop);
    live.combat.Update(loop, live.copies.View(loop), m_now);
    if (live.host)
        live.host->visits.PickUp(m_files.Drain(), m_now);
    live.scripts.Submit(loop);
    live.scenes.Submit(loop, live.host ? &live.host->scenes : nullptr,
                       live.host ? live.host->inventory.JoinOrder() : std::span<const PlayerId>{});
}

void Game::RouteRequest(Host& aHost, PlayerId aSender, const RequestMessage& aRequest)
{
    if (const auto* reply = MessageAs<RequestEntry>(aRequest))
    {
        // An arriving player owes nothing for an earlier payment.
        m_live->UpdateCrime(aHost);
        return aHost.Reply(aSender, *reply);
    }
    if (const auto* offer = MessageAs<SaveHeldRequest>(aRequest))
        return aHost.visits.Offer(aSender, *offer);
    if (const auto* order = MessageAs<RequestScriptAction>(aRequest))
        return OrderScript(aHost, aSender, *order);
    if (const auto* place = MessageAs<RequestScriptPlace>(aRequest))
        return m_live->scripts.RequestPlacement(loop, aSender, *place, m_now);
    if (const auto* stat = MessageAs<RequestStatResult>(aRequest))
    {
        const auto player = aHost.Facts(stat->body.actor);
        if (m_live->scripts.AnswerStat(loop, aSender, player, *stat, m_now) == StatKind::Increment &&
            !aHost.visits.records.MiscStats(aSender, stat->stats))
            m_live->scripts.Input()->Dropped(BodyDrop::Stat);
        return;
    }
    if (const auto* report = MessageAs<RequestReportSight>(aRequest))
        return m_live->scripts.Input()->sight.Report(aSender, aHost.Facts(report->check.viewer.actor), *report);
    aHost.OnRequest(aSender, aRequest, m_live->inventory, m_now);
}

void Game::FinishRequests(Host& aHost)
{
    // Include this batch's native bag reports before deciding which stolen lists remain.
    m_live->UpdateCrime(aHost);
    CollectGrants(aHost);
    // The finder's actual stack has already been credited. Top up missing keys, including arrivals.
    for (const auto key : aHost.inventory.TakeKeys(loop))
        static_cast<void>(Grant({key, 1, true}, GrantCause::Personal));
    for (const auto& bill : aHost.inventory.TakeSpending(loop))
        aHost.tools.Spent(loop, bill.player, bill.count);
    aHost.DeliverRewards();
    aHost.inventory.ExpireHands(m_now);
    aHost.physics.Tick(m_now);
    aHost.visits.Transfer(m_now);
}

void Game::Live::PublishFrame(uint64_t aNow)
{
    copies.Publish(loop);
    inventory.Publish(loop);
    motion.Advance(loop, aNow);
    const auto sources = mounts.Sources(loop, copies.Sources(loop));
    animation.Capture(loop, sources, aNow);
    // Drain the driver's last graph operations onto the ordered lane before its detach.
    mounts.Update(loop);
    kills.Capture(loop, aNow, copies.Sources(loop), copies.View(loop));
    copies.Play(loop, [this](const PlaybackActor& aActor, PlayerId aOwner) { animation.Play(loop, aActor, aOwner); });
}

void Game::Notice(const NotifyMessage& aNotice)
{
    if (const auto* status = MessageAs<NotifyEntry>(aNotice))
        return m_load.Receive(m_live->session, *status);
    if (const auto* piece = MessageAs<NotifySaveChunk>(aNotice))
        return m_load.Receive(m_live->session, *piece);
    if (m_live->dialogue.OnNotice(loop, aNotice))
        m_live->holders.InterruptMenus(loop, m_live->copies.View(loop).local);
    m_live->followers.OnNotice(loop, aNotice);
    m_live->deaths.OnNotice(loop, aNotice, m_live->copies.View(loop));
    m_live->tools.OnNotice(loop, aNotice);
    if (m_live->session.ChatOnly())
        return;
    m_live->scripts.OnNotice(loop, aNotice);
    m_live->rewards.OnNotice(loop, aNotice);
    m_live->quests.OnNotice(loop, aNotice);
    m_live->scenes.OnNotice(loop, aNotice);
    if (!m_live->host)
        m_live->crime.OnNotice(loop, aNotice);
    m_live->maps.OnNotice(loop, aNotice);
    m_live->time.OnNotice(loop, aNotice, m_now);
    m_live->inventory.OnNotice(loop, aNotice);
    m_live->holders.OnNotice(loop, aNotice, m_live->copies.View(loop));
    m_live->copies.OnNotice(loop, aNotice);
    m_live->stealth.OnNotice(loop, aNotice, m_live->copies.View(loop).local);
    m_live->magic.OnNotice(loop, aNotice, m_live->copies.View(loop));
    m_live->motion.OnNotice(loop, aNotice, m_now);
    m_live->physics.OnNotice(loop, aNotice, m_now);
    m_live->animation.OnNotice(loop, aNotice, m_live->copies.View(loop));
    m_live->RideNotice(aNotice);
    m_live->kills.OnNotice(loop, aNotice);
    m_live->combat.OnNotice(loop, aNotice);
    m_live->objects.OnNotice(loop, aNotice, m_now);
    TravelNotice(aNotice);
}

void Game::CloseScreens()
{
    m_live->scenes.Shutdown(loop, m_live->host ? &m_live->host->scenes : nullptr, m_cleanup != CopyCleanup::Leave);
}

bool Game::ReleaseWorld()
{
    m_live->EndActivities(m_cleanup != CopyCleanup::Leave, true);
    return ClearCopies();
}

bool Game::ClearCopies()
{
    // Old Havok bodies cannot be released through the new world's handles.
    if (auto* grips = m_ports.inventory.Grips(); grips && !grips->FreeAll(m_cleanup != CopyCleanup::Leave))
        return false;
    if (m_ports.time)
        m_ports.time->Release(m_cleanup != CopyCleanup::Leave);
    if (m_ports.copies)
        m_ports.copies->Clear(m_cleanup);
    m_cleanup = CopyCleanup::Leave;
    return true;
}

void Game::Trained(const Lesson& aLesson)
{
    auto& live = *m_live;
    if (!m_ports.holders || !live.session.AcceptingInput() || aLesson.paid <= 0)
        return;
    const auto target = ResolveMenuHolder(aLesson.trainer, live.copies.View(loop), live.copies.Sources(loop));
    if (target && target->id.life != LifeId{})
        live.inventory.Trained({target->id.object, target->id.life}, aLesson.paid);
    else
        live.inventory.StackChanged(kGold);
}

void Game::TransferItems()
{
    auto& live = *m_live;
    const auto sources = live.copies.Sources(loop);
    const CreatedContainers created{
        [&live](uint32_t form) { return live.host ? live.host->objects.Id(form) : live.objects.Shared(form); },
        [&live](ObjectId id) { return live.host ? live.host->objects.CreatedChest(id) : live.objects.ReplicaOf(id); }};
    if (live.host)
    {
        auto& host = *live.host;
        while (const auto* bill = host.inventory.NextPayment(loop))
        {
            if (!host.holders.PayTrainer(loop, *bill, host.actors.Role(bill->trainer.actor), sources))
                break;
            host.inventory.Paid(loop);
        }
        while (const auto* order = host.holders.Next(loop))
        {
            const auto player = order->sender;
            const bool credited = order->credited;
            m_leaveAfterTransfer.emplace();
            const auto* role = host.actors.Role(order->Target());
            const auto* other = role && role->player && host.inventory.FindPlayer(role->owner)
                                    ? &host.inventory.Contents(role->owner)
                                    : nullptr;
            const auto offer = order->GiftRequest() ? live.scripts.GiftFor(loop, player) : std::nullopt;
            const auto result = host.holders.Apply(loop, host.inventory.Player(player), host.inventory.Contents(player),
                                                   role, sources, other, m_now, created, offer);
            if (!result.refusal.empty())
                host.tools.Refuse(loop, player, result.refusal);
            else if (const auto& debit = result.debit)
            {
                const ScriptPayment payment(debit->item, debit->watch);
                host.inventory.ScriptCharge(debit->picker, debit->item, debit->count, payment.For(debit->source),
                                            debit->world);
            }
            else if (auto gift = result.gift)
            {
                auto form = m_ports.inventory.DescribeItem(gift->item, ItemNames::All);
                gift->key = form.key;
                static_cast<void>(Grant(*gift, GrantCause::Story, std::move(form.name)));
            }
            else if (!result.purchase.empty())
                host.inventory.BoughtOrSold(loop, player, result.purchase);
            if (const auto& amount = result.amount)
            {
                host.inventory.Transferred(loop, player, *amount, live.inventory, result.other);
                if (m_ports.crime && result.source)
                    host.crime.Removed(loop, host.inventory.Player(player).body, *result.source, result.action,
                                       result.owner, *amount);
                const auto base = amount->item.base;
                const auto form = credited || amount->delta <= 0
                                      ? ItemInfo{}
                                      : m_ports.inventory.DescribeItem(base, ItemNames::All);
                const bool key = FoundHolderKey(*amount, form.key, credited);
                const bool binding = FoundHolderBinding(*amount, result.source.has_value(), credited);
                // An exchange between two players stays inside the party.
                if (result.other == PlayerId{} && (key || binding))
                    host.tools.PartyItem(loop, amount->item, form.name, player);
                if (key)
                    static_cast<void>(Grant({base, 1, true}, GrantCause::Personal));
            }
            if (result.selection)
                live.scripts.RecordGift(loop, player, *result.selection);
            if (const auto leaving = std::exchange(m_leaveAfterTransfer, {}))
                for (const auto id : *leaving)
                    Leave(id);
            if (result.waiting)
                break;
        }
    }
    const auto& view = live.copies.View(loop);
    const auto changed =
        live.holders.BetweenFrames(loop, view, sources, live.host ? &live.host->holders : nullptr, created, m_now);
    live.inventory.StackChanged(changed);
}

void Game::BetweenFrames()
{
    if (m_running || m_live->session.ChatOnly())
        return;
    m_running = true;
    if (m_cleanup != CopyCleanup::Leave && !ClearCopies())
    {
        m_running = false;
        return;
    }
    if (m_ports.time && !m_live->session.AcceptingInput())
        m_ports.time->EndRest();
    const auto bag = m_load.BetweenFrames(m_live->session, m_now);
    if (!Paused())
    {
        if (bag)
            m_live->inventory.InstallBag(loop, bag->selected, bag->loaded);
        m_live->tools.RunCommands(loop, m_ports.developer, m_live->copies.View(loop));
        m_live->RestBetweenFrames(m_ports, m_now);
        if (m_ports.crime && m_live->host && m_live->session.AcceptingInput())
        {
            auto& host = *m_live->host;
            host.crime.Alarm(loop);
            ReturnEvidence(host);
        }
        m_live->inventory.BetweenFrames(loop, HostItems(), m_now);
        TravelBetweenFrames();
        RecoverPlayers();
        if (!m_live->deaths.Returning())
        {
            const auto& looks =
                m_live->tracking.Capture(loop, m_live->copies.Sources(loop), m_now, m_live->session.AcceptingInput());
            m_live->copies.Capture(loop, m_now, looks, [this](uint32_t form) {
                return m_live->host ? m_live->host->objects.Id(form) : m_live->objects.Shared(form);
            });
        }
        // Judge a forced greeting against the current speaker before a pending menu press can commit.
        m_live->Talk(m_ports.dialogue);
        if (m_ports.holders || (m_live->host && m_live->host->holders.Next(loop)))
            TransferItems();
        m_live->PresentActors(m_ports, m_now);
        if (m_ports.objects && m_live->session.AcceptingInput())
            m_live->ObjectsBetweenFrames(*m_ports.objects, m_now);
        m_live->PhysicsBetweenFrames(m_now);
        m_live->UpdateStory(m_ports, m_now);
        if (m_live->host)
            CaptureSave(*m_live->host);
    }
    m_running = false;
}

void Game::Live::RestBetweenFrames(const GamePorts& aPorts, uint64_t aNow)
{
    if (const auto rest = time.BetweenFrames(loop, aNow); rest && aPorts.objects)
    {
        if (host)
        {
            for (const auto& [id, address] : host->objects.Rest(loop, *aPorts.objects, *rest))
                host->holders.Created(loop, id, address, true);
        }
        else
            objects.Rest(loop, copies.View(loop).local, *rest, aNow);
    }
    if (aPorts.time && host && session.AcceptingInput())
    {
        const auto actors = host->RestActors(host->time.Opening());
        host->ReportRest(host->time.BetweenFrames(loop, *aPorts.time, aNow, actors));
    }
}

void Game::Live::PresentActors(const GamePorts& aPorts, uint64_t aNow)
{
    CaptureMotion(aNow);
    kills.BetweenFrames(loop, clock);
    const auto paired = kills.Paired(loop);
    const auto showing = copies.WaitingToShow(loop);
    const auto played = aPorts.mounts || showing ? animation.Played() : std::vector<GraphTime>{};
    if (aPorts.mounts)
        mounts.BetweenFrames(loop, played);
    magic.BeforeRetirement(loop);
    copies.BetweenFrames(loop, mounts.Retained(loop), paired, deaths.Retained(loop));
    copies.Furniture(loop, [this](ObjectId id) {
        if (id.birth == ActionId{})
            return ObjectAddress{id.form};
        return host ? host->objects.CreatedAddress(id) : objects.ReplicaOf(id).value_or(ObjectAddress{});
    });
    const auto& view = copies.View(loop);
    motion.Present(loop, view, copies.Sources(loop), mounts.Attached(loop), paired, mounts.Driving());
    if (showing)
        copies.Reveal(loop, aNow, played, [this](const ActorKey& aKey) { return motion.Positioned(aKey); });
    combat.BetweenFrames(loop, view, copies.Sources(loop), aNow);
    crime.BetweenFrames(loop, view, host ? &host->crime : nullptr, aNow);
    stealth.BetweenFrames(loop, view, host ? &host->stealth : nullptr, aNow);
    if (session.AcceptingInput())
        tracking.Present(loop, copies.Status());
    const auto* leader = Find(tools.Members(), view.host);
    scenes.BetweenFrames(loop, host ? &host->scenes : nullptr, view, copies.Sources(loop),
                         leader ? motion.Current(leader->body.actor) : nullptr);
    deaths.Present(loop, view, paired, scenes.Playback()->Directing());
    if (aPorts.maps && session.AcceptingInput())
        ShowMap();
    for (const auto& attack : magic.BetweenFrames(loop, view, aNow))
        combat.Spell(loop, attack.caster, attack.target, aNow);
    animation.BetweenFrames(loop, paired);
}

void Game::Live::ShowMap()
{
    const auto& members = tools.Members();
    maps.BetweenFrames(loop, copies.View(loop).local, members, host ? &host->maps : nullptr);
    for (const auto& [player, member] : members)
        if (player != session.Local())
            maps.Track(loop, player, member, motion.Current(member.body.actor), motion.Displayed(loop, member.body));
    maps.Present(loop);
}

void Game::Live::ObjectsBetweenFrames(WorldPort& aPort, uint64_t aNow)
{
    const auto& view = copies.View(loop);
    if (host)
    {
        for (const auto& stack : host->objects.Commands(loop, aPort))
            host->inventory.Spawn(loop, stack);
        host->objects.BetweenFrames(loop, aPort, view.local, copies.Sources(loop));
    }
    objects.BetweenFrames(loop, view, aNow);
}

void Game::Live::UpdateStory(const GamePorts& aPorts, uint64_t aNow)
{
    RunScripts(aNow, aPorts.objects);
    if (aPorts.rewards && host)
        host->rewards.Observe(*aPorts.rewards, aNow);
    else if (aPorts.rewards)
        rewards.BetweenFrames(loop, *aPorts.rewards, session, copies.View(loop).local, aNow);
    scripts.Sight(loop, copies.View(loop), aNow);
    if (aPorts.quests)
        QuestsBetweenFrames(*aPorts.quests, aNow);
    if (aPorts.followers)
        FollowersBetweenFrames(aNow);
    scenes.Questions(loop, host ? &host->scenes : nullptr, dialogue.Current());
}
} // namespace Coop
