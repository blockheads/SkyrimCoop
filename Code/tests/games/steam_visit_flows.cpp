#include <catch2/catch.hpp>
#include <core/Versions.h>
#include <fake/FakeSteam.h>
#include <fake/SaveGames.h>
#include <join/Images.h>
#include <join/SteamRoom.h>
#include <join/rules/Picker.h>
#include <plugin/Play/NetworkGame.h>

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
    SteamRoom room{steam};
    FakeInventory inventory;
    FakeCopies copies;
    FakeSave files{inventory, copies};
    NetworkGame net{{.inventory = inventory, .copies = &copies, .saves = &files},
                    {"same", {Versions::Pack(1, 7, 104), Versions::Pack(2, 3, 1)}, {{{"Skyrim.esm", 0, false}}}},
                    room};
    std::optional<SteamRoom::Closed> lost;

    SteamPlayer(SteamHub& aHub, uint64_t aAccount) : steam(aHub, aAccount)
    {
    }

    void Frame(uint64_t aNow)
    {
        net.BetweenFrames();
        const auto events = room.Update(aNow);
        if (events.opened)
        {
            REQUIRE(events.opened->account == kHost);
            REQUIRE(net.Connect(events.opened->port));
        }
        for (const auto& closed : events.closed)
        {
            lost = closed;
            CHECK(room.Account(closed.port) == 0);
            net.Lost(closed.port, closed.reason);
        }
        net.Update(aNow);
        room.Flush();
    }

    void Leave()
    {
        // Lose the tunnel first. The other game must retire the route without an ENet goodbye.
        room.Stop();
        net.Close();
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

    void Until(auto aDone)
    {
        for (int frame = 0; frame < 1000 && !aDone(); ++frame)
        {
            host.Frame(++now);
            guest.Frame(now);
            other.Frame(now);
        }
        CAPTURE(now, host.net.Problem(), guest.net.Problem(), other.net.Problem());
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
        listener = host.net.Host(world, local, &saved);
        REQUIRE(listener);
        REQUIRE(host.room.Host(listener));
        Until([&] { return host.room.Ready(); });
        REQUIRE(host.net.Playing()->Story() == kStory);
    }

    void Invite(SteamPlayer& aPlayer)
    {
        REQUIRE(host.room.Invite(aPlayer.steam.GetUserId()));
        REQUIRE_FALSE(aPlayer.steam.invites.empty());
        aPlayer.steam.ChooseJoin(aPlayer.steam.invites.back().first);
        const auto requests = aPlayer.room.Update(++now).joinRequests;
        REQUIRE(requests == std::vector{host.room.GetStatus().lobby});
        REQUIRE(aPlayer.room.Join(requests.front(), aPlayer.net.OpenGuest()));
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
    guest.files.FinishLoad();
    guest.net.Playing()->Loaded({guest.files.key, LoadResult::Loaded});
    Until([&] { return guest.net.InParty(); });
    CHECK(guest.net.Callbacks() != old);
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
    CHECK(guest.net.Problem().contains("character"));
    CHECK_FALSE(host.net.HasGuests());
    CHECK(host.files.saves == 0);
    CHECK(guest.files.loads == 0);
    CHECK(host.net.Playing()->SavedCharacters(kFriend) == std::vector{retained});
}

TEST_CASE_METHOD(SteamVisit, "A direct loopback hello gets no offer even while an invited guest is choosing",
                 "[steam][visit][join][req:features/session:R6]")
{
    Host();
    Invite(guest);
    const auto source = other.net.OpenGuest();
    REQUIRE(source);
    REQUIRE(host.room.Account(source) == 0);
    REQUIRE(other.net.Connect(listener));
    Until([&] { return other.net.Closed() || other.net.Offer() || other.net.Playing(); });
    REQUIRE(other.net.Closed());
    CHECK_FALSE(other.net.Offer());
    CHECK_FALSE(other.net.Problem().empty());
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
    host.Leave();
    Until([&] { return guest.net.Closed(); });
    REQUIRE(guest.lost);
    CHECK(guest.lost->account == kHost);
    CHECK(guest.net.Problem() == guest.lost->reason);
    CHECK(guest.net.Problem().contains("host"));
    CHECK(callbacks->replaced.load());
    CHECK_FALSE(guest.net.InParty());
    CHECK_FALSE(guest.files.sheet);
}

TEST_CASE_METHOD(SteamVisit, "A lost guest retires on both games and rejoins while the friend keeps playing",
                 "[steam][visit][session-exit][req:features/session:R2][req:features/session:R4]")
{
    Host();
    Choose(guest, brought, CharacterSourceRow::Current);
    Until([&] { return guest.net.InParty(); });
    const auto before = guest.net.Playing()->Actors().Status();
    const auto actor = before->local.actor;
    auto updated = brought;
    ++updated.sheet->level;
    guest.copies.player = Dressed(before->local);
    guest.copies.player->looks.name = updated.sheet->name;
    guest.copies.player->state.level = updated.sheet->level;
    guest.net.Playing()->ReportCharacter(guestId, before->local, *updated.sheet);
    Until([&] {
        const auto record = host.net.Playing()->PlayingCharacter(before->here);
        return record && record->sheet == updated.sheet;
    });

    Choose(other, retained, CharacterSourceRow::Host);
    Until([&] {
        return other.net.InParty() && host.copies.actors.contains(actor) && other.copies.actors.contains(actor);
    });
    const auto friendSeat = other.net.Playing()->Actors().Status()->here;
    const auto playing = host.net.Playing()->PlayingCharacter(friendSeat);
    REQUIRE(playing);
    CHECK(playing->account == kFriend);
    CHECK(playing->id == retained.id);

    guest.Leave();
    Until([&] {
        return guest.net.Closed() && host.copies.deleted.contains(actor) && other.copies.deleted.contains(actor);
    });
    REQUIRE(host.lost);
    CHECK(host.lost->account == kGuest);
    REQUIRE(host.net.InParty());
    REQUIRE(other.net.InParty());
    CHECK_FALSE(host.net.Playing()->PlayingCharacter(before->here));
    CHECK(host.net.Playing()->Actors().Status()->retired.contains({actor, before->local.life}));
    CHECK(other.net.Playing()->Actors().Status()->retired.contains({actor, before->local.life}));
    REQUIRE(host.net.Playing()->SavedCharacters(kGuest).size() == 1);
    CHECK(host.net.Playing()->SavedCharacters(kGuest).front().id == guestId);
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
