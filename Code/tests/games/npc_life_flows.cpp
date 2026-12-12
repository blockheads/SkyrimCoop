#include <copy/rules/Population.h>
#include <fake/FightGames.h>
#include <fake/PlaybackGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t kForm = 0x13486;
constexpr auto kActor = NpcSubject(kForm);

struct Village : FightGames
{
    Village() : FightGames(false, true)
    {
        home.actors.population = std::vector<NpcObservation>{{kForm, 31, Dressed({})}};
        Frames(16);
        REQUIRE(Copy().key.form == kForm);
    }

    NativeActor& Copy() { return guest.actors.actors.at(kActor); }
    NpcObservation& Resident() { return home.actors.population->front(); }

    void Die()
    {
        Resident().actor->state.dead = true;
        Resident().actor->state.raised = false;
        Resident().actor->state.health.current = 0;
        Frames();
    }
};
} // namespace

TEST_CASE_METHOD(Village, "A death without a player killer reaches the live NPC once and a late arrival quietly",
                 "[death][req:general/once:R2][req:general/arriving-later:R1]")
{
    const auto key = Copy().key;
    guest.life.refuseKill = true;
    Die();
    CHECK_FALSE(Copy().state.dead);
    guest.life.refuseKill = false;
    Frames();
    CHECK(Copy().key == key);
    CHECK(Copy().state.dead);
    CHECK(Copy().state.health.current == 0);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.native.awards.empty());
    JoinThird();
    CHECK(other.actors.actors.at(kActor).state.dead);
    CHECK(other.life.quiet == 1);
    CHECK(other.life.deaths == 0);
    CHECK(guest.life.deaths == 1);
}

TEST_CASE_METHOD(Village, "A placed corpse waits for confirmed resurrection and retries only on final death",
                 "[death][resurrect-events][req:general/same-on-every-game:R2]")
{
    const auto before = Copy().key;
    Die();
    REQUIRE(Copy().state.dead);
    // A refused owner resurrection leaves the actor dead, even if a script has restored health.
    Resident().actor->state.health.current = 100;
    Frames();
    CHECK(Copy().state.dead);
    CHECK(Copy().key.body == before.body);
    CHECK(guest.actors.resurrections == 0);

    guest.actors.dying = true;
    Resident().actor->state.dead = false;
    Frames(16);
    CHECK(Copy().key.body != before.body);
    CHECK(Copy().key.form == before.form);
    CHECK(Copy().state.dead);
    REQUIRE(guest.actors.resurrections == 1);
    Frames(10);
    CHECK(guest.actors.resurrections == 1);

    guest.actors.FinishDeath(kActor);
    Frames(12);
    CHECK(guest.actors.resurrections == 2);
    CHECK_FALSE(Copy().state.dead);
    CHECK(Copy().state.health.current == 100);
    CHECK(Copy().state.drawn);
    CHECK(Copy().hands == Resident().actor->hands);
    CHECK(guest.game.Actors().Status()->actors.at(kActor).ready);
}

TEST_CASE_METHOD(Village, "A new NPC life rejects delayed death and the next death rejects an old living report",
                 "[death][resurrect-events][req:general/once:R3]")
{
    const auto before = Copy().key;
    auto delayed = Dressed(before.body);
    delayed.state.dead = true;
    delayed.state.health.current = 0;
    // 37321 succeeded between two censuses. Neither sample saw a corpse.
    Resident().revived = true;
    Frames(16);
    const auto current = Copy().key;
    REQUIRE(current.body != before.body);
    host.Actors().Report(delayed);
    guest.actors.changes.push_back({before, {}});
    Frames();
    CHECK(Copy().key == current);
    CHECK_FALSE(Copy().state.dead);
    CHECK(guest.life.deaths == 0);
    Die();
    host.Actors().Report(Dressed(current.body));
    Frames();
    CHECK(Copy().state.dead);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.actors.resurrections == 0);
}

TEST_CASE_METHOD(Village, "A raised NPC keeps the get-up graph, joins standing and can die again",
                 "[death][reanimate][req:features/magic:R1][req:general/arriving-later:R1]")
{
    const bool withinOneScan = GENERATE(false, true);
    const auto before = Copy().key;
    if (!withinOneScan)
    {
        Die();
        REQUIRE(Copy().state.dead);
    }
    auto& state = Resident().actor->state;
    state.dead = false;
    state.raised = true;
    state.health.current = 75;
    Frames(16);
    REQUIRE(Copy().key.body != before.body);
    CHECK_FALSE(Copy().state.dead);
    CHECK(Copy().state.raised);
    CHECK(Copy().state.health.current == 75);
    CHECK(guest.actors.reanimations == 1);
    CHECK(guest.actors.resurrections == 0);
    JoinThird();
    CHECK(other.actors.actors.at(kActor).state.raised);
    CHECK(other.actors.reanimations == 1);
    CHECK(other.actors.resurrections == 0);
    Die();
    CHECK(Copy().state.dead);
    CHECK_FALSE(Copy().state.raised);
    CHECK(other.actors.actors.at(kActor).state.dead);
    CHECK(other.life.deaths == 1);
}

TEST_CASE_METHOD(Village, "An NPC dying after unloading and returning falls on its current registration",
                 "[death][death-after-travel][req:general/once:R3]")
{
    const auto before = Copy().key;
    home.actors.population->clear();
    Frames();
    REQUIRE_FALSE(guest.actors.actors.contains(kActor));
    home.actors.population->push_back({kForm, 94, Dressed({})});
    Frames(16);
    const auto after = Copy().key;
    REQUIRE(after.registration != before.registration);
    REQUIRE(after.body != before.body);
    guest.actors.changes.push_back({before, {}});
    Die();
    CHECK(Copy().key == after);
    CHECK(Copy().state.dead);
    CHECK(guest.life.deaths == 1);
}

TEST_CASE_METHOD(Village, "A resurrected NPC draws and attacks on the living graph despite stale death playback",
                 "[death][resurrect-animation][req:features/animation:R3][req:general/once:R3]")
{
    const ActorKey old{world, Copy().key.body, kForm, 1, 1, 1};
    home.playback.local[kActor] = old;
    auto fallen = Loop();
    fallen.next.stream.body = old.body;
    fallen.state = "Dead";
    home.playback.Emit(old, fallen);
    Frames();
    Die();
    REQUIRE(Copy().state.dead);
    Resident().actor = Dressed({});
    Frames(16);
    REQUIRE_FALSE(Copy().state.dead);
    REQUIRE(guest.actors.resurrections == 1);

    const ActorKey next{world, Copy().key.body, kForm, 2, 1, 2};
    home.playback.local[kActor] = next;
    auto idle = Loop(2);
    idle.next.stream.body = next.body;
    idle.state = "Idle";
    home.playback.Emit(next, idle);
    Frames();
    REQUIRE(guest.playback.graphs.at(kActor).state == "Idle");
    home.playback.Emit(old, {fallen.next, {Event(3), StepAt(920)}});
    home.playback.Emit(next, {idle.next, {Event(4), Event(5), StepAt(930)}});
    Frames();
    REQUIRE(guest.playback.events.size() == 2);
    CHECK(guest.playback.events[0].first == 4);
    CHECK(guest.playback.events[1].first == 5);
    CHECK_FALSE(Copy().state.dead);
}
