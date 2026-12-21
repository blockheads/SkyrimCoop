#include <algorithm>
#include <array>
#include <catch2/catch.hpp>
#include <core/Versions.h>
#include <fake/FakePlay.h>
#include <fake/FakeSteam.h>
#include <fake/FakeTime.h>
#include <fake/FakeTravel.h>
#include <fake/SaveGames.h>
#include <game/PlaySession.h>
#include <game/Visit.h>
#include <join/Images.h>
#include <join/rules/JoinPanel.h>
#include <join/rules/Picker.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint64_t kHost = 76561198000000011ULL;
constexpr uint64_t kGuest = 76561198000000012ULL;
constexpr uint64_t kFriend = 76561198000000013ULL;
constexpr StoryId kStory{77};

Character Hero(CharacterId aId, ActorLife aBody, uint64_t aAccount, const char* apName, int32_t aGold)
{
    Character record{aId, aBody, {{goldStack, aGold}}, kStory, 0, true, aAccount};
    auto& sheet = record.sheet.emplace();
    sheet.name = apName;
    sheet.base = apName;
    sheet.level = 12;
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 50;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 2;
    return record;
}

struct SteamPlayer
{
    FakeSteam steam;
    FakeInventory inventory;
    FakeCopies copies;
    FakeSave files{inventory, copies};
    FakePlayback playback{copies};
    FakeTravel travel{playback};
    Visit visit;
    NetworkGame& net = visit.Network();
    SteamRoom::Events events;

    SteamPlayer(SteamHub& aHub, uint64_t aAccount, TimePort* apTime = nullptr, bool aTravels = false)
        : steam(aHub, aAccount),
          visit(steam,
                {.inventory = inventory,
                 .copies = &copies,
                 .movement = aTravels ? &playback : nullptr,
                 .saves = &files,
                 .time = apTime,
                 .travel = aTravels ? &travel : nullptr},
                {"same", {Versions::Pack(1, 7, 104), Versions::Pack(2, 3, 1)}, {{{"Skyrim.esm", 0, false}}}})
    {
    }
};

struct SteamVisit
{
    SteamHub hub;
    SteamPlayer host{hub, kHost}, guest{hub, kGuest}, other{hub, kFriend};
    const Character retained = Hero(CharacterId{803}, third, kFriend, "Ria", 36);
    const Character brought = Hero(guestId, second, kGuest, "Bryn", 13);
    uint16_t listener{};
    uint64_t now{};

    void Frame()
    {
        ++now;
        for (auto* player : {&host, &guest, &other})
        {
            player->visit.BetweenFrames();
            player->copies.Render();
            player->events = player->visit.Update(now);
            if (player->events.opened)
                CHECK(player->events.opened->account == kHost);
        }
    }

    void Until(auto aDone)
    {
        for (int frame = 0; frame < 1000 && !aDone(); ++frame)
            Frame();
        CAPTURE(now, host.visit.Problem(), guest.visit.Problem(), other.visit.Problem());
        REQUIRE(aDone());
    }

    void Host()
    {
        const auto local = Hero(hostId, first, kHost, "Ana", 22);
        host.inventory.bag = local.bag;
        WorldSave saved;
        saved.key = {rewindWorld, ActionId{1}};
        saved.story = kStory;
        saved.characters = {local, retained};
        host.files.onSave = [this] { host.net.Playing()->Files({host.files.key, host.files.saved}); };
        listener = host.visit.Host(world, local, &saved);
        REQUIRE(listener);
        Until([&] { return host.visit.Room().GetStatus().state == RoomState::Hosting; });
        REQUIRE(host.net.Playing()->Story() == kStory);
    }

    void Invite(SteamPlayer& aPlayer)
    {
        REQUIRE(host.visit.Room().Invite(aPlayer.steam.GetUserId()));
        REQUIRE_FALSE(aPlayer.steam.invites.empty());
        aPlayer.steam.ChooseJoin(aPlayer.steam.invites.back().first);
        Until([&] { return !aPlayer.events.joinRequests.empty(); });
        REQUIRE(aPlayer.events.joinRequests == std::vector{host.visit.Room().GetStatus().lobby});
        REQUIRE(aPlayer.visit.Join(aPlayer.events.joinRequests.front()));
        Until([&] { return aPlayer.net.Offer().has_value(); });
        REQUIRE(aPlayer.net.Offer()->story == kStory);
    }

    void Choose(SteamPlayer& aPlayer, const Character& aCharacter, CharacterSourceRow aSource)
    {
        Invite(aPlayer);
        const auto& offer = *aPlayer.net.Offer();
        const auto* current = aSource == CharacterSourceRow::Current ? &aCharacter : nullptr;
        if (current)
            REQUIRE(offer.records.empty());
        const auto choices = Choices(offer, {}, current, nullptr);
        REQUIRE(choices.size() == 1);
        REQUIRE(choices.front().source == aSource);
        REQUIRE(choices.front().shown == DescribeCharacter(aCharacter));
        const auto selection = Pick(choices.front(), offer, {}, current, nullptr);
        REQUIRE(selection);
        REQUIRE(aPlayer.net.Choose(*selection));
    }
};
} // namespace

TEST_CASE_METHOD(SteamVisit, "Steam invites survive solo frames and a bad loaded record closes the lobby",
                 "[play][steam][visit][load][req:features/session:R1][req:features/session:R3]")
{
    FakePlay native(host.files, kHost);
    PlaySession play(host.visit, native);
    const auto step = [&] {
        native.frame.now = ++now;
        play.BetweenFrames();
        host.copies.Render();
    };
    host.steam.ChooseJoin(123);
    step();
    step();
    CHECK(play.TakeInvite() == 123);
    CHECK(play.TakeInvite() == 0);
    REQUIRE(play.Host(kHost));
    for (int i = 0; i < 10 && host.visit.Room().GetStatus().state != RoomState::Hosting; ++i)
        step();
    REQUIRE(host.visit.Room().GetStatus().state == RoomState::Hosting);
    const auto old = native.input;
    REQUIRE(old);

    // Preparation and the bad co-save can both arrive before the next main loop.
    native.frame.ordinary = LoadResult::Failed;
    native.frame.invalidRecords = true;
    step();
    CHECK(old->replaced.load());
    CHECK(host.inventory.freeAttempts == 0);
    CHECK(native.reads == 1);
    CHECK(play.Idle());
    CHECK(host.visit.Room().GetStatus().state == SteamRoom::State::Idle);
    CHECK(host.net.Reason() == JoinReason::HostResumeFailed);
    CHECK(play.Problem() == JoinReasonText(JoinReason::HostResumeFailed));
}

TEST_CASE_METHOD(SteamVisit, "An invite accepted during departure waits for the old world to settle",
                 "[play][steam][visit][session-exit][req:features/session:R1][req:features/session:R4]")
{
    FakePlay native(host.files, kHost);
    PlaySession play(host.visit, native);
    const auto step = [&] {
        native.frame.now = ++now;
        play.BetweenFrames();
        host.copies.Render();
    };
    REQUIRE(play.Host(kHost));
    for (int i = 0; i < 10 && host.visit.Room().GetStatus().state != RoomState::Hosting; ++i)
        step();
    REQUIRE(host.visit.Room().GetStatus().state == RoomState::Hosting);

    host.inventory.reader = true;
    host.net.Callbacks()->changed.Post(mug);
    const auto previous = GENERATE(0, 99);
    play.Leave(GuestDeparture::Quit, previous);
    const bool changed = !previous || GENERATE(false, true);
    if (changed)
        host.steam.ChooseJoin(123);
    step();
    REQUIRE(play.Leaving());
    CHECK(play.TakeInvite() == 0);
    play.Leave(); // The character menu can request the same departure again.
    host.inventory.reader = false;
    for (int i = 0; i < 10 && !play.Idle(); ++i)
        step();
    REQUIRE(play.Idle());
    CHECK(play.TakeInvite() == (changed ? 123 : 99));
    CHECK(play.TakeInvite() == 0);
}

TEST_CASE("Losing Steam keeps the last guest timers for solo saves and returns the visitor to its own game",
          "[play][steam][records][session-exit][req:features/session:R2][req:features/session:R4]")
{
    SteamHub hub;
    FakeTime clock;
    SteamPlayer host(hub, kHost, &clock);
    SteamPlayer guest(hub, kGuest);
    FakePlay local(host.files, kHost);
    FakePlay remote(guest.files, kGuest);
    PlaySession home(host.visit, local);
    PlaySession away(guest.visit, remote);
    uint64_t now{};
    const auto step = [&] {
        local.frame.now = ++now;
        remote.frame.now = now;
        home.BetweenFrames();
        away.BetweenFrames();
        host.copies.Render();
        guest.copies.Render();
    };
    const auto until = [&](auto done) {
        for (int i = 0; i < 1000 && !done(); ++i)
            step();
        CAPTURE(now, home.Problem(), away.Problem());
        REQUIRE(done());
    };

    clock.local.processSeconds = 100;
    REQUIRE(home.Host(kHost));
    until([&] { return host.visit.Room().GetStatus().state == RoomState::Hosting; });
    guest.inventory.bag[plainMug] = 3;
    guest.files.identity = {123, true};
    remote.BackUp();
    const auto original = guest.files.saved;
    REQUIRE(host.visit.Room().Invite(kGuest));
    REQUIRE(guest.visit.Join(host.visit.Room().GetStatus().lobby));
    away.Joining(kGuest);
    until([&] { return guest.net.Offer().has_value(); });
    std::array characters{Hero(guestId, second, kGuest, "Bryn", 13)};
    characters.front().sheet->personal.cooldowns = {{41, 15}, {42, 90}};
    const auto& offer = *guest.net.Offer();
    const auto rows = Choices(offer, characters, nullptr, nullptr);
    REQUIRE(rows.size() == 1);
    const auto selected = Pick(rows.front(), offer, characters, nullptr, nullptr);
    REQUIRE(selected);
    REQUIRE(guest.net.Choose(*selected));
    away.Selected();
    until([&] { return guest.net.InParty() && remote.stored.has_value(); });
    REQUIRE(guest.inventory.bag == characters.front().bag);
    step();
    clock.local.processSeconds = 130;
    until([&] {
        const auto view = local.access.Read();
        return view->records && view->samples.size() == 1 && view->samples.front().playedSeconds == 30;
    });

    SECTION("The next host frame loses Steam before it can publish")
    {
        host.steam.signedOut = true;
    }
    SECTION("An unsettled inventory edit has already closed the save gate")
    {
        host.inventory.reader = true;
        host.net.Callbacks()->changed.Post(mug);
        clock.local.processSeconds = 140;
        step();
        REQUIRE_FALSE(local.access.Read()->records);
        host.inventory.reader = false;
        host.steam.signedOut = true;
    }
    SECTION("A destructive load supersedes the previous world's timers")
    {
        local.frame.ordinary = LoadResult::Reverting;
        local.frame.changingWorld = true;
        local.archive.Replace({});
        step();
        REQUIRE(host.net.Held());
        local.frame.changingWorld = false;
        local.frame.ordinary = LoadResult::Failed;
        until([&] { return home.Idle() && away.Idle(); });
        CHECK_FALSE(local.archive.Current());
        CHECK(guest.files.loaded == original);
        return;
    }

    until([&] { return home.Idle() && away.Idle(); });
    CHECK(host.net.Reason() == JoinReason::HostFailed);
    REQUIRE(local.access.Read()->mode == SaveMode::Solo);
    const auto saved = local.archive.Open();
    REQUIRE(saved);
    const auto row = std::ranges::find(saved->characters, kGuest, &Character::account);
    REQUIRE(row != saved->characters.end());
    REQUIRE(row->sheet);
    CHECK(row->sheet->personal.cooldowns == std::map<uint32_t, float>{{42, 60}});
    CHECK_FALSE(row->position);
    CHECK(remote.restores == 1);
    CHECK(guest.files.loaded == original);
    CHECK(guest.files.identity == SaveIdentity{123, true});
    CHECK(guest.inventory.bag == Bag{{plainMug, 3}});
    const auto solo = local.archive.Current();
    step();
    CHECK(local.archive.Current() == solo);
}

TEST_CASE_METHOD(SteamVisit, "A failed lobby request releases the link and solo invites still reach the player",
                 "[steam][visit][join][req:features/session:R1][req:features/session:R6]")
{
    Host();
    REQUIRE_FALSE(guest.visit.Join(0));
    CHECK(guest.net.Closed());
    CHECK(guest.net.Reason() == JoinReason::Unreachable);
    CHECK_FALSE(guest.visit.Problem().empty());
    REQUIRE(guest.visit.Join(123)); // A lobby that no longer exists.
    CHECK(guest.net.Reason() == JoinReason::None);
    CHECK(guest.visit.Problem().empty());
    Until([&] { return guest.net.Closed(); });
    CHECK(guest.visit.Problem().contains("lobby"));
    CHECK(guest.net.Reason() == JoinReason::Unreachable);
    CHECK_FALSE(guest.net.Callbacks());
    Invite(guest);
    CHECK(guest.visit.Problem().empty());
    CHECK_FALSE(guest.visit.Join(host.visit.Room().GetStatus().lobby));
    CHECK(guest.net.Offer());
}

TEST_CASE_METHOD(SteamVisit, "A late Steam acceptance cannot reopen a guest after its local world changed",
                 "[steam][visit][join][req:features/session:R1][req:features/session:R4]")
{
    Host();
    REQUIRE(host.visit.Room().Invite(kGuest));
    REQUIRE(guest.visit.Join(host.visit.Room().GetStatus().lobby));
    Until([&] { return guest.visit.Room().GetStatus().state == SteamRoom::State::Connecting; });
    const auto old = guest.net.Callbacks();
    REQUIRE(old);
    old->replaced = true;
    Frame(); // The host accepts before the guest polls Steam.
    CHECK_FALSE(guest.events.opened);
    CHECK(guest.net.Closed());
    CHECK(guest.visit.Room().GetStatus().state == SteamRoom::State::Idle);
    CHECK_FALSE(host.net.HasGuests());
    Invite(guest);
    CHECK(guest.net.Callbacks() != old);
    CHECK(host.files.saves == 0);
}

TEST_CASE_METHOD(SteamVisit, "A fresh Steam invite survives the previous picker's pending close",
                 "[steam][visit][join][session-exit][req:features/session:R1][req:features/session:R4]")
{
    Host();
    Invite(guest);
    const auto lobby = host.visit.Room().GetStatus().lobby;
    guest.visit.Close();
    REQUIRE(guest.net.Closed());

    // Deliver the new connection and the old socket's close on the same host poll.
    REQUIRE(host.visit.Room().Invite(kGuest));
    guest.steam.ChooseJoin(lobby);
    const auto request = guest.visit.Update(++now);
    REQUIRE(request.joinRequests == std::vector{lobby});
    REQUIRE(guest.visit.Join(request.joinRequests.front()));
    (void)guest.visit.Update(++now);
    (void)guest.visit.Update(++now);
    REQUIRE(guest.visit.Room().GetStatus().state == RoomState::Connecting);
    Frame();
    CHECK(host.events.closed.empty());
    Frame();
    REQUIRE(host.events.closed.size() == 1);
    CHECK(host.events.closed.front().account == kGuest);
    Until([&] { return guest.net.Offer().has_value(); });
    CHECK(guest.net.Problem().empty());
    CHECK(guest.visit.Room().GetStatus().lobby == lobby);
    CHECK_FALSE(host.net.HasGuests());
}

TEST_CASE_METHOD(SteamVisit, "An invited Steam account installs only its selected character before joining play",
                 "[steam][visit][join][save-sync][req:features/session:R1][req:features/session:R2]")
{
    Host();
    guest.files.result = LoadResult::Pending;
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.files.loads == 1; });
    REQUIRE(guest.net.Playing());
    CHECK_FALSE(guest.net.InParty());
    CHECK(host.net.Playing()->HostItems()->JoinOrder().size() == 1);
    CHECK(host.files.saves == 1);
    CHECK(guest.files.loaded.game == host.files.saved.game);
    const auto records = ReadRecords(guest.files.loaded);
    REQUIRE(records);
    REQUIRE(records->characters.size() == 1);
    CHECK(records->characters.front().id == guestId);
    CHECK(records->characters.front().account == kGuest);

    const auto old = guest.net.Callbacks();
    REQUIRE(old);
    old->replaced = true;
    const auto update = guest.files.FinishLoad();
    REQUIRE(update.transfer);
    guest.net.Playing()->Loaded(*update.transfer);
    Until([&] { return guest.net.InParty(); });
    CHECK(guest.net.Callbacks() != old);
    old->pickups.Post(cup);
    Frame();
    REQUIRE(guest.net.InParty());
    CHECK(old->pickups.Drain() == std::vector{cup});
    CHECK(guest.files.sheet == brought.sheet);
    CHECK(guest.files.inherited.at(goldStack) == 22);
    CHECK(guest.inventory.bag.at(goldStack) == 13);
    const auto seat = guest.net.Playing()->Actors().Status()->here;
    const auto playing = host.net.Playing()->PlayingCharacter(seat);
    REQUIRE(playing);
    CHECK(playing->account == kGuest);
    CHECK(playing->id == guestId);
    CHECK(playing->sheet == brought.sheet);
    CHECK(host.net.Playing()->SavedCharacters(kFriend) == std::vector{retained});
}

TEST_CASE_METHOD(SteamVisit, "A different account cannot see or import the host's saved character for a friend",
                 "[steam][visit][join][req:features/session:R2][req:features/session:R6]")
{
    Host();
    auto collision = brought;
    collision.id = retained.id;
    Choose(guest, collision, CharacterSourceRow::Current);
    Until([&] { return guest.net.Closed(); });
    CHECK(guest.visit.Problem().contains("character"));
    CHECK(guest.net.Reason() == JoinReason::Refused);
    CHECK(host.net.Reason() == JoinReason::None);
    CHECK(guest.visit.Room().GetStatus().state == SteamRoom::State::Idle);
    const auto lines = host.net.Playing()->Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text == "A guest couldn't join. " + guest.visit.Problem());
    Frame();
    CHECK(host.net.Playing()->Tools().DrainChat().empty());
    CHECK(host.visit.Problem().empty());
    CHECK(host.net.Problem().empty());
    CHECK(host.visit.Room().GetStatus().state == RoomState::Hosting);
    CHECK_FALSE(host.net.HasGuests());
    CHECK(host.files.saves == 0);
    CHECK(guest.files.loads == 0);
    CHECK(host.net.Playing()->SavedCharacters(kFriend) == std::vector{retained});
}

TEST_CASE_METHOD(SteamVisit, "Only the host hears a late refusal and the same guest can retry immediately",
                 "[steam][visit][join][req:features/session:R6]")
{
    Host();
    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] { return other.net.InParty(); });
    Frame();
    auto& party = *host.net.Playing();
    static_cast<void>(party.Tools().DrainChat());
    static_cast<void>(other.net.Playing()->Tools().DrainChat());

    host.files.refuse = true;
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.Closed(); });
    CHECK(guest.net.Reason() == JoinReason::TransferFailed);
    CHECK(host.visit.Problem().empty());
    CHECK(party.CanReceivePlayer(brought.id));
    CHECK(party.SavedCharacters(kGuest).empty());
    REQUIRE(other.net.InParty());
    CHECK(other.net.Playing()->Tools().DrainChat().empty());
    const auto lines = party.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text == "A guest couldn't join. The world couldn't be saved, sent or loaded.");

    host.files.refuse = false;
    Choose(guest, brought, CharacterSourceRow::Current);
    CHECK(party.Tools().DrainChat().empty());
    Until([&] { return guest.net.InParty(); });
    CHECK(guest.files.sheet == brought.sheet);
    CHECK(other.net.InParty());
}

TEST_CASE_METHOD(SteamVisit, "A direct loopback hello gets no offer even while an invited guest is choosing",
                 "[steam][visit][join][req:features/session:R6]")
{
    Host();
    Invite(guest);
    const auto source = other.net.OpenGuest();
    REQUIRE(source);
    REQUIRE(host.visit.Room().Account(source) == 0);
    REQUIRE(other.net.Connect(listener));
    Until([&] { return other.net.Closed() || other.net.Offer() || other.net.Playing(); });
    REQUIRE(other.net.Closed());
    CHECK_FALSE(other.net.Offer());
    CHECK_FALSE(other.visit.Problem().empty());
    CHECK_FALSE(host.net.HasGuests());
    CHECK(guest.net.Offer());
    CHECK(host.files.saves == 0);
    CHECK(other.files.loads == 0);
}

TEST_CASE_METHOD(SteamVisit, "The host quitting during the guest's native load ends the visit before installation",
                 "[steam][visit][session][req:features/session:R5]")
{
    Host();
    guest.files.result = LoadResult::Pending;
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.files.loads == 1; });
    REQUIRE(guest.net.Playing());
    REQUIRE(guest.net.Playing()->Loading() == LoadResult::Pending);
    const auto callbacks = guest.net.Callbacks();
    REQUIRE(callbacks);
    host.visit.Close();
    Until([&] { return !guest.events.closed.empty(); });
    REQUIRE(guest.events.closed.size() == 1);
    const auto lost = guest.events.closed.front();
    CHECK(lost.account == kHost);
    CHECK(guest.visit.Room().Account(lost.port) == 0);
    CHECK_FALSE(guest.net.Playing());
    CHECK_FALSE(guest.net.Callbacks());
    guest.inventory.busy = true;
    guest.visit.Close();
    guest.visit.Close();
    Frame();
    CHECK(guest.events.closed.empty());
    CHECK_FALSE(guest.net.Closed());
    CHECK_FALSE(guest.visit.Join(123));
    guest.inventory.busy = false;
    Until([&] { return guest.net.Closed(); });
    CHECK(guest.visit.Problem() == lost.reason);
    CHECK(guest.net.Reason() == JoinReason::LostConnection);
    CHECK(guest.visit.Problem().contains("host"));
    CHECK(callbacks->replaced.load());
    CHECK_FALSE(guest.net.InParty());
    CHECK_FALSE(guest.files.sheet);
}

TEST_CASE_METHOD(SteamVisit, "The host retires the departing guest's Steam tunnel as soon as ENet finishes",
                 "[steam][visit][session-exit][req:features/session:R2][req:features/session:R4]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] { return other.net.InParty(); });
    const auto before = guest.net.Playing()->Actors().Status();
    const auto& game = *host.net.Playing();
    REQUIRE(game.PlayingCharacter(before->here));

    auto updated = brought;
    ++updated.sheet->level;
    guest.net.Playing()->ReportCharacter(guestId, before->local, *updated.sheet);
    Frame(); // The report has left the guest but the host has not polled it yet.
    guest.net.FinishGuest(now);
    // Pause the guest after sending its ENet goodbye, before it can close Steam itself.
    for (int i = 0; i < 1000 && game.HasSeat(before->here); ++i)
    {
        (void)guest.visit.Update(++now);
        (void)host.visit.Update(now);
    }
    REQUIRE_FALSE(game.HasSeat(before->here));
    const auto saved = game.SavedCharacters(kGuest);
    REQUIRE(saved.size() == 1);
    CHECK(saved.front().sheet == updated.sheet);
    REQUIRE(guest.net.Finishing());
    auto& room = guest.visit.Room();
    CHECK(room.Update(++now).closed.empty());
    for (int i = 0; i < 1000 && guest.net.Finishing(); ++i)
        guest.net.Update(now);
    CHECK_FALSE(guest.net.Finishing()); // The host forwarded ENet's final ACK before closing Steam.
    const auto ended = room.Update(++now);
    REQUIRE(ended.closed.size() == 1);
    CHECK(ended.closed.front().account == kHost);
    CHECK(guest.visit.Problem().empty());

    Until([&] { return guest.net.Closed(); });
    REQUIRE(other.net.InParty());
    Choose(guest, updated, CharacterSourceRow::Host);
    Until([&] { return guest.net.InParty(); });
    CHECK(guest.net.Playing()->Actors().Status()->here != before->here);
    CHECK(guest.files.sheet == updated.sheet);
    CHECK(other.net.InParty());
}

TEST_CASE_METHOD(SteamVisit, "A Steam close during the guest's voluntary exit does not report another loss",
                 "[steam][visit][session-exit][req:features/session:R4]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    guest.net.FinishGuest(now);
    REQUIRE(guest.net.Finishing());
    host.visit.Close(); // Steam closes before the unreliable disconnect ACK can arrive.
    Until([&] { return guest.net.Closed(); });
    CHECK(guest.net.Reason() == JoinReason::None);
    CHECK(guest.visit.Problem().empty());
    CHECK(guest.visit.Room().GetStatus().state == RoomState::Idle);
}

TEST_CASE_METHOD(SteamVisit, "A lost guest retires on both games and rejoins while the friend keeps playing",
                 "[steam][visit][session-exit][req:features/session:R2][req:features/session:R4]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    const auto before = guest.net.Playing()->Actors().Status();
    const auto actor = before->local.actor;
    guest.copies.player = Dressed(before->local);
    guest.copies.player->looks.name = brought.sheet->name;
    guest.copies.player->state.level = brought.sheet->level;

    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] {
        return other.net.InParty() && host.copies.actors.contains(actor) && other.copies.actors.contains(actor);
    });
    const auto friendSeat = other.net.Playing()->Actors().Status()->here;
    const auto playing = host.net.Playing()->PlayingCharacter(friendSeat);
    REQUIRE(playing);
    CHECK(playing->account == kFriend);
    CHECK(playing->id == retained.id);

    // The host polls first, so the last report and the Steam close reach it together on the next frame.
    REQUIRE(guest.net.InParty());
    auto updated = brought;
    ++updated.sheet->level;
    guest.copies.player->state.level = updated.sheet->level;
    guest.net.Playing()->ReportCharacter(guestId, before->local, *updated.sheet);
    Frame();
    guest.visit.Close();
    Frame();
    REQUIRE(host.net.InParty());
    CHECK(host.events.closed.empty());
    const auto last = host.net.Playing()->PlayingCharacter(before->here);
    REQUIRE(last);
    CHECK(last->sheet == updated.sheet);
    Until([&] { return !host.events.closed.empty(); });
    REQUIRE(host.events.closed.size() == 1);
    CHECK(host.events.closed.front().account == kGuest);
    CHECK(host.visit.Room().Account(host.events.closed.front().port) == 0);
    Until([&] {
        return guest.net.Closed() && host.copies.deleted.contains(actor) && other.copies.deleted.contains(actor);
    });
    REQUIRE(host.net.InParty());
    REQUIRE(other.net.InParty());
    CHECK_FALSE(host.net.Playing()->PlayingCharacter(before->here));
    CHECK(host.net.Playing()->Actors().Status()->retired.contains({actor, before->local.life}));
    CHECK(other.net.Playing()->Actors().Status()->retired.contains({actor, before->local.life}));
    CHECK(host.net.Playing()->SavedCharacters(kGuest) == std::vector{*last});
    REQUIRE(host.net.Playing()->Grant({token, 2}));
    const StackKey reward{token};
    Until([&] { return other.inventory.bag.contains(reward); });
    CHECK(other.inventory.bag.at(reward) == 2);

    Choose(guest, updated, CharacterSourceRow::Host);
    Until([&] { return guest.net.InParty(); });
    const auto after = guest.net.Playing()->Actors().Status();
    CHECK(after->here != before->here);
    CHECK(after->local != before->local);
    const auto returned = host.net.Playing()->PlayingCharacter(after->here);
    REQUIRE(returned);
    CHECK(returned->id == guestId);
    CHECK(returned->account == kGuest);
    CHECK(guest.files.loads == 2);
    CHECK(guest.files.sheet == updated.sheet);
    CHECK(guest.inventory.bag.at(reward) == 2);
    CHECK(host.net.Playing()->SavedCharacters(kGuest).empty());
    CHECK(host.net.Playing()->HostItems()->JoinOrder().size() == 3);
    CHECK(other.net.InParty());
}

TEST_CASE_METHOD(SteamVisit, "A guest brings and restores its own learned knowledge instead of the host's",
                 "[records][knowledge][join][req:party/each-players-own:R2][req:features/session:R2]")
{
    constexpr uint32_t volume = 0xfe012345, tome = 0x109abc, spell = 0x102030;
    Host();
    auto player = brought;
    auto& own = *player.sheet;
    auto& reader = guest.files;
    auto& writer = host.files;
    own.books[volume] = {.teachesSkill = true};
    reader.inheritedSheet = *Hero(hostId, first, kHost, "Ana", 22).sheet;
    reader.inheritedSheet.ingredients[0x77e1c] = {8, 7};
    reader.inheritedSheet.enchantments = {0x10fb95};
    reader.inheritedSheet.books[volume] = {.read = true};
    reader.inheritedSheet.books[tome] = {.read = true};
    reader.inheritedSheet.spells = {0x9876};
    writer.inheritedSheet = reader.inheritedSheet;
    SECTION("A character with its own discoveries")
    {
        own.ingredients[0x77e1c] = {1, 1};
        own.enchantments = {0x10fb96};
    }
    SECTION("A new character that has learned nothing")
    {
    }
    Choose(guest, player, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    REQUIRE(ReadCharacter(reader).sheet == own);
    auto& playing = *reader.sheet;
    playing.ingredients[0x77e1c] = {5, 2};
    playing.books[volume] = {.read = true};
    playing.skills[7].level += 1;
    playing.books[tome] = {.read = true};
    playing.spells.push_back(spell);
    const auto learned = ReadCharacter(reader);
    REQUIRE(learned.sheet);

    const auto before = guest.net.Playing()->Actors().Status();
    guest.net.Playing()->ReportCharacter(guestId, before->local, *learned.sheet);
    Until([&] {
        const auto saved = host.net.Playing()->PlayingCharacter(before->here);
        return saved && saved->sheet == learned.sheet;
    });
    guest.visit.Close();
    Until([&] { return guest.net.Closed() && !host.net.HasGuests(); });
    reader.sheet.reset();
    reader.inheritedSheet.books.clear();
    reader.inheritedSheet.books[volume] = {.teachesSkill = true};
    Choose(guest, player, CharacterSourceRow::Host);
    Until([&] { return guest.net.InParty(); });
    CHECK(ReadCharacter(reader).sheet == learned.sheet);
    CHECK(writer.inheritedSheet.enchantments == std::vector<uint32_t>{0x10fb95});
    CHECK(writer.inheritedSheet.spells == std::vector<uint32_t>{0x9876});
}

TEST_CASE_METHOD(SteamVisit, "A guest waiting for a host reload gets an answer to another Steam invite",
                 "[steam][join][session][req:features/session:R1]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    REQUIRE(other.visit.Host(WorldId{544}, retained));
    Until([&] { return other.visit.Room().GetStatus().state == RoomState::Hosting; });
    const auto owner = host.net.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    host.files.available = false;
    REQUIRE(host.net.ResumeHost(nextWorld, *owner, nullptr));
    Until([&] { return guest.net.Playing() && guest.net.Playing()->Entry().phase == EntryPhase::Waiting; });

    REQUIRE(other.visit.Room().Invite(kGuest));
    guest.steam.ChooseJoin(other.visit.Room().GetStatus().lobby);
    Until([&] { return !guest.events.joinRequests.empty(); });
    CAPTURE(guest.visit.Problem(), host.visit.Problem(), guest.net.Reason(), host.files.busyChecks);
    REQUIRE(guest.net.Playing());
    const JoinFacts facts{
        .room = guest.visit.Room().GetStatus().state, .hasGame = true, .entry = guest.net.Playing()->Entry().phase};
    REQUIRE(facts.entry == EntryPhase::Waiting);
    const auto reply = DecideJoinCommand(facts, JoinCommand::Join);
    CHECK(reply.action == JoinAction::Notify);
    CHECK(reply.notice.contains("Leave"));
    host.files.available = true;
    Until([&] { return guest.net.InParty(); });
}

TEST_CASE_METHOD(SteamVisit, "Only a solo host can step down to accept another Steam invite",
                 "[steam][join][session][req:features/session:R1]")
{
    Host();
    const auto destination = host.visit.Room().GetStatus().lobby;
    auto& room = guest.visit.Room();
    CHECK(DecideJoinCommand({}, JoinCommand::Invite).action == JoinAction::Notify);
    CHECK(DecideJoinCommand({.inGame = true}, JoinCommand::Invite).action == JoinAction::HostThenInvite);
    REQUIRE(guest.visit.Host(nextWorld, brought));
    Until([&] { return room.GetStatus().state == RoomState::Hosting; });
    REQUIRE(host.visit.Room().Invite(kGuest));
    guest.steam.ChooseJoin(destination);
    Until([&] { return !guest.events.joinRequests.empty(); });
    const auto lobby = guest.events.joinRequests.front();
    REQUIRE(lobby == destination);
    REQUIRE(guest.net.Hosting());
    const JoinFacts alone{.room = room.GetStatus().state, .hasGame = true, .hasGuests = guest.net.HasGuests()};
    REQUIRE(DecideJoinCommand(alone, JoinCommand::Join).action == JoinAction::LeaveThenJoin);
    CHECK_FALSE(guest.visit.Join(lobby));
    guest.visit.Close();
    Until([&] { return guest.net.Closed(); });
    REQUIRE(guest.visit.Join(lobby));
    Until([&] { return guest.net.Offer().has_value(); });
    const auto& offer = *guest.net.Offer();
    const auto rows = Choices(offer, {}, &brought, nullptr);
    REQUIRE(rows.size() == 1);
    const auto pick = Pick(rows.front(), offer, {}, &brought, nullptr);
    REQUIRE(pick);
    REQUIRE(guest.net.Choose(*pick));
    Until([&] { return guest.net.InParty(); });
    CHECK_FALSE(guest.net.Hosting());
    CHECK(guest.files.sheet == brought.sheet);

    REQUIRE(other.visit.Host(WorldId{544}, retained));
    Until([&] { return other.visit.Room().GetStatus().state == RoomState::Hosting; });
    const auto another = other.visit.Room().GetStatus().lobby;
    for (auto* member : {&host, &guest})
    {
        REQUIRE(other.visit.Room().Invite(member->steam.GetUserId()));
        member->steam.ChooseJoin(another);
        Until([&] { return !member->events.joinRequests.empty(); });
        const JoinFacts facts{.room = member->visit.Room().GetStatus().state,
                              .hasGame = true,
                              .hasGuests = member->net.HasGuests(),
                              .entry = member->net.Playing()->Entry().phase};
        const auto answer = DecideJoinCommand(facts, JoinCommand::Join);
        CHECK(answer.action == JoinAction::Notify);
        CHECK_FALSE(answer.notice.empty());
        CHECK_FALSE(member->visit.Join(another));
        CHECK(member->visit.Room().GetStatus().lobby == destination);
        CHECK(member->net.InParty());
    }
    CHECK(host.net.HasGuests());
    CHECK_FALSE(other.net.HasGuests());
}

TEST_CASE_METHOD(SteamVisit, "A main menu Steam pick installs the kept or newly named character in the same lobby",
                 "[steam][join][pick][creation][req:features/session:R1][req:features/session:R2]")
{
    Host();
    Invite(other);
    const auto lobby = other.visit.Room().GetStatus().lobby;
    const auto& offer = *other.net.Offer();
    const auto rows = Choices(offer, {}, nullptr, nullptr);
    const auto panel = DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows});
    REQUIRE(panel.choices.size() == 2);
    REQUIRE(panel.choices.front().character);
    CHECK(panel.choices.front().character->shown == DescribeCharacter(retained));
    const bool create = GENERATE(false, true);
    const auto action = DecideJoinAction(panel, panel.revision, create ? 1 : 0);
    const auto fresh = Hero(CharacterId{12345}, third, kFriend, "Rinara", 0);
    const auto& expected = create ? fresh : retained;
    auto row = action.character;
    if (create)
    {
        REQUIRE(action.action == JoinAction::Create);
        Frame();
        REQUIRE(other.files.loads == 0);
        REQUIRE(host.files.saves == 0);
        const auto choices = Choices(offer, {}, nullptr, &fresh);
        REQUIRE(choices.size() == 2);
        row = choices.back();
        REQUIRE(row->source == CharacterSourceRow::Created);
    }
    else
        REQUIRE(action.action == JoinAction::Choose);
    REQUIRE(row);
    const auto selected = Pick(*row, offer, {}, nullptr, create ? &fresh : nullptr);
    REQUIRE(selected);
    REQUIRE(other.net.Choose(*selected));
    Until([&] { return other.net.InParty(); });
    CHECK(other.visit.Room().GetStatus().lobby == lobby);
    CHECK(other.files.loads == 1);
    CHECK(other.files.sheet == expected.sheet);
    const auto joined = host.net.Playing()->PlayingCharacter(other.net.Playing()->Actors().Status()->here);
    REQUIRE(joined);
    CHECK(joined->id == expected.id);
    CHECK(joined->account == kFriend);
}

TEST_CASE_METHOD(SteamVisit, "Steam ping belongs to the measured tunnel and can be unavailable independently of ENet",
                 "[steam][visit][diagnostics][infrastructure]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] { return other.net.InParty() && host.net.Playing()->Tools().Roster().size() == 2; });
    host.steam.pings.emplace(kGuest, 37);
    other.steam.pings.emplace(kHost, 0);
    const auto rows = host.net.Connections();
    REQUIRE(rows.size() == 2);
    const auto firstGuest = guest.net.Playing()->Actors().Status();
    const auto secondGuest = other.net.Playing()->Actors().Status();
    REQUIRE(firstGuest);
    REQUIRE(secondGuest);
    const auto measured = std::ranges::find(rows, firstGuest->here, &PlayerConnection::player);
    REQUIRE(measured != rows.end());
    CHECK(measured->steamPingMs == 37);
    const auto missing = std::ranges::find(rows, secondGuest->here, &PlayerConnection::player);
    REQUIRE(missing != rows.end());
    CHECK_FALSE(missing->steamPingMs);
    CHECK(missing->quality.Connection != 0);
    const auto away = other.net.Connections();
    REQUIRE(away.size() == 1);
    CHECK(away.front().steamPingMs == 0);
}

TEST_CASE_METHOD(SteamVisit, "Only the congested guest yields its background save turn in a Steam room",
                 "[steam][visit][save-cache][req:features/session:R3]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] { return other.net.InParty(); });
    auto& party = *host.net.Playing();
    auto files = host.files.saved;
    REQUIRE_FALSE(files.game.empty());
    files.game.back() ^= 1;
    host.steam.congested = kGuest;
    party.Distribute(PrepareWorld(files));
    Until([&] { return other.net.Playing()->Transfer().ahead == 1; });
    CHECK(party.Transfer().deferred > 0);
    CHECK(guest.net.Playing()->Transfer().ahead == 0);
    CHECK(guest.net.InParty());
    host.steam.congested = 0;
    Until([&] { return guest.net.Playing()->Transfer().ahead == 1; });
    CHECK(guest.net.Playing()->Transfer().aheadDropped == 0);
    CHECK(other.net.Playing()->Transfer().ahead == 1);
}

TEST_CASE("A player's input that can act always carries the travel gate the plugin's hook reads",
          "[play][steam][join][travel][req:features/travel:R3]")
{
    // native-mounted-join 20261220-161903: the join's follow ran natively with the input open and no gate on it,
    // so its completion was lost and the guest stood until the next follow 15 s later.
    constexpr Destination hall{0, {SubjectId{0x101}, 10, 2, 1, 0.6f}};
    constexpr Destination field{0, {SubjectId{0x103}, 110, -20, 94, 1.8f}};
    SteamHub hub;
    SteamPlayer host(hub, kHost, nullptr, true);
    SteamPlayer guest(hub, kGuest, nullptr, true);
    host.travel.Stand(hall);
    guest.travel.Stand(field);
    FakePlay local(host.files, kHost);
    FakePlay remote(guest.files, kGuest);
    PlaySession home(host.visit, local);
    PlaySession away(guest.visit, remote);
    uint64_t now{};
    unsigned ungated{};
    const auto step = [&] {
        // Skyrim's frame runs 40438 between two of our frame boundaries.
        for (const auto* input : {local.input.get(), remote.input.get()})
            if (input && input->CanAct() && !input->travel.load())
                ++ungated;
        host.travel.Process(local.input);
        guest.travel.Process(remote.input);
        local.frame.now = ++now;
        remote.frame.now = now;
        home.BetweenFrames();
        away.BetweenFrames();
        host.copies.Render();
        guest.copies.Render();
    };
    const auto until = [&](auto done) {
        for (int i = 0; i < 1000 && !done(); ++i)
            step();
        CAPTURE(now, home.Problem(), away.Problem());
        REQUIRE(done());
    };

    host.inventory.reader = GENERATE(false, true);
    CAPTURE(host.inventory.reader);
    REQUIRE(home.Host(kHost));
    for (int i = 0; i < 3; ++i)
        step();
    host.inventory.reader = false;
    until([&] { return host.visit.Room().GetStatus().state == RoomState::Hosting; });
    guest.files.identity = {123, true};
    remote.BackUp();
    REQUIRE(host.visit.Room().Invite(kGuest));
    REQUIRE(guest.visit.Join(host.visit.Room().GetStatus().lobby));
    away.Joining(kGuest);
    until([&] { return guest.net.Offer().has_value(); });
    std::array characters{Hero(guestId, second, kGuest, "Bryn", 13)};
    const auto& offer = *guest.net.Offer();
    const auto rows = Choices(offer, characters, nullptr, nullptr);
    REQUIRE(rows.size() == 1);
    const auto selected = Pick(rows.front(), offer, characters, nullptr, nullptr);
    REQUIRE(selected);
    REQUIRE(guest.net.Choose(*selected));
    away.Selected();
    until([&] { return guest.travel.alignments > 0; });
    CHECK(guest.travel.follows.size() == 1);
    CHECK(ungated == 0);
}
