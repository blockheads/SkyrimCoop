#include <Messages/MapMessages.h>
#include <Interface/PartyMarkerLabel.h>
#include <fake/FakeMapMovie.h>
#include <fake/SaveGames.h>
#include <fake/TravelGames.h>
#include <game/GameInput.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr MapPoint west{0x3c, -1000, 2000, 30}, east{0x3c, 1000, 2000, 30};
constexpr Discovery discovered{0x14abc, true, true};

void Pick(TravelingGame& aGame, std::optional<MapPoint> aPin)
{
    GameInput input;
    input.playing = true;
    REQUIRE(input.PickPin(aPin));
    aGame.map.pin = aPin; // The native menu finishes an admitted pick immediately.
    input.Deliver(aGame.game, true);
}

void FindPlace(TravelingGame& aGame, Discovery aPlace)
{
    aGame.map.places[aPlace.reference] = aPlace;
    GameInput input;
    input.playing = true;
    input.markers.Post(aPlace.reference);
    input.Deliver(aGame.game, true);
}
} // namespace

TEST_CASE_METHOD(TravelGames, "One custom marker follows the last ordered edit, including its author's own map",
                 "[shared][party-markers][req:party/the-partys:R9]")
{
    Pick(away, west);
    Frames(6);
    CHECK(home.map.pin == west);
    CHECK(other.map.pin == west);
    CHECK(away.map.writes == 0);

    Pick(home, east);
    Frames(6);
    CHECK(away.map.pin == east);
    CHECK(other.map.pin == east);

    // The two guests pick before either hears the other. The later choice can equal the old pin.
    Pick(away, west);
    Pick(other, east);
    Frames(6);
    CHECK(home.map.pin == east);
    CHECK(away.map.pin == home.map.pin);
    CHECK(other.map.pin == home.map.pin);

    Pick(other, {});
    Frames(6);
    CHECK_FALSE(home.map.pin);
    CHECK_FALSE(away.map.pin);
    CHECK_FALSE(other.map.pin);
}

TEST_CASE_METHOD(TravelGames, "A repeated party pin needs one transfer per guest until the pin actually changes",
                 "[party-markers][req:party/the-partys:R9]")
{
    Session received(world, ben, ana);
    const auto send = [&](std::optional<MapPoint> pin) {
        Pick(home, pin);
        for (int i = 0; i < 4; ++i)
        {
            now += 16;
            home.Frame(now);
            for (auto& packet : host.Outgoing())
                if (packet.destination == ben)
                    received.Bind(ana).Receive(std::move(packet.bytes));
        }
        unsigned pages{};
        for (const auto& delivery : received.Drain())
            if (delivery.notice && MessageAs<NotifyMapChange>(*delivery.notice))
                ++pages;
        return pages;
    };
    CHECK(send(west) == 1);
    CHECK(send(west) == 0);
    CHECK(send(east) == 1);
    CHECK(send(west) == 1);
    CHECK(send({}) == 1);
    CHECK(send({}) == 0);
}

TEST_CASE_METHOD(TravelGames, "A refused set or removal restores the last ordered party pin",
                 "[shared][party-markers][req:party/the-partys:R9]")
{
    Pick(home, west);
    Frames(6);
    REQUIRE(away.map.pin == west);
    Pick(away, MapPoint{0x99, 50, 10, 20}); // A world the host cannot resolve.
    Frames(6);
    CHECK(away.map.pin == west);

    host.SetPlayer(ben, {second, false}); // The host has seen the death first.
    Pick(away, east);
    Frames(6);
    CHECK(away.map.pin == west);
    Pick(away, {});
    Frames(6);
    CHECK(away.map.pin == west);
    Pick(away, {});
    Pick(other, east);
    Frames(6);
    CHECK(home.map.pin == east);
    CHECK(away.map.pin == east);
    CHECK(other.map.pin == east);
}

TEST_CASE_METHOD(TravelGames, "A guest discovers a site and another guest can lead the normal map trip there",
                 "[shared][travel][req:party/the-partys:R9][req:features/travel:R1]")
{
    for (auto* game : {&home, &away, &other})
        game->map.places[discovered.reference] = {discovered.reference, true, false};
    Pick(home, west);
    FindPlace(away, discovered);
    Frames(8);
    for (auto* game : {&home, &away, &other})
    {
        REQUIRE(game->map.places.at(discovered.reference) == discovered);
        CHECK(game->map.pin == west);
    }
    CHECK(home.map.writes == 1);
    CHECK(away.map.writes == 1); // The pin alone.
    const auto reads = away.map.reads;
    Frames(40);
    CHECK(away.map.reads == reads);

    other.native.markers.emplace(97, road); // Skyrim's local handle, distinct from the shared REFR.
    other.native.queue = QueuedMove{{}, 97};
    Frames(16);
    Together(road);
    CHECK(home.native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "Only the host can reveal a location without discovering it or remove travel",
                 "[shared][party-markers][req:party/the-partys:R9]")
{
    const Discovery grey{discovered.reference, true, false};
    for (auto* game : {&home, &away, &other})
        game->map.places[grey.reference] = {grey.reference, false, false};
    FindPlace(away, grey);
    Frames(6);
    CHECK_FALSE(home.map.places.at(grey.reference).visible);
    FindPlace(home, grey);
    Frames(6);
    CHECK(away.map.places.at(grey.reference) == grey);
    CHECK(other.map.places.at(grey.reference) == grey);
    FindPlace(home, discovered);
    Frames(6);
    CHECK(other.map.places.at(grey.reference) == discovered);
    FindPlace(home, grey);
    Frames(6);
    CHECK(other.map.places.at(grey.reference) == grey);
    // Irrelevant shared change bit, then a reference present only on the guest.
    const auto reads = home.map.reads;
    host.Maps().Changed(1235);
    Frames(3);
    CHECK(home.map.reads == reads + 1);
    CHECK_FALSE(other.map.places.contains(1235));
    FindPlace(away, {1234, true, true});
    Frames(6);
    CHECK_FALSE(home.map.places.contains(1234));
}

TEST_CASE_METHOD(TravelGames, "A travel or exit boundary drops even previously posted map actions",
                 "[party-markers][req:party/the-partys:R9]")
{
    home.map.places[discovered.reference] = {discovered.reference};
    away.map.places[discovered.reference] = discovered;
    GameInput input;
    input.playing = true;
    input.fallen = true;
    CHECK_FALSE(input.PickPin(west));
    input.fallen = false;
    REQUIRE(input.PickPin(west));
    away.map.pin = west;
    input.markers.Post(discovered.reference);
    input.replaced = true;
    CHECK_FALSE(input.PickPin({}));
    input.Deliver(guest, true);
    input.replaced = false;
    input.Deliver(guest, true);
    Frames(6);
    CHECK_FALSE(home.map.pin);
    CHECK_FALSE(away.map.pin);
    CHECK_FALSE(home.map.places.at(discovered.reference).visible);
}

TEST_CASE_METHOD(TravelGames, "Every other player has one moving named marker and a compass icon",
                 "[party-markers][shared][req:features/tools:R5]")
{
    host.Actors().Report(Dressed(first));
    guest.Actors().Report(Dressed(second));
    other.game.Actors().Report(Dressed(thirdTraveler));
    Frames(24);
    for (auto* game : {&home, &away, &other})
    {
        REQUIRE(game->map.shown.size() == 2);
        for (const auto& [id, marker] : game->map.shown)
        {
            CHECK(marker.name == game->game.Tools().Name(id));
            CHECK(marker.localMap);
            CHECK(marker.at.place.cell == inn.place.cell);
            const auto& actor = game->copies.actors.at(marker.body.actor);
            CHECK(actor.key.body == marker.body);
            CHECK(actor.key.form != 0x14);
            const auto& shown = game->playback.positions.at(marker.body.actor);
            CHECK(marker.at.place.cell == shown.cell);
            CHECK(marker.at.place.x == Approx(shown.x));

            for (const std::string root : {"_root.WorldMap", "_root.WorldMap.LocalMapMenu.IconDisplay"})
            {
                FakeMapMovie movie;
                const auto path = root + ".MarkerContainer.SkyrimCoopPartyMarkers.Player" +
                                  std::to_string(static_cast<uint32_t>(id));
                movie.AttachMarker(path);
                CHECK_FALSE(movie.NameVisible(path));
                SetPartyMarkerLabel(movie, path, marker.name);
                CHECK(std::get<std::string>(movie.Variables.at(path + ".textField.text")) == marker.name);
                CHECK(movie.NameVisible(path));
            }
        }
    }
    CHECK_FALSE(home.map.shown.contains(ana));
    CHECK_FALSE(away.map.shown.contains(ben));
    CHECK_FALSE(other.map.shown.contains(cy));
    Pick(home, west);
    away.playback.player->x += 120;
    Frames(30);
    const auto marker = home.map.shown.at(ben);
    CHECK(marker.name == "Ria");
    CHECK(marker.at.place.x == Approx(away.playback.player->x));
    REQUIRE(marker.bearing);
    CHECK(*marker.bearing == Approx(90));
    CHECK(home.map.pin == west);
    const auto draws = home.map.refreshes;
    const auto lookups = home.cells.lookups;
    Frames(30);
    CHECK(home.map.refreshes == draws);
    CHECK(home.cells.lookups == lookups);
}

TEST_CASE_METHOD(TravelGames, "Leaving clears a party marker on three maps and rejoining creates exactly one",
                 "[party-markers][session][req:features/tools:R5][req:party/the-partys:R9]")
{
    host.Actors().Report(Dressed(first));
    guest.Actors().Report(Dressed(second));
    other.game.Actors().Report(Dressed(thirdTraveler));
    Pick(home, west);
    Frames(24);
    REQUIRE(home.map.shown.size() == 2);
    REQUIRE(other.map.shown.contains(ben));
    REQUIRE(away.map.shown.size() == 2);
    host.Leave(ben);
    Frames(8);
    static_cast<void>(guest.ReleaseWorld());
    CHECK(away.map.shown.empty());
    CHECK_FALSE(home.map.shown.contains(ben));
    CHECK_FALSE(other.map.shown.contains(ben));
    CHECK(home.map.shown.size() == 1);
    CHECK(other.map.shown.size() == 1);
    CHECK(home.map.pin == west);
    CHECK(other.map.pin == west);

    // A retired seat cannot rejoin. Bring the same saved character back with a fresh seat and life.
    constexpr PlayerId seat{0x104};
    constexpr ActorLife returned{second.actor, LifeId{17}};
    TravelingGame back(seat, returned, inn);
    REQUIRE(host.Join(seat, {returned}, {}, static_cast<CharacterId>(second.actor)));
    back.game.Actors().Report(Dressed(returned));
    for (int i = 0; i < 30; ++i)
    {
        for (auto& packet : back.game.Outgoing())
            host.Bind(seat).Receive(std::move(packet.bytes));
        for (auto& packet : other.game.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        home.Frame(now += 16);
        for (auto& packet : host.Outgoing())
            (packet.destination == seat ? back.game : other.game).Bind(ana).Receive(std::move(packet.bytes));
        back.Frame(now);
        other.Frame(now);
    }
    for (const auto* side : {&home, &other, &back})
    {
        CHECK(side->map.pin == west);
        CHECK(side->map.shown.size() == 2);
        CHECK_FALSE(side->map.shown.contains(ben));
    }
    CHECK(home.map.shown.at(seat).body == returned);
    CHECK(other.map.shown.at(seat).body == returned);
    CHECK(back.map.shown.at(ana).body == first);
    CHECK(back.map.shown.at(cy).body == thirdTraveler);
}

TEST_CASE("A late guest gets today's pin and discoveries, leaves and returns with one new marker",
          "[party-markers][session][shared][join][req:features/tools:R5][req:party/the-partys:R9]")
{
    TravelingGame home(ana, first, inn);
    home.map.pin = west;
    auto& host = home.game;
    REQUIRE(host.Join(ana, {first}));
    host.Actors().Report(Dressed(first));
    FindPlace(home, discovered);
    const Discovery grey{discovered.reference + 1, true, false};
    FindPlace(home, grey);
    uint64_t tick{};
    for (int i = 0; i < 8; ++i)
        home.Frame(tick += 16);
    CHECK(home.cells.lookups == 0);

    const auto join = [&](PlayerId aId, ActorLife aBody, std::optional<MapPoint> aExpected) {
        TravelingGame visitor(aId, aBody, inn);
        visitor.map.pin = east;
        visitor.map.places[discovered.reference] = {discovered.reference};
        visitor.map.places[grey.reference] = {grey.reference};
        Session received(world, aId, ana);
        REQUIRE(host.Join(aId, {aBody}));
        visitor.game.Actors().Report(Dressed(aBody));
        for (int i = 0; i < 24; ++i)
        {
            for (auto& packet : visitor.game.Outgoing())
                host.Bind(aId).Receive(std::move(packet.bytes));
            home.Frame(tick += 16);
            for (auto& packet : host.Outgoing())
            {
                received.Bind(ana).Receive(packet.bytes);
                visitor.game.Bind(ana).Receive(std::move(packet.bytes));
            }
            visitor.Frame(tick);
        }
        unsigned pages{};
        for (const auto& delivery : received.Drain())
            if (delivery.notice && MessageAs<NotifyMapChange>(*delivery.notice))
                ++pages;
        CHECK(pages == 1);
        CHECK(visitor.map.pin == aExpected);
        CHECK(visitor.map.places.at(discovered.reference) == discovered);
        CHECK(visitor.map.places.at(grey.reference) == grey);
        REQUIRE(home.map.shown.size() == 1);
        CHECK(home.map.shown.at(aId).body == aBody);
        CHECK(visitor.map.shown.contains(ana));
        host.Leave(aId);
        home.Frame(tick += 16);
        CHECK(home.map.shown.empty());
        CHECK(host.Tools().Roster().empty());
        static_cast<void>(visitor.game.ReleaseWorld());
        CHECK(visitor.map.shown.empty());
        CHECK(visitor.map.clears == 1);
        CHECK(home.map.pin == aExpected);
    };
    join(ben, second, west);
    Pick(home, {});
    for (int i = 0; i < 6; ++i)
        home.Frame(tick += 16);
    join(cy, thirdTraveler, {});
}

TEST_CASE_METHOD(TravelGames, "A corpse keeps its last position until that player leaves",
                 "[party-markers][shared][req:features/tools:R5]")
{
    guest.Actors().Report(Dressed(second));
    away.playback.player->x += 75;
    Frames(24);
    REQUIRE(home.map.shown.contains(ben));
    const auto before = home.map.shown.at(ben).at;
    host.SetPlayer(ben, {second, false});
    Frames(6);
    home.playback.positions.erase(second.actor);
    Frames(5);
    REQUIRE(home.map.shown.contains(ben));
    CHECK(home.map.shown.at(ben).at == before);
    host.Leave(ben);
    Frames(5);
    CHECK_FALSE(home.map.shown.contains(ben));
    CHECK_FALSE(other.map.shown.contains(ben));
}

TEST_CASE("A load withdraws both displays and starts from the loaded game's map",
          "[party-markers][load][req:features/tools:R5][req:party/the-partys:R9]")
{
    FakeMap home, away;
    home.pin = west;
    home.places[discovered.reference] = away.places[discovered.reference] = {discovered.reference};
    FakeCells cells;
    cells.others = 0;
    SaveGames games{{.cells = &cells, .maps = &home}, {.cells = &cells, .maps = &away}};
    games.home.player = Location{hall, 15};
    const auto before = games.SaveNow();
    games.Arrive();
    CHECK(away.pin == west);
    games.away.player = Location{hall, 51};
    games.now += 100;
    games.guest.Actors().Report(Dressed(second));
    away.places[discovered.reference] = discovered;
    games.guest.Maps().Changed(discovered.reference);
    games.guest.Maps().Pick(east);
    // Let the remote path reach the last sample and the reliable stop before the rewind.
    for (int i = 0; i < 12; ++i)
    {
        games.now += 15;
        games.Frame();
    }
    REQUIRE(home.shown.contains(ben));
    CHECK(home.shown.at(ben).at.place.x == Approx(51));
    CHECK(home.pin == east);
    CHECK(home.places.at(discovered.reference) == discovered);

    const auto clears = away.clears;
    games.Resume(rewindWorld, before);
    games.awayActors.player = Dressed(second);
    // FakeSave transfers the co-save. Supply the native marker state restored by the earlier ESS.
    home.pin = west;
    home.places[discovered.reference] = away.places[discovered.reference] = {discovered.reference};
    games.Frame(24);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    CHECK(home.clears > 0);
    CHECK(away.clears > clears);
    CHECK(away.pin == west);
    CHECK_FALSE(away.places.at(discovered.reference).fastTravel);
    REQUIRE(home.shown.size() == 1);
    CHECK(home.shown.at(ben).at.place.x == Approx(15));
}
