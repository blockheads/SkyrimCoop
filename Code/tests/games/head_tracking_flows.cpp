#include <fake/FightGames.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t kSpeaker = 0x253;
constexpr ActorLife kNpc{SubjectId{kSpeaker}, LifeId{1}};

void Speaker(FightGames& aGames)
{
    aGames.home.actors.population = std::vector{NpcObservation{kSpeaker, 71, Dressed(kNpc)}};
    aGames.Frames();
}
} // namespace

TEST_CASE_METHOD(FightGames, "An idle NPC looks at the nearest detected player on its next glance",
                 "[stealth][headtrack][req:features/head-tracking:R1][req:features/head-tracking:R2]")
{
    auto& read = home.tracking.sources[kNpc.actor];
    read.canPick = true;
    read.distant = true;
    home.tracking.candidates = {{first, 200.f, true}, {second, 20.f, false}};
    Speaker(*this);
    REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == first);
    home.tracking.candidates.back().eligible = true;
    Frames(4);
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == first);
    Frames(30);
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == second);
    read.distant = false;
    read.slots[0] = Gaze{first};
    for (int frame = 0; frame < 30; ++frame)
    {
        home.tracking.Process(kNpc, true);
        Frames(1);
    }
    REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == first);
    home.tracking.Process(kNpc, false);
    Frames();
    CHECK_FALSE(read.slots[0]);
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    read.slots[0] = Gaze{second};
    home.tracking.Process(kNpc, false);
    Frames();
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    CHECK_FALSE(read.slots[0]);
}

TEST_CASE_METHOD(FightGames, "A speaker's copy follows its conversation, scene turns and a placed marker",
                 "[dialogue][ai][headtrack][req:features/head-tracking:R3][req:features/head-tracking:R4]"
                 "[req:general/same-on-every-game:R4]")
{
    guest.actors.player = Dressed(second);
    guest.tracking.sources[second.actor].slots[4] = Gaze{kNpc};
    auto& seen = home.tracking.sources[kNpc.actor];
    seen.slots[0] = Gaze{first};
    seen.slots[2] = Gaze{.marker = 0x548};
    seen.slots[4] = Gaze{second};
    Speaker(*this);
    CHECK(home.tracking.shown.at(second.actor).gaze.target == kNpc);
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze == Gaze{.target = second, .slot = 4});
    seen.slots[4].reset();
    Frames();
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze == Gaze{.marker = 0x548, .slot = 2});
    seen.choseDefault = true;
    Frames();
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == first);
    JoinThird();
    CHECK(other.tracking.shown.at(kNpc.actor).gaze.target == first);
    CHECK(other.tracking.shown.at(second.actor).gaze.target == kNpc);
    seen = {};
    Frames();
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    CHECK_FALSE(other.tracking.shown.contains(kNpc.actor));
}

TEST_CASE_METHOD(FightGames, "A player copy keeps its owner's look without detecting the player it looks at",
                 "[stealth][copies][headtrack][req:features/head-tracking:R5]")
{
    guest.actors.player = Dressed(second);
    auto& owner = guest.tracking.sources[second.actor];
    owner.firstPerson = true;
    owner.canPick = true;
    guest.tracking.ambient.target = first;
    Frames(10);
    CHECK(home.tracking.shown.at(second.actor).gaze.target == first);
    CHECK(guest.tracking.picks == 1);
    const bool copy = home.actors.created.at(second.actor) == CopyKind::Player;
    const auto hidden = StealthCallbacks::HidePass(copy, true, true, true);
    CHECK(StealthCallbacks::Pass(hidden, {50, true, true, 1}).level == EyeReading::kUnseen);
    CHECK_FALSE(TrackingCallbacks::AskDetection(copy));
    for (int frame = 0; frame < 210; ++frame)
    {
        Frames(1);
        REQUIRE(home.tracking.shown.at(second.actor).gaze.target == first);
    }
    guest.tracking.ambient = {};
    Frames(30);
    CHECK(home.tracking.shown.at(second.actor).gaze.aiming);
    owner.slots[3] = Gaze{guard};
    Frames();
    CHECK(home.tracking.shown.at(second.actor).gaze == Gaze{.target = guard, .slot = 3});
    owner = {};
    Frames();
    CHECK_FALSE(home.tracking.shown.contains(second.actor));
}

TEST_CASE_METHOD(FightGames, "A late target wakes a retained look and a later life cannot inherit it",
                 "[ai][headtrack][req:general/arriving-later:R1][req:general/arriving-later:R2]")
{
    home.tracking.sources[kNpc.actor].slots[2] = Gaze{third};
    Speaker(*this);
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    SECTION("A newer look cancels the wait for the original target")
    {
        home.tracking.sources[kNpc.actor].slots[2] = Gaze{second};
        Frames();
        REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == second);
        JoinThird();
        CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == second);
        CHECK(other.tracking.shown.at(kNpc.actor).gaze.target == second);
    }
    SECTION("The current target arrives and is then replaced")
    {
        JoinThird();
        REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == third);
        host.SetPlayer(cy, {{third.actor, LifeId{2}}});
        other.game.Actors().Report(Dressed({third.actor, LifeId{2}}));
        Frames(12);
        CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    }
}

TEST_CASE_METHOD(FightGames, "A speaker looks at the newly registered copy of a created listener",
                 "[ai][headtrack][req:features/head-tracking:R3]")
{
    constexpr uint32_t form = 0xff008100;
    const ActorLife listener{NpcSubject(form), LifeId{1}};
    Speaker(*this);
    home.tracking.sources[kNpc.actor].slots[4] = Gaze{listener};
    home.actors.population->push_back({form, 88, Dressed({})});
    Frames(24);
    const auto& binding = guest.actors.actors.at(listener.actor).key;
    CHECK(binding.form != form);
    REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == binding.body);
    CHECK(binding.body == listener);
}

TEST_CASE_METHOD(FightGames, "Only the winning live slot turns a copy's head",
                 "[copies][desync-checks][headtrack][req:features/head-tracking:R3][req:features/head-tracking:E2]")
{
    auto& seen = home.tracking.sources[kNpc.actor];
    seen.slots[1] = Gaze{second};
    Speaker(*this);
    REQUIRE(guest.tracking.shown.at(kNpc.actor).gaze.target == second);

    // Heads::Identify resolves a handle to the actor itself to an occupied slot with no target.
    seen.slots[3] = Gaze{};
    Frames();
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    seen.slots[3].reset();
    Frames();
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == second);

    // 37361 skips tracking during knockdown. Heads::Observe has no reading for this body.
    auto down = home.tracking.sources.extract(kNpc.actor);
    Frames();
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
    home.tracking.sources.insert(std::move(down));
    Frames();
    CHECK(guest.tracking.shown.at(kNpc.actor).gaze.target == second);

    auto& npc = *home.actors.population->front().actor;
    npc.state.dead = true;
    npc.state.health.current = 0;
    Frames();
    CHECK_FALSE(guest.tracking.shown.contains(kNpc.actor));
}

TEST_CASE("An NPC keeps one live head target as the player crosses its view",
          "[ai][headtrack][movement][req:general/close-enough:R2][req:features/head-tracking:E1]")
{
    FightGames games(true);
    games.home.tracking.sources[kNpc.actor].slots[4] = Gaze{first};
    auto& motion = games.host.Movement();
    motion.Change({MotionChange::Start, {first, {}, games.now, {SubjectId{345}, -80, 100}}});
    Speaker(games);
    const auto* track = motion.Current(first.actor);
    REQUIRE(track);
    auto pose = track->latest;

    // Skyrim turns towards the live target each frame. Never drop its slot between samples.
    const auto& copy = games.guest;
    auto x = copy.playback.positions.at(first.actor).x;
    REQUIRE(x == -80);
    for (int step = 0; step < 20; ++step)
    {
        pose.tick = games.now;
        pose.place.x += 8;
        motion.Report({pose, {}});
        for (int frame = 0; frame < 2; ++frame)
        {
            games.Frames(1);
            const auto& look = copy.tracking.shown.at(kNpc.actor);
            REQUIRE(look.body == kNpc);
            REQUIRE(look.gaze == Gaze{.target = first, .slot = 4});
            const auto next = copy.playback.positions.at(first.actor).x;
            CHECK(next >= x);
            CHECK(next <= x + 8);
            x = next;
        }
    }
    CHECK(x > 60);
}
