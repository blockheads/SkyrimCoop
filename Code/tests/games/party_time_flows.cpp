#include <Messages/ObjectMessages.h>
#include <Messages/TimeMessages.h>
#include <Wire/NotifyMessageFactory.h>
#include <fake/FakeHolders.h>
#include <fake/FakeTime.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/SaveGames.h>
#include <game/GameInput.h>
#include <time/rules/Clock.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr ActorLife thirdPlayer{SubjectId{0x300000002}, LifeId{79}};

struct ClockGames
{
    FakeTime home, away, last;
    FakeWorld originals, replicas;
    FakeInventory a, b, c;
    FakeHolders chests{a}, localChests{b};
    FakeCopies hostActors, guestActors;
    FakeSave writer{a, hostActors}, reader{b, guestActors};
    FixtureGame host{world, ana, ana, first, {.inventory = a, .saves = &writer, .holders = &chests,
                                              .time = &home, .objects = &originals}};
    Game guest{world, ben, ana, second, {.inventory = b, .saves = &reader, .holders = &localChests,
                                         .time = &away, .objects = &replicas}};
    Game third{world, cy, ana, thirdPlayer, {.inventory = c, .time = &last}};
    uint64_t now{1000};
    std::map<PlayerId, Game*> guests{{ben, &guest}};

    ClockGames()
    {
        writer.OpenHost(host);
        REQUIRE(host.Join(ben, {second}));
        away.local.calendar = TimeModel{};
        Settle();
    }
    void JoinThird()
    {
        guests.emplace(cy, &third);
        REQUIRE(host.Join(cy, {thirdPlayer}));
        Settle();
    }
    void Send(Game& aGame, PlayerId aSender)
    {
        for (auto& packet : aGame.Outgoing())
        {
            const auto& receiver = packet.destination == ana ? host : *guests.at(packet.destination);
            receiver.Bind(aSender).Receive(std::move(packet.bytes));
        }
    }
    void Settle(int aFrames = 8)
    {
        for (int i = 0; i < aFrames; ++i)
        {
            for (auto [id, game] : guests)
                Send(*game, id);
            host.UpdateAt(now);
            Send(host, ana);
            host.BetweenFrames();
            for (auto [_, game] : guests)
            {
                game->UpdateAt(now);
                game->BetweenFrames();
            }
        }
    }
};
} // namespace

TEST_CASE_METHOD(ClockGames, "A guest weather spell orders a real sky change and releases the override",
                 "[magic][time][weather][join][req:features/magic:R3]")
{
    GameInput input;
    const WeatherSpell clear{second, 0xfe001234, WeatherAction::Set, true, true};
    input.CastWeather(clear);
    input.playing = true;
    input.Deliver(guest, true);
    Settle();
    CHECK(home.weather.empty());

    // An active effect on the local player starts a Papyrus stack. The queued command
    // must come from that stack, before ForceActive can become a delayed native job.
    const auto vm = guest.ScriptInput();
    const auto effect = vm->Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(effect);
    vm->Query(1, effect, 0x2001200000014, {});
    vm->Start(1, 11);
    const auto weather = [&](NativeCall aCall) {
        const auto plan = vm->Native(11, 0x2001200000014).Plan(aCall);
        REQUIRE(plan.suppress);
        REQUIRE(plan.weather);
        input.CastWeather(*plan.weather);
    };
    input.CastWeather({first, 111, WeatherAction::Force});
    input.CastWeather({{second.actor, LifeId{45}}, 222, WeatherAction::Force});
    input.CastWeather({second, 0xff002345, WeatherAction::Set});
    NativeCall activate{{"Weather", "SetActive"}, clear.weather};
    activate.overrideWeather = true;
    activate.accelerate = true;
    weather(activate);
    input.Deliver(guest, true);
    Settle();
    CHECK(home.weather == std::vector{clear});
    CHECK(away.held == clear.weather);
    CHECK(away.weather.empty());
    last.local.sky.region = 22;
    home.regions[22] = 303;
    JoinThird();
    CHECK(last.held == clear.weather);
    CHECK(home.weather.size() == 1);

    const WeatherSpell release{second, 0, WeatherAction::Release};
    weather({{"Weather", "ReleaseOverride"}});
    input.Deliver(guest, true);
    Settle();
    CHECK(home.weather == std::vector{clear, release});
    CHECK(last.held == 303);
    weather({{"Weather", "ForceActive"}, clear.weather});
    vm->End(11);
    input.replaced = true;
    input.Deliver(guest, true);
    Settle();
    CHECK(home.weather.size() == 2);
}

TEST_CASE_METHOD(ClockGames, "Only current players hear who changed the time or weather, once per command",
                 "[time][weather][dev-commands][chat][req:features/tools:R2][req:features/tools:R6]")
{
    static_cast<void>(host.Tools().DrainChat());
    static_cast<void>(guest.Tools().DrainChat());
    REQUIRE(guest.Tools().Submit("/weather storm").action == ChatAction::Ignore);
    Settle();
    REQUIRE(host.Tools().Submit("/settime 1 30").action == ChatAction::Ignore);
    Settle();
    const std::vector<ChatLine> expected{
        {{}, {}, host.Tools().Name(ben) + " used /weather storm.", true},
        {{}, {}, host.Tools().Name(ana) + " used /settime 1 30.", true}};
    CHECK(host.Tools().DrainChat() == expected);
    CHECK(guest.Tools().DrainChat() == expected);
    CHECK(home.weather.size() == 1);
    CHECK(home.advances == 1);
    REQUIRE(guest.Tools().Submit("/weather 14").action == ChatAction::Ignore);
    REQUIRE(guest.Tools().Submit("/settime 24 00").action == ChatAction::Ignore);
    Settle();
    CHECK(host.Tools().DrainChat().empty());
    const auto errors = guest.Tools().DrainChat();
    REQUIRE(errors.size() == 2);
    CHECK(errors.front().system);
    CHECK(errors.front().text.starts_with("Use /weather"));
    CHECK(errors.back().system);
    CHECK(errors.back().text.starts_with("Use /settime"));
    JoinThird();
    CHECK(third.Tools().DrainChat().empty());
    CHECK(last.held == 0xc8220);
    CHECK(last.local.calendar == home.local.calendar);
    CHECK(home.weather.size() == 1);
    CHECK(home.advances == 1);
}

TEST_CASE_METHOD(ClockGames, "Malformed clock commands neither change the world nor announce a fallback",
                 "[time][weather][dev-commands][chat][req:features/tools:R2][req:features/tools:R6]")
{
    static_cast<void>(host.Tools().DrainChat());
    static_cast<void>(guest.Tools().DrainChat());
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<SetTimeCommandRequest>({1440, 0}));
    sender.Send(MessageFrom<SetTimeCommandRequest>({0, 0x14}));
    sender.Send(MessageFrom<SetTimeCommandRequest>({90, 0xc8220}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Settle();
    CHECK(home.weather.empty());
    CHECK(home.advances == 0);
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());
}

TEST_CASE_METHOD(ClockGames, "Calendar, regional weather and commands come from the host",
                 "[time][world][weather][join][req:features/tools:R6][req:general/same-on-every-game:R4]")
{
    CHECK(away.local.calendar == home.local.calendar);
    CHECK(away.held == 101);
    last.local.sky.region = 22;
    home.regions[22] = 303;
    JoinThird();
    CHECK(last.held == 303);
    CHECK(away.held == 101);
    home.regions[22] = 404;
    away.local.sky = {11, 555};
    Settle();
    CHECK(last.held == 404);
    CHECK(away.local.sky.shown == 101);
    home.local.sky = {11, 202, 202};
    Settle();
    CHECK(last.held == 202);
    CHECK(away.held == 202);
    home.local.sky = {0, 0xa6858, 0xa6858};
    Settle();
    CHECK(last.held == 202);
    home.local.sky = {11, 101};
    Settle();
    CHECK(last.held == 404);
    CHECK(guest.Tools().Submit("/weather storm").action == ChatAction::Ignore);
    CHECK(guest.Tools().Submit("/settime 1 30").action == ChatAction::Ignore);
    Settle();
    CHECK(last.held == 0xc8220);
    CHECK(away.held == last.held);
    CHECK(home.local.calendar == TimeModel{20, 1.5f, 202, 0, 1, 84});
    CHECK(away.local.calendar == home.local.calendar);
    CHECK(last.local.calendar == home.local.calendar);
    CHECK(guest.Tools().Submit("/settime 24 00").action == ChatAction::Ignore);
    CHECK(guest.Tools().Submit("/weather 14").action == ChatAction::Ignore);
    Settle();
    CHECK(home.advances == 1);
    CHECK(away.advances == 0);
    CHECK(guest.ReleaseWorld());
    CHECK(away.held == 0);
}

TEST_CASE_METHOD(ClockGames, "Walking between regions fades once per change and leaving releases the sky",
                 "[world][time][weather][req:general/same-on-every-game:R5][req:general/same-on-every-game:E1]")
{
    REQUIRE(away.fades == std::vector<uint32_t>{101});
    home.local.sky.shown = 202;
    home.regions[22] = 303;
    Settle();
    away.local.sky.region = 22;
    Settle(120);
    CHECK(away.fades == std::vector<uint32_t>{101, 202, 303});
    home.local.sky = {}; // An interior without a sky does not release the override.
    Settle();
    CHECK(away.held == 303);
    home.local.sky = {11, 404, 404};
    Settle();
    home.local.sky = {11, 202};
    Settle();
    CHECK(away.fades == std::vector<uint32_t>{101, 202, 303, 404, 303});
    home.regions[22] = 0; // 16448 found no eligible weather.
    Settle();
    CHECK(away.held == 202);
    away.local.sky.region = 11;
    Settle();
    CHECK(away.fades.size() == 6);
    away.local.sky.overrideWeather = 0;
    away.local.sky.shown = 505;
    Settle();
    CHECK(away.fades.size() == 7);
    CHECK(away.local.sky.shown == 202);
    CHECK(home.fades.empty());
    REQUIRE(guest.ReleaseWorld());
    CHECK(away.held == 0);
    CHECK(away.local.sky.overrideWeather == 0);
}

TEST_CASE_METHOD(ClockGames, "A returning guest takes the newer date and the remaining slowdown",
                 "[world][time][join][req:general/arriving-later:R1][req:features/time:R3]")
{
    home.local.calendar = TimeModel{20, 11, 201, 8, 17, 230};
    Settle();
    CHECK(away.local.calendar == home.local.calendar);
    home.Advance(20);
    Settle();
    REQUIRE(away.local.calendar == TimeModel{20, 7, 201, 8, 18, 231});
    host.Leave(ben);
    guests.erase(ben);
    REQUIRE(guest.ReleaseWorld());
    const bool sameHour = GENERATE(false, true);
    home.Advance(sameHour ? 24.f : 21.f);
    home.local.sky = {11, 202};
    home.local.rate = .25f;
    Settle();
    CHECK(away.local.calendar == TimeModel{20, 7, 201, 8, 18, 231});
    CHECK(away.held == 0);
    CHECK(away.local.sky.shown == 101);
    // The connection has a fresh seat, the player brings the same character.
    Game back{world, cy, ana, thirdPlayer, {.inventory = b, .time = &away}};
    REQUIRE(host.Join(cy, {thirdPlayer}, {}, static_cast<CharacterId>(second.actor)));
    guests.emplace(cy, &back);
    Settle();
    CHECK(away.local.calendar == TimeModel{20, sameHour ? 7.f : 4.f, 201, 8, 19, 232});
    CHECK(away.held == 202);
    CHECK(away.local.sky.shown == 202);
    CHECK(away.limit == .25f);
    home.local.rate = 1;
    Settle();
    CHECK(away.limit == 1);
}

TEST_CASE_METHOD(ClockGames, "Every clock is back at its own rate when another player's slowdown ends",
                 "[time][world][shared][req:features/time:R3]")
{
    // The second is what the adapter once read from a wrong address. No game may run at it.
    last.requested = GENERATE(1.f, 20.263519f);
    JoinThird();
    auto& slowed = GENERATE(false, true) ? home : away;
    slowed.Ask(.8f);
    Settle();
    for (const auto* clock : {&home, &away, &last})
        CHECK(clock->rate == .8f);
    slowed.Ask(1);
    Settle();
    for (const auto* clock : {&home, &away, &last})
        CHECK(clock->rate == 1);
}

TEST_CASE_METHOD(ClockGames, "A load after the party's deaths leaves no game in slow motion",
                 "[time][world][load][shared][req:features/time:R3]")
{
    REQUIRE(writer.Write(host.SavePoint()));
    Settle();
    REQUIRE(ReadRecords(writer.saved));
    for (auto* clock : {&home, &away})
        clock->Ask(.8f); // 50714, the death camera
    Settle();
    REQUIRE(home.limit == .8f);
    REQUIRE(away.limit == .8f);
    for (auto* clock : {&home, &away})
        clock->loadAsks = 1.f; // 44300, as the load reverts Skyrim's globals

    writer.Resume(host, rewindWorld, writer.saved);
    while (!home.releases || !home.enabled)
        Settle(1);
    // The guest loads later: its old world is still slow when the host's new one starts.
    REQUIRE(away.releases == 0);
    CHECK(away.rate == .8f);
    Settle(32);
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(away.releases == 1);
    for (const auto* clock : {&home, &away})
    {
        CHECK(clock->local.rate == 1);
        CHECK(clock->limit == 1);
        CHECK(clock->rate == 1);
        CHECK(clock->requested == 1);
    }
}

TEST_CASE_METHOD(ClockGames, "Starting slow motion leaves the elapsed hour intact",
                 "[time][world][shared][req:features/time:R3]")
{
    home.local.calendar = TimeModel{60, 1, 201, 8, 17, 230};
    Settle();
    now += 60000;
    home.local.calendar->Time = 2;
    Settle();
    REQUIRE(away.local.calendar->Time == 2);
    away.local.rate = .25f;
    guest.UpdateAt(now);
    guest.BetweenFrames();
    CHECK(away.local.calendar->Time == 2);
    guest.UpdateAt(now + 60000);
    guest.BetweenFrames();
    CHECK(away.local.calendar->Time == 2.25f);
}

TEST_CASE_METHOD(ClockGames, "A predictable clock is sent again only after ten seconds",
                 "[time][world][req:general/same-on-every-game:R4]")
{
    home.local.calendar->TimeScale = 600;
    home.local.calendar->Time = 1;
    Settle();
    now += 6000;
    home.local.calendar->Time = 2;
    host.UpdateAt(now);
    host.BetweenFrames();
    CHECK(host.Outgoing().empty());
    guest.UpdateAt(now);
    guest.BetweenFrames();
    CHECK(away.local.calendar == home.local.calendar);

    home.local.calendar->TimeScale = 60;
    // Projection stops at midnight until the host supplies the new date.
    home.local.calendar->Time = 23.5f;
    Settle();
    now += 60000;
    guest.UpdateAt(now);
    guest.BetweenFrames();
    CHECK(away.local.calendar == TimeModel{60, 24, 201, 11, 31, 83});
    home.Advance(1);
    Settle();
    CHECK(away.local.calendar == TimeModel{60, .5f, 202, 0, 1, 84});
    CHECK(away.local.calendar == home.local.calendar);
}

TEST_CASE_METHOD(ClockGames, "A guest that read the hour late, frozen while it loaded, catches up",
                 "[time][world][join][req:general/same-on-every-game:R4]")
{
    home.local.calendar = TimeModel{600, 1, 201, 8, 17, 230};
    host.UpdateAt(now);
    Send(host, ana);
    host.BetweenFrames();
    now += 6000;
    home.local.calendar->Time = 2;
    Settle();
    REQUIRE(away.local.calendar->Time == 1);
    now += 6000;
    home.local.calendar->Time = 3;
    Settle();
    CHECK(away.local.calendar == home.local.calendar);
}

TEST_CASE_METHOD(ClockGames, "The slowest other clock follows arrivals, releases and departures",
                 "[time][shared][req:features/time:R3]")
{
    const auto clocks = [&](float aHost, float aGuest, float aExpected) {
        home.local.rate = aHost;
        away.local.rate = aGuest;
        Settle();
        CHECK(ClockRate(home.local.rate, home.limit) == aExpected);
        CHECK(ClockRate(away.local.rate, away.limit) == aExpected);
    };
    clocks(1, .25f, .25f);
    clocks(1, 1, 1);
    clocks(.5f, 1, .5f);
    clocks(1, 1, 1);
    clocks(.5f, 1, .5f);
    clocks(.5f, .25f, .25f);
    CHECK(home.limit == .25f);
    CHECK(away.limit == .5f);
    JoinThird();
    CHECK(last.limit == .25f);
    last.local.rate = .1f;
    Settle();
    CHECK(home.limit == .1f);
    CHECK(away.limit == .1f);
    host.Leave(cy);
    guests.erase(cy);
    Settle();
    CHECK(home.limit == .25f);
    CHECK(away.limit == .5f);
    clocks(.5f, 1, .5f);
    CHECK(home.limit == 1);
    CHECK(away.limit == .5f);
    clocks(1, 1, 1);
    CHECK(away.limit == 1);
}

TEST_CASE_METHOD(ClockGames, "Only the native host countdown runs the world and everyone gets the chosen rest",
                 "[time][world][wait][party-rest][req:features/time:R1][req:general/once:R1]")
{
    JoinThird();
    REQUIRE(home.local.calendar == TimeModel{20, 22.5f, 201, 11, 31, 83});
    const auto steps = GENERATE(std::vector<uint32_t>(12, 900), std::vector<uint32_t>(6, 1800),
                                std::vector<uint32_t>({900, 600, 3900, 5400}));
    bool sleeping{};
    SECTION("Guest's bed")
    {
        sleeping = true;
        guest.Time().Choose({3, true});
    }
    SECTION("Host's bed")
    {
        sleeping = true;
        host.Time().Choose({3, true});
    }
    SECTION("Host's wait")
    {
        host.Time().Choose({3});
    }
    SECTION("Guest's wait")
    {
        guest.Time().Choose({3});
    }
    Settle();
    REQUIRE(home.driver);
    for (const auto* game : {&home, &away, &last})
    {
        CHECK(game->sleeping == sleeping);
        CHECK(game->starts == 1);
        CHECK(game->remaining == 10800);
    }
    uint32_t left = 10800;
    for (const auto seconds : steps)
    {
        REQUIRE(home.open);
        REQUIRE(away.open);
        REQUIRE(last.open);
        home.Step(seconds);
        Settle();
        left -= seconds;
        CHECK(home.remaining == left);
        CHECK(away.remaining == home.remaining);
        CHECK(last.remaining == home.remaining);
        CHECK(away.local.calendar == home.local.calendar);
        CHECK(last.local.calendar == home.local.calendar);
    }
    CHECK(home.local.calendar == TimeModel{20, 1.5f, 202, 0, 1, 84});
    CHECK(home.advances == static_cast<int>(steps.size()));
    CHECK(away.advances == 0);
    CHECK(last.advances == 0);
    for (const auto* game : {&home, &away, &last})
    {
        CHECK(game->elapsed == 10800);
        CHECK(game->stops == 1);
        CHECK(game->interrupted == 0);
    }
}

TEST_CASE_METHOD(ClockGames, "The fourth movie releases all four players and leaving restores solo wait",
                 "[time][wait][party-rest][req:features/time:R1][req:party/who-the-player-is:R1]")
{
    JoinThird();
    constexpr PlayerId id{77};
    constexpr ActorLife body{SubjectId{0x400000002}, LifeId{80}};
    FakeInventory bag;
    FakeTime fourth;
    fourth.ready = false;
    Game game{world, id, ana, body, {.inventory = bag, .time = &fourth}};
    guests.emplace(id, &game);
    REQUIRE(host.Join(id, {body}));
    Settle();
    guest.Time().Choose({1, true});
    Settle();
    now += 1900;
    Settle();
    for (const auto* menu : {&home, &away, &last, &fourth})
    {
        CHECK(menu->open);
        CHECK(menu->starts == 0);
        CHECK(menu->elapsed == 0);
    }
    fourth.ready = true;
    Settle();
    REQUIRE(home.driver);
    for (int i = 0; i < 4; ++i)
    {
        home.Step(900);
        Settle();
    }
    for (const auto* menu : {&home, &away, &last, &fourth})
    {
        CHECK(menu->sleeping);
        CHECK(menu->starts == 1);
        CHECK(menu->elapsed == 3600);
        CHECK(menu->stops == 1);
        CHECK_FALSE(menu->open);
        CHECK(menu->local.calendar == home.local.calendar);
    }
    CHECK(fourth.followedHours == std::vector<float>{22.75f, 23, 23.25f, 23.5f});
    host.Leave(id);
    guests.erase(id);
    REQUIRE(game.ReleaseWorld());
    CHECK(fourth.releases == 1);
    CHECK_FALSE(fourth.enabled);
}

TEST_CASE_METHOD(ClockGames, "Only a host step can move the clock of an open wait",
                 "[time][world][wait][req:features/time:R1]")
{
    home.local.calendar->TimeScale = 1000000.f;
    host.Time().Choose({3});
    Settle();
    REQUIRE(home.driver);
    REQUIRE(away.open);
    for (unsigned i = 0; i < 200; ++i)
    {
        away.local.calendar->Time += .5f;
        guest.UpdateAt(now += 16);
        guest.BetweenFrames();
        REQUIRE(away.local.calendar == home.local.calendar);
    }
    CHECK(away.followedHours.empty());
    CHECK(away.remaining == 10800);
    away.local.calendar->Time = 1;
    home.Step(1800);
    Settle();
    CHECK(away.followedHours == std::vector<float>{23});
    CHECK(away.remaining == 9000);
}

TEST_CASE_METHOD(ClockGames, "A slow guest plays every countdown step before the next calendar change",
                 "[time][wait][world][req:features/time:E1][req:general/once:R1]")
{
    host.Time().Choose({3});
    Settle();
    REQUIRE(home.driver);
    const auto tick = [&] {
        home.Step(900);
        host.UpdateAt(now += 16);
        host.BetweenFrames();
    };
    for (int i = 0; i < 4; ++i)
        tick();
    Send(host, ana);
    guest.UpdateAt(now);
    CHECK(away.elapsed == 0);
    guest.BetweenFrames();
    CHECK(away.followedHours == std::vector<float>{22.75f, 23, 23.25f, 23.5f});
    CHECK(away.remaining == 7200);
    CHECK(home.remaining == away.remaining);
    CHECK(away.open);
    CHECK(home.open);
    CHECK(away.local.calendar == home.local.calendar);

    for (int i = 0; i < 8; ++i)
        tick();
    home.Advance(24);
    host.UpdateAt(now += 16);
    host.BetweenFrames();
    Send(host, ana);
    guest.UpdateAt(now);
    guest.BetweenFrames();
    CHECK(away.followedHours == std::vector<float>{22.75f, 23, 23.25f, 23.5f, 23.75f, 24, .25f, .5f, .75f, 1, 1.25f, 1.5f});
    CHECK(away.elapsed == 10800);
    CHECK(away.stops == 1);
    CHECK_FALSE(away.open);
    CHECK(away.local.calendar == TimeModel{20, 1.5f, 202, 0, 2, 85});
    CHECK(away.local.calendar == home.local.calendar);
}

TEST_CASE_METHOD(ClockGames, "A rest refreshes the attached door even if fast-forward erased its local change",
                 "[time][wait][world][req:features/time:E1][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t door = 0x1a002;
    auto& source = originals.Put(door, ObjectKind::Door);
    auto& copy = replicas.Put(door, ObjectKind::Door);
    source.state.lock = copy.state.lock = {true, 25};
    source.recorded = copy.recorded = ObjectLocked;
    originals.attached = replicas.attached = {door};
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    copy.state.lock = {};
    copy.recorded = 0;
    replicas.attached.clear(); // The post-rest list no longer includes the cleared entry.
    SECTION("Completion")
    {
        home.Step(3600);
    }
    SECTION("Cancellation")
    {
        guest.Time().Cancel();
    }
    Settle();
    CHECK_FALSE(away.open);
    CHECK(copy.state.lock == ObjectLock{true, 25});
    CHECK(copy.recorded == ObjectLocked);
    CHECK(originals.edits == 0);
    CHECK(replicas.activations.empty());
    const auto inspections = replicas.inspections;
    Settle(30);
    CHECK(replicas.inspections == inspections);
}

TEST_CASE_METHOD(ClockGames, "A missing reference can repair the guest's record only for the same rest",
                 "[time][wait][world][arrival][req:features/time:E1][req:general/once:R3]")
{
    constexpr uint32_t stone = 0x1a002;
    auto& copy = replicas.Put(stone, ObjectKind::Other);
    copy.state.scale = 135;
    copy.recorded = ObjectScale;
    replicas.attached = {stone};
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    guest.Time().Cancel();
    Settle();
    REQUIRE_FALSE(away.open);
    REQUIRE(originals.inspections > 0);
    REQUIRE(copy.state.scale == 135);

    SECTION("The host finds the reference after cancellation")
    {
        originals.Put(stone, ObjectKind::Other);
        host.Objects().Appeared(stone);
        Settle();
        CHECK(copy.state.scale == 100);
        CHECK(copy.recorded == 0);
        CHECK(replicas.recordWrites == 1);
    }
    SECTION("Another wait has begun")
    {
        host.Time().Choose({2});
        Settle();
        REQUIRE(away.open);
        const auto reads = originals.inspections;
        originals.Put(stone, ObjectKind::Other);
        host.Objects().Appeared(stone);
        Settle();
        CHECK(originals.inspections == reads);
        CHECK(copy.state.scale == 135);
        CHECK(replicas.recordWrites == 0);
    }
}

TEST_CASE_METHOD(ClockGames, "A rest repairs only its settled records and yields to a newer edit",
                 "[time][wait][world][req:features/time:E1][req:general/once:R3]")
{
    constexpr uint32_t stone = 0x1a002;
    auto& source = originals.Put(stone, ObjectKind::Other);
    auto& copy = replicas.Put(stone, ObjectKind::Other);
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    replicas.attached = {stone};
    copy.state.pose.position[0] = 120;
    copy.recorded = ObjectMove | ObjectHealth;
    replicas.deferMove = true;
    guest.Time().Cancel();
    Settle();
    REQUIRE_FALSE(away.open);
    REQUIRE(replicas.queuedPose);
    CHECK(replicas.recordWrites == 0);
    CHECK(copy.recorded == (ObjectMove | ObjectHealth));

    SECTION("The next frame after native placement confirms the host's rows")
    {
        copy.state.pose = *replicas.queuedPose;
        Settle();
        CHECK(copy.recorded == ObjectHealth);
        CHECK(replicas.recordWrites == 1);
        Settle();
        CHECK(replicas.recordWrites == 1);
    }
    SECTION("The ordinary edit has priority over the delayed snapshot")
    {
        source.state.scale = 114;
        host.Objects().Inputs()->Changed(stone, ObjectScale);
        Settle();
        REQUIRE(copy.state.scale == 114);
        copy.state.pose = *replicas.queuedPose;
        Settle();
        CHECK(replicas.recordWrites == 0);
    }
    SECTION("The next wait cancels outstanding record work")
    {
        host.Time().Choose({2});
        Settle();
        REQUIRE(away.open);
        copy.state.pose = *replicas.queuedPose;
        Settle();
        CHECK(replicas.recordWrites == 0);
    }
    SECTION("A retired world cannot finish old placement")
    {
        REQUIRE(guest.ReleaseWorld());
        copy.state.pose = *replicas.queuedPose;
        guest.BetweenFrames();
        CHECK(replicas.recordWrites == 0);
    }
}

TEST_CASE_METHOD(ClockGames, "A rest reads the current contents of the same created chest after its birth",
                 "[wait][world][created][req:general/same-on-every-game:R4]")
{
    constexpr uint32_t chest = 0xff010123;
    const auto local = replicas.next;
    const auto& made = originals.Put(chest, ObjectKind::Chest);
    chests.objects[chest] = {made.address.handle, {}, {{goldStack, 50}}};
    localChests.objects[local] = {local + 12};
    originals.attached = {chest};
    host.Objects().Inputs()->Created(made.address);
    Settle();
    REQUIRE(replicas.births == std::vector{local});
    REQUIRE(localChests.objects.at(local).items.at(goldStack) == 50);
    replicas.attached = {local};
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    chests.objects.at(chest).items[goldStack] = 42;
    localChests.objects.at(local).items.clear();
    chests.reading = true;
    home.Step(3600);
    Settle();
    CHECK(localChests.objects.at(local).items.empty());
    chests.reading = false;
    Settle();
    CHECK(localChests.objects.at(local).items == Bag{{goldStack, 42}});
    CHECK(replicas.births == std::vector{local});
    CHECK(chests.writes == 0);
}

TEST_CASE_METHOD(ClockGames, "Rest replies name the requested reference and completed rest exactly once",
                 "[wait][world][req:general/once:R3][req:features/time:E1]")
{
    constexpr uint32_t stone = 0x1a002;
    originals.Put(stone, ObjectKind::Other);
    auto& copy = replicas.Put(stone, ObjectKind::Other);
    const auto& neighbor = replicas.Put(stone + 1, ObjectKind::Other);
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    copy.recorded = ObjectScale;
    copy.state.scale = 155;
    replicas.attached = {stone};
    home.Step(3600);
    std::optional<ObjectReport> reply;
    for (int i = 0; i < 8 && !reply; ++i)
    {
        Send(guest, ben);
        host.UpdateAt(now);
        host.BetweenFrames();
        for (auto& packet : host.Outgoing())
        {
            Wire::Buffer::Reader in(packet.bytes);
            WorldId stamp{};
            Wire::Read(in, stamp);
            const auto notice = NotifyMessageFactory{}.Extract(in);
            REQUIRE(notice);
            if (const auto* state = MessageAs<NotifyObjectState>(*notice); state && state->rest != ActionId{})
                reply = *state;
            else
                guest.Bind(ana).Receive(std::move(packet.bytes));
        }
        guest.UpdateAt(now);
        guest.BetweenFrames();
    }
    REQUIRE(reply);
    REQUIRE(reply->id == ObjectId{stone});
    const auto deliver = [&](const ObjectReport& report) {
        Session wire(world, ana, ana);
        REQUIRE(wire.Admit(ana));
        REQUIRE(wire.Admit(ben));
        HostOutput(wire).SendTo(ben, MessageFrom<NotifyObjectState>(report));
        for (auto& packet : wire.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.UpdateAt(now);
        guest.BetweenFrames();
    };
    auto wrong = *reply;
    wrong.rest = ActionId{static_cast<uint64_t>(wrong.rest) + 1};
    deliver(wrong);
    wrong = *reply;
    wrong.id = ObjectId{stone + 1};
    wrong.state.scale = 200;
    deliver(wrong);
    CHECK(neighbor.state.scale == 100);
    CHECK(copy.state.scale == 155);
    deliver(*reply);
    Settle();
    REQUIRE(copy.state.scale == 100);
    REQUIRE(copy.recorded == 0);
    reply->state.scale = 222;
    deliver(*reply);
    CHECK(copy.state.scale == 100);
    CHECK(replicas.recordWrites == 1);
}

TEST_CASE_METHOD(ClockGames, "An absent row cannot hold up the rest of a large attached cell",
                 "[wait][world][req:features/time:E1][req:general/same-on-every-game:R2]")
{
    host.Time().Choose({1});
    Settle();
    REQUIRE(home.driver);
    for (uint32_t i = 0; i < 2050; ++i)
    {
        const auto form = 0x10000 + i;
        if (i)
            originals.Put(form, ObjectKind::Other);
        auto& copy = replicas.Put(form, ObjectKind::Other);
        copy.recorded = ObjectScale;
        copy.state.scale = 200;
        replicas.attached.push_back(form);
    }
    home.Step(3600);
    Settle();
    CHECK_FALSE(away.open);
    CHECK(replicas.recordWrites == 2049);
    CHECK(replicas.At(0x10000).state.scale == 200);
    for (uint32_t i = 1; i < 2050; ++i)
    {
        REQUIRE(replicas.At(0x10000 + i).state.scale == 100);
        REQUIRE(replicas.At(0x10000 + i).recorded == 0);
    }
}

TEST_CASE_METHOD(ClockGames, "A blocked follower cannot veto sleep, and cancelling retains the final partial step",
                 "[time][wait][party-rest][req:features/time:R1]")
{
    JoinThird();
    last.ready = false;
    host.SetPlayer(cy, {thirdPlayer, false});
    guest.Time().Choose({1, true});
    Settle();
    CHECK(home.starts == 0);
    now += 2001;
    Settle();
    REQUIRE(home.driver);
    REQUIRE(last.sleeping);
    home.Step(900);
    Settle();
    third.Time().Cancel();
    home.Step(300);
    Settle();
    for (const auto* game : {&home, &away, &last})
    {
        CHECK(game->elapsed == 1200);
        CHECK(game->interrupted == 1);
        CHECK_FALSE(game->open);
    }
    CHECK(away.local.calendar == home.local.calendar);
    CHECK(last.local.calendar == home.local.calendar);
}

TEST_CASE_METHOD(ClockGames, "Either player's wait holds for the other player's menu",
                 "[time][wait][req:general/own-game-first:R5][req:features/time:R1]")
{
    const bool hostStarts = GENERATE(false, true);
    auto& follower = hostStarts ? away : home;
    follower.ready = false;
    (hostStarts ? host.Time() : guest.Time()).Choose({2});
    Settle();
    now += 1900;
    Settle();
    for (const auto* menu : {&home, &away})
    {
        CHECK(menu->open);
        CHECK(menu->starts == 0);
        CHECK(menu->elapsed == 0);
    }
    follower.ready = true;
    Settle();
    REQUIRE(home.driver);
    CHECK_FALSE(home.manual);
    for (const auto* menu : {&home, &away})
    {
        CHECK(menu->starts == 1);
        CHECK(menu->remaining == 7200);
    }
}

TEST_CASE_METHOD(ClockGames, "Rest admission follows combat and authenticated request order",
                 "[time][wait][rest-refusal][req:features/time:R1][req:party/the-partys:R7]"
                 "[req:general/own-game-first:R2][req:features/tools:R2]")
{
    static_cast<void>(host.Tools().DrainChat());
    static_cast<void>(guest.Tools().DrainChat());
    SECTION("The host cannot start while the guest fights")
    {
        away.local.combat = true;
        Settle();
        host.Time().Choose({3});
    }
    SECTION("Combat beginning while the menus open stops a guest's sleep")
    {
        guest.Time().Choose({1, true});
        home.local.combat = true;
    }
    SECTION("Cancel before hearing back withdraws this choice")
    {
        guest.Time().Choose({1, true});
        guest.Time().Cancel();
        Settle();
        CHECK(host.Tools().DrainChat().empty());
        CHECK(guest.Tools().DrainChat().empty());
    }
    SECTION("A guest already in the inbox beats the host, and the losing choice still follows")
    {
        guest.Time().Choose({1, true});
        Send(guest, ben);
        home.open = true; // The host's personal slider already exists when the guest wins.
        host.Time().Choose({3});
        Settle();
        CHECK(home.stops == 0);
        REQUIRE(home.driver);
        CHECK(home.sleeping);
        CHECK(home.remaining == 3600);
        CHECK(away.remaining == 3600);
        const auto lines = host.Tools().DrainChat();
        REQUIRE(lines.size() == 1);
        CHECK(lines.front().system);
        CHECK(lines.front().text.find("already") != std::string::npos);
        CHECK(guest.Tools().DrainChat().empty());
        return;
    }
    Settle();
    CHECK(home.starts == 0);
    CHECK(away.starts == 0);
    home.local.combat = away.local.combat = false;
    Settle();
    host.Time().Choose({2});
    Settle();
    CHECK(home.driver);
    CHECK(away.remaining == 7200);
}

TEST_CASE_METHOD(ClockGames, "A guest sleeps even when the host cannot show the menu",
                 "[time][wait][party-rest][req:features/time:R1]")
{
    home.hideQueued = GENERATE(false, true);
    home.ready = home.hideQueued; // Either no movie in dialogue, or a hide after readiness.
    guest.Time().Choose({2, true});
    Settle();
    if (!home.ready)
        now += 15001; // Even a long frame during opening cannot turn a missed movie into a veto.
    Settle();
    REQUIRE(home.manual);
    REQUIRE(home.sleeping);
    REQUIRE(away.sleeping);
    CHECK(home.advances == 0);
    now += 1000;
    Settle();
    CHECK(home.advances == 4);
    CHECK(away.elapsed == 3600);
    CHECK(away.followedHours == std::vector<float>{22.75f, 23.f, 23.25f, 23.5f});
    CHECK(away.local.calendar == home.local.calendar);
    now += 1000;
    SECTION("Completion")
    {
        Settle();
        CHECK(home.advances == 8);
        CHECK(away.elapsed == 7200);
        CHECK(away.followedHours == std::vector<float>{22.75f, 23.f, 23.25f, 23.5f, 23.75f, 24.f, .25f, .5f});
        CHECK(away.local.calendar == home.local.calendar);
        CHECK(away.interrupted == 0);
    }
    SECTION("Guest cancels on the next tick")
    {
        guest.Time().Cancel();
        Settle();
        CHECK(home.advances == 4);
        CHECK(away.elapsed == 3600);
        CHECK(home.interrupted == 1);
        CHECK(away.interrupted == 1);
    }
    CHECK_FALSE(home.open);
    CHECK_FALSE(away.open);
}

TEST_CASE_METHOD(ClockGames, "Membership changes and stalled native menus release shared rest",
                 "[time][wait][join][req:features/time:R1]")
{
    host.Time().Choose({1, true});
    Settle();
    REQUIRE(home.driver);
    SECTION("Join")
    {
        JoinThird();
        CHECK(last.starts == 0);
        CHECK_FALSE(away.open);
    }
    SECTION("Leave")
    {
        host.Leave(ben);
        guests.erase(ben);
        REQUIRE(guest.ReleaseWorld());
        Settle();
        CHECK_FALSE(away.open);
    }
    SECTION("The native driver stops ticking")
    {
        now += 15001;
        Settle();
        CHECK_FALSE(away.open);
    }
    CHECK_FALSE(home.open);
    CHECK(home.interrupted == 1);
}

TEST_CASE_METHOD(ClockGames, "A host load retires the old countdown on both games",
                 "[time][wait][load][req:features/time:R1]")
{
    Settle();
    REQUIRE(writer.Write(host.SavePoint()));
    Settle();
    REQUIRE(ReadRecords(writer.saved));
    guest.Time().Choose({2, true});
    Settle();
    REQUIRE(home.driver);
    writer.Resume(host, rewindWorld, writer.saved);
    Settle(32);
    CHECK(host.World() == rewindWorld);
    CHECK(guest.World() == rewindWorld);
    CHECK_FALSE(home.open);
    CHECK_FALSE(away.open);
    CHECK(home.starts == 1);
    CHECK(away.starts == 1);
}

TEST_CASE_METHOD(ClockGames, "Callbacks from a travelling or departing player cannot open a wait",
                 "[time][wait][session][req:features/time:R1]")
{
    GameInput input;
    input.rest.Post(RestChoice{1, true});
    input.Deliver(guest, true);
    input.playing = true;
    input.rest.Post(RestChoice{2, true});
    input.replaced = true;
    input.Deliver(guest, true);
    Settle();
    CHECK(home.starts == 0);
    CHECK(away.starts == 0);
    GameInput installed;
    installed.playing = true;
    installed.rest.Post(RestChoice{3});
    installed.Deliver(guest, true);
    Settle();
    CHECK(home.remaining == 10800);
    installed.rest.Post(std::nullopt);
    installed.Deliver(guest, true);
    Settle();
    CHECK_FALSE(home.open);
}

TEST_CASE_METHOD(ClockGames, "A live menu closes when its target dies, goes away or is left behind",
                 "[time][menus][req:features/time:R2]")
{
    auto& chest = away.targets[ItemWindow::Container];
    auto& seller = home.targets[ItemWindow::Barter];
    chest = {7, false, false, 123};
    seller = {8, false, false, 45};
    Settle();
    REQUIRE(away.targets.size() == 1);
    REQUIRE(home.targets.size() == 1);
    seller.dead = true;
    SECTION("Disabled")
    {
        chest.gone = true;
    }
    SECTION("Moved")
    {
        chest.distance = 440;
    }
    Settle();
    CHECK(away.targets.empty());
    CHECK(home.targets.empty());
}
