#include <algorithm>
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

TEST_CASE_METHOD(Village, "Both guests keep the party and the resident while a temporary NPC comes and goes",
                 "[copies][req:general/same-on-every-game:R1]")
{
    JoinThird();
    for (auto* viewer : guests)
        viewer->actors.calls.clear();

    // Two observations in the host's census still describe one actor.
    constexpr uint32_t form = 0xff001139;
    constexpr auto id = NpcSubject(form);
    const NpcObservation summon{form, 75, Dressed({})};
    home.actors.population->push_back(summon);
    home.actors.population->push_back(summon);
    Frames(16);
    for (const auto* viewer : guests)
    {
        const auto& copies = viewer->actors;
        CHECK(std::ranges::count(copies.calls, BuildStep::Create) == 1);
        CHECK(copies.created.at(id) == CopyKind::Created);
        CHECK(copies.actors.at(id).key.body == host.Actors().Status()->actors.at(id).record.actor.body);
    }

    home.actors.population->resize(1);
    Frames(12);
    for (const auto* viewer : guests)
    {
        const auto& copies = viewer->actors;
        CHECK_FALSE(copies.actors.contains(id));
        CHECK(copies.deleted.count(id) == 1);
        CHECK(copies.actors.at(kActor).key.form == kForm);
    }
    for (const auto* viewer : {&home, &guest, &other})
    {
        CHECK_FALSE(viewer->actors.actors.contains(viewer->body.actor));
        for (const auto body : {first, second, third})
            if (body != viewer->body)
                CHECK(viewer->actors.actors.at(body.actor).key.body == body);
    }
}

TEST_CASE_METHOD(Village, "A death without a player killer reaches the live NPC once and a late arrival quietly",
                 "[death][values][join][req:general/once:R2][req:general/arriving-later:R1]")
{
    const auto key = Copy().key;
    Resident().actor->state.health.current = 0;
    Frames();
    REQUIRE(Copy().state.health.current == 0);
    CHECK_FALSE(Copy().state.dead);
    CHECK(guest.life.deaths == 0);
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
    CHECK(other.life.events.dying == 0);
    CHECK(other.life.events.terminal == 0);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.life.events.dying == 1);
    CHECK(guest.life.events.terminal == 1);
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
                 "[death][values][resurrect-events][req:general/once:R3]")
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
    CHECK(Copy().state.health.current == 180);
    CHECK_FALSE(Copy().state.dead);
    CHECK(guest.life.deaths == 0);
    Resident().actor->state.health.current = 0;
    Frames();
    REQUIRE(Copy().state.health.current == 0);
    REQUIRE_FALSE(Copy().state.dead);
    Die();
    host.Actors().Report(Dressed(current.body));
    Frames();
    CHECK(Copy().state.dead);
    CHECK(Copy().state.health.current == 0);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.actors.resurrections == 0);
}

TEST_CASE_METHOD(Village, "A raised NPC keeps the get-up graph, joins standing and can die again",
                 "[death][reanimate][join][req:features/magic:R1][req:general/arriving-later:R1]")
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
    const auto& arrived = other.actors.actors.at(kActor);
    CHECK(arrived.key.body == Copy().key.body);
    CHECK_FALSE(arrived.state.dead);
    CHECK(arrived.state.raised);
    CHECK(arrived.state.health.current == 75);
    CHECK(other.actors.reanimations == 1);
    CHECK(other.actors.resurrections == 0);

    // A second death and 38820 can both complete before the next census. The raised bit stays set.
    const auto previous = Copy().key.body;
    Resident().revived = true;
    if (!withinOneScan)
    {
        const auto actor = Resident().actor;
        Resident().actor.reset();
        Frames(4);
        REQUIRE(Copy().key.body == previous);
        Resident().actor = actor;
    }
    Frames(16);
    REQUIRE(Copy().key.body != previous);
    CHECK(Copy().state.raised);
    CHECK(other.actors.actors.at(kActor).key.body == Copy().key.body);
    CHECK(guest.actors.reanimations == 2);
    CHECK(other.actors.reanimations == 2);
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

TEST_CASE_METHOD(Village, "Two writes wake only that NPC value once and the next guest inherits it",
                 "[values][req:general/same-on-every-game:R2][req:general/arriving-later:R1]")
{
    home.actors.SetValue(kForm, 74, {7, 1});
    Frames();
    home.actors.reads.clear();
    guest.actors.valueWrites.clear();
    guest.actors.writes.clear();
    home.actors.SetValue(kForm, 73, {50});
    home.actors.SetValue(kForm, 73, {60});
    Frames(3);
    CHECK(home.actors.reads == std::vector<uint8_t>{73});
    CHECK(guest.actors.writes == std::vector<uint8_t>{73});
    CHECK(guest.actors.values.at(kActor).at(73) == Attribute{60});
    Frames(20);
    CHECK(home.actors.reads.size() == 1);
    CHECK(guest.actors.writes.size() == 1);
    CHECK(guest.actors.valueWrites.empty());
    JoinThird();
    CHECK(other.actors.values.at(kActor).at(73) == Attribute{60});
    CHECK(other.actors.values.at(kActor).at(74) == Attribute{7, 1});
    CHECK(home.actors.reads.size() == 1);
}

TEST_CASE_METHOD(FightGames, "An NPC starts with only its changes from the base and can return to that base",
                 "[values][req:general/same-on-every-game:R2][req:general/arriving-later:R1]")
{
    home.actors.defaults[kForm] = {{32, 300}, {73, 50}, {74, 7}};
    home.actors.base[kForm] = {{32, {300, 0, 20, -20}}, {73, {60}}, {74, {7}}};
    const auto npc = Dressed({});
    home.actors.factions[kForm] = {{0x5c84e, 2}};
    home.actors.population = std::vector<NpcObservation>{{kForm, 31, npc}};
    Frames(16);
    const Attributes expected{{32, {300, 0, 20, -20}}, {73, {60}}};
    REQUIRE(guest.actors.values.at(kActor) == expected);
    home.actors.reads.clear();
    home.actors.unavailable.insert(kForm);
    home.actors.SetValue(kForm, 73, {50});
    Frames(2);
    CHECK(guest.actors.values.at(kActor) == expected);
    home.actors.unavailable.erase(kForm);
    Frames();
    CHECK(home.actors.reads == std::vector<uint8_t>{73});
    CHECK(guest.actors.values.at(kActor).at(73) == Attribute{50});
    JoinThird();
    CHECK(other.actors.values.at(kActor) == Attributes{{32, {300, 0, 20, -20}}, {73, {50}}});
    const auto& arrived = other.actors.actors.at(kActor).state;
    CHECK(arrived.level == npc.state.level);
    CHECK(arrived.health == npc.state.health);
    CHECK(arrived.magicka == npc.state.magicka);
    CHECK(arrived.stamina == npc.state.stamina);
    CHECK(other.actors.factions.at(kForm) == home.actors.factions.at(kForm));
}

TEST_CASE_METHOD(FightGames, "Dressing a copy after the owner's fortify bonuses does not stack them twice",
                 "[values][req:general/same-on-every-game:R4]")
{
    const Attribute boosted{300, 15, 45, -5};
    guest.actors.SetValue(0x14, 32, boosted);
    Frames();
    auto& copy = home.actors.values.at(second.actor).at(32);
    REQUIRE(copy == boosted);

    // The value arrived first. The real items on the copy can add their own effects later.
    auto outfit = Dressed(second);
    auto& native = home.actors;
    int dressed = 0;
    native.onWear = [&](SubjectId aId) {
        REQUIRE(aId == second.actor);
        ++dressed;
        copy.temporary += 20;
    };
    SECTION("a ring")
    {
        outfit.inventory.push_back({ItemId{875}, 1, true});
    }
    SECTION("a changed hand")
    {
        outfit.hands.right = {};
    }
    guest.game.Actors().Report(outfit);
    Frames(3);
    REQUIRE(dressed == 1);
    REQUIRE(copy == boosted);

    // A second enchantment's native update lands after equipment readback.
    copy.temporary += 25;
    native.changed.copies[second.actor].set(32);
    Frames(2);
    CHECK(copy == boosted);
    CHECK(copy.Current() == 355);
    native.writes.clear();
    Frames();
    CHECK(native.writes.empty());
    CHECK(guest.actors.base.at(0x14).at(32) == boosted);
}

TEST_CASE_METHOD(FightGames, "An ability's carry weight follows the guest across departure and a fresh life",
                 "[values][perks][req:party/each-players-own:R1][req:general/arriving-later:R1]")
{
    guest.actors.SetValue(0x14, 32, {300});
    Frames();
    REQUIRE(home.actors.values.at(second.actor).at(32) == Attribute{300});
    guest.actors.SetValue(0x14, 32, {300, 100});
    Frames();
    REQUIRE(home.actors.values.at(second.actor).at(32) == Attribute{300, 100});
    guests.clear();
    host.Leave(ben);
    Frames();
    REQUIRE_FALSE(home.actors.actors.contains(second.actor));

    const ActorLife next{second.actor, LifeId{71}};
    // Leaving retires the connection. Keep the character (same actor) on a fresh one.
    Fighter returning(cy, next);
    returning.actors.base[0x14][32] = {300, 100};
    returning.actors.player = Dressed(next);
    REQUIRE(host.Join(returning.id, {next}));
    guests.push_back(&returning);
    Frames(16);
    CHECK(home.actors.actors.at(second.actor).key.body == next);
    CHECK(home.actors.values.at(second.actor).at(32) == Attribute{300, 100});
    CHECK_FALSE(returning.actors.values.contains(second.actor));
}

TEST_CASE_METHOD(Village, "Health loss, healing and fractional hits converge on the owning game's sample",
                 "[values][req:general/same-on-every-game:R4][req:general/once:R1]")
{
    guest.actors.player = Dressed(second);
    auto& health = guest.actors.player->state.health.current;
    health -= 30;
    Frames();
    CHECK(home.actors.actors.at(second.actor).state.health.current == 150);
    health += 30;
    Frames();
    CHECK(home.actors.actors.at(second.actor).state.health.current == 180);

    Resident().actor->state.health.current -= 25;
    Frames();
    CHECK(Copy().state.health.current == 155);
    guest.actors.valueWrites.clear();
    Resident().actor->state.health.current -= .25f;
    Resident().actor->state.health.current -= .5f;
    CHECK(guest.actors.valueWrites.empty());
    Frames(12);
    CHECK(guest.actors.valueWrites == std::vector{PoolWrite{Vital::Health, PoolPart::Current, 154.25f}});
}

TEST_CASE_METHOD(Village, "An enchanted NPC spends and regains fortified magicka through a missing model",
                 "[values][fortified-pools][fortified-record][req:general/same-on-every-game:R2]"
                 "[req:general/arriving-later:R1]")
{
    auto& magicka = Resident().actor->state.magicka;
    magicka = {175, 30, 205};
    Frames();
    REQUIRE(Copy().state.magicka == magicka);
    magicka.current = 140;
    Frames();
    CHECK(Copy().state.magicka == magicka);
    const auto before = Copy().key;
    Copy().key.model = 0;
    guest.actors.changes.push_back({before, Copy().key});
    magicka.current = 205;
    Resident().actor->state.health = {300, 0, 250};
    Frames();
    CHECK(Copy().state.magicka.current == 140);
    const auto absent = Copy().key;
    guest.actors.Rebuild(kActor);
    guest.actors.changes.push_back({absent, Copy().key});
    Frames(12);
    CHECK(Copy().state.health == ActorPool{300, 0, 250});
    CHECK(Copy().state.magicka == magicka);
    magicka.temporary = 60;
    Frames();
    CHECK(Copy().state.magicka == magicka);
    Copy().state.magicka = {175, 120, 265};
    guest.actors.changes.push_back({Copy().key, Copy().key});
    Frames();
    CHECK(Copy().state.magicka == magicka);
    magicka = {175, 0, 175};
    Frames();
    CHECK(Copy().state.magicka == magicka);

    guest.actors.player = Dressed(second);
    guest.actors.player->state.magicka = {175, 30, 205};
    Frames();
    REQUIRE(home.actors.actors.at(second.actor).state.magicka == guest.actors.player->state.magicka);
    JoinThird();
    CHECK(other.actors.actors.at(second.actor).state.magicka == guest.actors.player->state.magicka);
}

TEST_CASE_METHOD(Village, "Only the confirmed life dies whether its graph arrives first, last or never",
                 "[death][req:general/once:R2][req:general/once:R3]")
{
    const int order = GENERATE(-1, 0, 1);
    const ActorKey key{world, Copy().key.body, kForm, 1, 1, 1};
    home.playback.local[kActor] = key;
    auto graph = Loop();
    graph.next.stream.body = key.body;
    graph.state = "Dying";
    if (order < 0)
    {
        home.playback.Emit(key, graph);
        Frames();
        REQUIRE(guest.playback.graphs.at(kActor).state == graph.state);
        CHECK_FALSE(Copy().state.dead);
    }
    Die();
    REQUIRE(Copy().state.dead);
    if (order > 0)
        home.playback.Emit(key, graph);
    Frames();
    CHECK(Copy().state.dead);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.life.quiet == 0);
}

TEST_CASE_METHOD(FightGames, "The following guest retries a refused death on the host player's current copy",
                 "[death][req:features/death:R1]")
{
    home.actors.player = Dressed(first);
    guest.life.refuseKill = true;
    home.life.Die();
    Frames();
    CHECK_FALSE(guest.actors.actors.at(first.actor).state.dead);
    guest.life.refuseKill = false;
    Frames();
    CHECK(guest.actors.actors.at(first.actor).state.dead);
    CHECK(guest.life.deaths == 1);
    CHECK(guest.life.quiet == 0);
}

TEST_CASE_METHOD(Village, "A temporary NPC returning to the party dies on the replacement copy alone",
                 "[death][death-after-travel][travel][req:general/once:R3]")
{
    constexpr uint32_t kTemporary = 0xff001139;
    constexpr auto kCreated = NpcSubject(kTemporary);
    Resident().form = kTemporary;
    Frames(16);
    const auto old = guest.actors.actors.at(kCreated).key;
    home.actors.population->clear();
    Frames();
    REQUIRE_FALSE(guest.actors.actors.contains(kCreated));
    REQUIRE_FALSE(guest.actors.spawned.contains(old.form));
    guest.actors.spawned[old.form] = 987; // a different temporary reference took this form
    home.actors.population->push_back({kTemporary, 75, Dressed({})});
    Frames(16);
    const auto after = guest.actors.actors.at(kCreated).key;
    REQUIRE(after.form != old.form);
    REQUIRE(after.body != old.body);
    guest.actors.changes.push_back({old, {}});
    Die();
    CHECK(guest.actors.actors.at(kCreated).key == after);
    CHECK(guest.actors.actors.at(kCreated).state.dead);
    CHECK(guest.actors.spawned.at(old.form) == 987);
    CHECK(guest.life.deaths == 1);
}

TEST_CASE("A confirmed NPC death bypasses late actions while a surviving graph keeps playing its death clip",
          "[animation][death-stream][req:features/animation:R3][req:general/once:R2]")
{
    FightGames games(false, true);
    auto& owner = games.home.playback;
    auto& copy = games.guest.playback;
    owner.local[guard.actor] = source;
    auto point = Loop(1, games.now);
    owner.Emit(source, point);
    games.Frames();
    REQUIRE(copy.restores.size() == 1);
    copy.deferGraph = true;
    owner.Emit(source, {point.next, {Event(34), StepAt(games.now)}});
    point.next.operation += 2;
    ++point.next.update;
    games.Frames(10);
    REQUIRE_FALSE(copy.scheduled.expired());
    const bool offStream = GENERATE(false, true);
    if (offStream)
    {
        owner.local.erase(guard.actor);
        games.Frames();
        REQUIRE(copy.scheduled.expired());
    }

    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    const auto died = games.now;
    games.host.Actors().Report(dead);
    games.Frames(1);
    REQUIRE(games.guest.actors.actors.at(guard.actor).state.dead);
    CHECK(games.now - died < 100);
    REQUIRE(games.guest.life.deaths == 1);
    if (!offStream)
    {
        const auto job = copy.scheduled.lock();
        REQUIRE(job);
        REQUIRE(job->Execute(games.guest.actors.actors.at(guard.actor).key, copy) == GraphResult::Applied);
        copy.deferGraph = false;
        owner.Emit(source, {point.next, {Event(35), StepAt(games.now), {GraphOperation::Generate},
                                         StepAt(games.now + 50)}});
        games.Frames(8);
        REQUIRE(copy.events.size() == 2);
        CHECK(copy.events.front().first == 34);
        CHECK(copy.events.back().first == 35);
        CHECK(copy.steps.size() == 3);
        CHECK(copy.resumed.empty());
        CHECK(games.guest.game.Graphs().Played().size() == 1);
    }
    else
        CHECK(copy.events.empty());
    CHECK(copy.restores.size() == 1);
    CHECK(games.guest.life.deaths == 1);
}
