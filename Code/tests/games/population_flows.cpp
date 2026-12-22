#include <algorithm>
#include <copy/rules/Population.h>
#include <fake/ArrivalPackets.h>
#include <fake/FixtureGame.h>
#include <fake/PlaybackGames.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t kRabbitRef = 0x105A25;
constexpr uint32_t kFoxRef = 0x105A35;
constexpr SubjectId kRabbit{kRabbitRef}, kFox{kFoxRef};
const Appearance rabbit{0x6DC9A, 449689, "Rabbit"};
const Appearance fox{0x829B3, 1088636, "Fox"};

ActorReport Animal(const Appearance& aLooks)
{
    auto actor = Dressed({});
    actor.looks = aLooks;
    return actor;
}

constexpr uint32_t kOrgnar = 0x13486;
constexpr uint32_t kSummon = 0xff001122;
constexpr SubjectId kInnkeeper{kOrgnar};

struct Inn : PlaybackGames
{
    void Scan()
    {
        now += 160;
        Frames(12);
    }
    Inn()
    {
        homeActors.population = std::vector<NpcObservation>{{kOrgnar, 22, Dressed({})}};
        home.locations[22] = {hall, 55, 20, 12};
    }
};
} // namespace

TEST_CASE_METHOD(Inn, "The host's innkeeper keeps the guest's placed reference and follows the host's movement",
                 "[copies][guest-own-npc][req:general/same-on-every-game:R3][req:features/animation:R4]")
{
    awayActors.population = std::vector<NpcObservation>{{0x732, 78, Dressed({})}};
    Scan();
    REQUIRE(awayActors.guest);
    CHECK_FALSE(homeActors.guest);
    REQUIRE(awayActors.actors.contains(kInnkeeper));
    const auto& npc = awayActors.actors.at(kInnkeeper);
    CHECK(npc.key.form == kOrgnar);
    CHECK_FALSE(npc.state.dead);
    CHECK(away.positions.at(kInnkeeper).cell == hall);
    CHECK(std::ranges::count_if(awayActors.actors, [](const auto& aRow) {
        return aRow.second.key.form == kOrgnar;
    }) == 1);
    CHECK(awayActors.created.at(kInnkeeper) == CopyKind::Placed);
    CHECK(away.positions.at(kInnkeeper).x == 55);
    CHECK_FALSE(homeActors.actors.contains(kInnkeeper));
    CHECK_FALSE(host.Actors().Status()->actors.contains(SubjectId{0x732}));
    REQUIRE(home.sources.size() == 2);
    CHECK(home.sources.back().body == npc.key.body);
    CHECK(home.sources.back().handle == 22);
    CHECK(away.sources.size() == 1);
    home.locations[22].x = 505;
    Scan();
    CHECK(away.positions.at(kInnkeeper).x == 505);
}

TEST_CASE_METHOD(Inn, "The host can unload a placed actor on the first frame the guest has its copy",
                 "[copies][guest-own-npc][req:general/same-on-every-game:R3]")
{
    now += 160;
    for (int i = 0; i < 12 && !awayActors.actors.contains(kInnkeeper); ++i)
        Frame();
    REQUIRE(awayActors.actors.contains(kInnkeeper));
    const auto key = awayActors.actors.at(kInnkeeper).key;
    // The host has queued its own record. The guest has already bound the placed reference.
    const auto delivered = guest.Actors().Status();
    REQUIRE(delivered->actors.contains(kInnkeeper));
    REQUIRE(delivered->actors.at(kInnkeeper).record.owner == ana);
    REQUIRE(delivered->actors.at(kInnkeeper).record.actor.body == key.body);
    homeActors.population->clear();
    Scan();
    CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), key, true, Activity::Render));
    CHECK_FALSE(guest.Movement().Current(kInnkeeper));
    CHECK_FALSE(awayActors.deleted.contains(kInnkeeper));
}

TEST_CASE_METHOD(Inn, "A temporary actor has its own local form and disappears with its host reference",
                 "[copies][guest-own-npc][req:general/same-on-every-game:R1]")
{
    const auto id = NpcSubject(kSummon);
    homeActors.population->push_back({kSummon, 23, Dressed({})});
    home.locations[23] = {hall, 99, 4, 1};
    Scan();
    REQUIRE(awayActors.actors.contains(id));
    const auto key = awayActors.actors.at(id).key;
    CHECK(awayActors.created.at(id) == CopyKind::Created);
    CHECK(key.form != kSummon);
    CHECK(away.positions.at(id).x == 99);
    homeActors.population->pop_back();
    Scan();
    CHECK_FALSE(awayActors.actors.contains(id));
    CHECK_FALSE(guest.Movement().Current(id));
    CHECK(awayActors.deleted.count(id) == 1);
    CHECK(awayActors.actors.contains(kInnkeeper));
}

TEST_CASE_METHOD(Inn, "An unavailable process list and a rebuilding model preserve the same actor",
                 "[copies][lifetime][req:general/same-on-every-game:R1]")
{
    Scan();
    const auto old = awayActors.actors.at(kInnkeeper).key;
    homeActors.population.reset();
    Scan();
    CHECK(awayActors.actors.at(kInnkeeper).key == old);
    homeActors.population = std::vector<NpcObservation>{{kOrgnar, 22, {}}};
    Scan();
    CHECK(awayActors.actors.at(kInnkeeper).key == old);
    auto next = Dressed({});
    next.looks.name = "New name";
    homeActors.population->front().actor = next;
    Scan();
    CHECK(awayActors.actors.at(kInnkeeper).key.body == old.body);
    CHECK(awayActors.actors.at(kInnkeeper).looks.name == "New name");
}

TEST_CASE_METHOD(Inn, "A replacement at the same form gets a new life before old packets can reach it",
                 "[copies][lifetime][req:general/once:R3]")
{
    Scan();
    const auto old = awayActors.actors.at(kInnkeeper).key;
    homeActors.population->front().handle = 45;
    home.locations[45] = {hall, 321, 5, 8};
    Scan();
    const auto current = awayActors.actors.at(kInnkeeper).key;
    CHECK(current.body != old.body);
    CHECK(current.form == old.form);
    CHECK(current.registration != old.registration);
    CHECK(!awayActors.deleted.contains(kInnkeeper));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Render));
    Scan();
    CHECK(away.positions.at(kInnkeeper).x == 321);
}

TEST_CASE_METHOD(Inn, "A placed reference still loading uses the newest host announcement once it arrives",
                 "[copies][names][records][ai][guest-own-npc][req:general/same-on-every-game:R2]"
                 "[req:general/arriving-later:R5][req:features/actors:E13]")
{
    constexpr uint32_t merchant = 0x1a66b, package = 0x5c84b;
    homeActors.population->push_back({merchant, 23, Dressed({})});
    home.locations[23] = {hall, 200};
    awayActors.unavailable.insert(kOrgnar);
    Scan();
    REQUIRE(awayActors.actors.contains(NpcSubject(merchant)));
    REQUIRE_FALSE(awayActors.actors.contains(kInnkeeper));
    auto& owner = *homeActors.population->front().actor;
    const auto before = guest.Actors().Status();
    REQUIRE(before->actors.at(kInnkeeper).record.actor.looks.name == owner.looks.name);
    owner.looks.name = "After load";
    owner.state.package = package;
    Scan();
    const auto pending = guest.Actors().Status();
    CHECK(pending->actors.at(kInnkeeper).record.actor.looks.name == "After load");
    CHECK(pending->actors.at(kInnkeeper).record.actor.state.package == package);
    REQUIRE_FALSE(awayActors.actors.contains(kInnkeeper));
    awayActors.unavailable.clear();
    Scan();
    REQUIRE(awayActors.actors.contains(kInnkeeper));
    CHECK(awayActors.actors.at(kInnkeeper).looks.name == "After load");
    CHECK(awayActors.actors.at(kInnkeeper).state.package == package);
    CHECK(awayActors.actors.at(NpcSubject(merchant)).state.package == 0);
}

TEST_CASE_METHOD(Inn, "Two placed animals keep their references and the host's rolls after a local reroll",
                 "[copies][placed-identity][req:general/same-on-every-game:R5]")
{
    const bool reversed = GENERATE(false, true);
    const bool loading = GENERATE(false, true);
    *homeActors.population = {{kRabbitRef, 22, Animal(rabbit)}, {kFoxRef, 23, Animal(fox)}};
    home.locations[23] = {hall, 200};
    awayActors.placed = {{kRabbitRef, reversed ? fox : rabbit}, {kFoxRef, reversed ? rabbit : fox}};
    if (loading)
        awayActors.unavailable = {kRabbitRef, kFoxRef};
    Scan();
    awayActors.unavailable.clear();
    Scan();
    const auto check = [&] {
        for (const auto id : {kRabbit, kFox})
        {
            const auto& copy = awayActors.actors.at(id);
            CHECK(copy.key.form == static_cast<uint32_t>(id));
            CHECK(awayActors.created.at(id) == CopyKind::Placed);
            CHECK(copy.looks == (id == kRabbit ? rabbit : fox));
        }
    };
    check();
    const auto count = awayActors.actors.size();
    for (const auto id : {kFox, kRabbit})
    {
        auto& copy = awayActors.actors.at(id);
        copy.looks = id == kRabbit ? fox : rabbit;
        awayActors.changes.push_back({copy.key, copy.key});
        Scan();
    }
    check();
    CHECK(awayActors.actors.size() == count);
}

TEST_CASE_METHOD(Inn, "A placed animal takes the latest position and roll only after native initialization",
                 "[copies][spawn-loading][req:general/same-on-every-game:R2]")
{
    *homeActors.population = {{kRabbitRef, 22, Animal(rabbit)}};
    awayActors.placed[kRabbitRef] = fox;
    awayActors.unavailable.insert(kRabbitRef);
    home.locations[22].x = 100;
    Scan();
    home.locations[22].x = 300;
    Scan();
    REQUIRE(awayActors.missing.contains(kRabbitRef));
    CHECK_FALSE(awayActors.actors.contains(kRabbit));
    CHECK_FALSE(away.positions.contains(kRabbit));
    CHECK(awayActors.placed.at(kRabbitRef) == fox);
    if (GENERATE(false, true)) // A removal cancels the waiting spawn.
    {
        homeActors.population->clear();
        Scan();
        awayActors.unavailable.clear();
        Scan();
        CHECK_FALSE(awayActors.actors.contains(kRabbit));
        CHECK_FALSE(guest.Actors().Status()->actors.contains(kRabbit));
        return;
    }
    home.locations[22].x = 400;
    Scan();
    awayActors.unavailable.clear();
    Scan();
    auto& copy = awayActors.actors.at(kRabbit);
    CHECK(copy.looks == rabbit);
    CHECK(away.positions.at(kRabbit).x == 400);
    copy.loading = true;
    homeActors.population->front().actor = Animal(fox);
    Scan();
    CHECK(copy.looks == rabbit);
    copy.loading = false;
    awayActors.changes.push_back({copy.key, copy.key});
    Scan();
    CHECK(copy.looks == fox);
    CHECK(copy.key.form == kRabbitRef);
}

TEST_CASE_METHOD(Inn, "Leaving a game cancels adoption of a still loading placed animal",
                 "[copies][spawn-loading][req:general/once:R4]")
{
    *homeActors.population = {{kRabbitRef, 22, Animal(rabbit)}};
    awayActors.unavailable.insert(kRabbitRef);
    Scan();
    REQUIRE(awayActors.missing.contains(kRabbitRef));
    REQUIRE(guest.ReleaseWorld());
    awayActors.unavailable.clear();
    CHECK(awayActors.missing.empty());
    CHECK(awayActors.Changes().empty());
    CHECK_FALSE(awayActors.actors.contains(kRabbit));
}

TEST_CASE_METHOD(Inn, "Moving the seated innkeeper 96 units places the same permanent reference",
                 "[copies][npc-copies][req:features/animation:R4]")
{
    Scan();
    const auto key = awayActors.actors.at(kInnkeeper).key;
    REQUIRE(key.form == kOrgnar);
    auto& where = home.locations.at(22);
    where.collides = false;
    where.grounded = false;
    where.x += 96;
    Scan();
    REQUIRE(away.positions.contains(kInnkeeper));
    CHECK(away.positions.at(kInnkeeper).x == where.x);
    CHECK(awayActors.actors.at(kInnkeeper).key == key);
}

TEST_CASE("A late guest adopts the host's initial actors before hiding other models",
          "[copies][npc-copies][req:general/same-on-every-game:R3]")
{
    FakeInventory homeBag, awayBag;
    FakeCopies home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = homeBag, .copies = &home}};
    Game guest{world, ben, ana, second, {.inventory = awayBag, .copies = &away}};
    home.population = std::vector<NpcObservation>{{kOrgnar, 22, Dressed({})}};
    away.localModels = {kOrgnar, 0x711};
    REQUIRE(host.Join(ana, {first}));
    for (int i = 0; i < 4; ++i)
    {
        host.UpdateAt(200);
        host.BetweenFrames();
    }
    REQUIRE(host.Join(ben, {second}));
    // The seat assignment can arrive a frame before the actor snapshot.
    guest.UpdateAt(300);
    guest.BetweenFrames();
    CHECK_FALSE(away.guest);
    auto packets = host.Outgoing();
    REQUIRE(packets.size() >= 2);
    const auto at = std::ranges::find_if(
        packets, [](const Packet& aPacket) { return ReadNotice(aPacket)->GetOpcode() == kNotifyPlayerLife; });
    REQUIRE(at != packets.end());
    auto life = std::move(*at);
    // Stop at the actual life message, before any later reliable party notices.
    packets.erase(at, packets.end());
    // Even when a respawn is ordered immediately after admission it follows the initial life.
    const ActorLife respawn{second.actor, LifeId{20}};
    host.SetPlayer(ben, {respawn});
    for (auto& packet : packets)
        guest.Bind(ana).Receive(std::move(packet.bytes));
    guest.UpdateAt(325);
    guest.BetweenFrames();
    CHECK(away.actors.contains(kInnkeeper));
    CHECK_FALSE(away.guest);
    guest.Bind(ana).Receive(std::move(life.bytes));
    guest.UpdateAt(350);
    guest.BetweenFrames();
    REQUIRE(away.actors.contains(kInnkeeper));
    CHECK(away.guest);
    CHECK(away.hidden == std::set<uint32_t>{0x711});
    for (auto& packet : host.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));
    guest.UpdateAt(375);
    guest.BetweenFrames();
    CHECK(guest.Actors().Status()->local == respawn);
}

TEST_CASE_METHOD(Inn, "A loaded NPC keeps the latest weapon and restores its original outfit without an item event",
                 "[equipment][copies][req:features/actors:E5][req:general/same-on-every-game:R2]")
{
    auto& owner = *homeActors.population->front().actor;
    owner.inventory = {{ItemId{0x13952}, 1, true}};
    owner.hands = {.right = ItemId{0x13989}};
    owner.state.drawn = false;
    awayActors.unavailable.insert(kOrgnar);
    Scan();
    owner.state.drawn = true;
    Scan();
    REQUIRE_FALSE(awayActors.actors.contains(kInnkeeper));
    awayActors.unavailable.clear();
    Scan();
    const auto& shown = awayActors.actors.at(kInnkeeper);
    CHECK(shown.state.drawn);
    CHECK(shown.hands == owner.hands);
    REQUIRE(shown.inventory == owner.inventory);
    const auto outfit = owner.inventory;
    owner.inventory.clear();
    Scan();
    REQUIRE(shown.inventory.empty());
    owner.inventory = outfit;
    Scan();
    CHECK(shown.inventory == outfit);
    CHECK(shown.state.drawn);
}

TEST_CASE_METHOD(Inn, "A late guard arrives crouching, blocking and down, then stands back up",
                 "[copies][actor-state][req:general/arriving-later:R1]")
{
    awayActors.unavailable.insert(kOrgnar);
    auto& owner = homeActors.population->front().actor->state;
    owner.sneaking = false;
    Scan();
    REQUIRE_FALSE(awayActors.actors.contains(kInnkeeper));
    owner.sneaking = owner.blocking = true;
    owner.down = GENERATE(uint8_t{7}, uint8_t{8});
    Scan();
    REQUIRE(guest.Actors().Status()->actors.at(kInnkeeper).record.actor.state == owner);
    awayActors.unavailable.clear();
    Scan();
    const auto& copy = awayActors.actors.at(kInnkeeper);
    CHECK(copy.state.sneaking);
    CHECK(copy.state.blocking);
    CHECK(copy.state.down == owner.down);
    CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar) == (owner.down == 8));
    CHECK_FALSE(copy.state.dead);

    owner.down = 0;
    owner.sneaking = owner.blocking = false;
    Scan();
    CHECK(copy.state == owner);
    CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
}

TEST_CASE_METHOD(Inn, "A kneeling NPC's copy stays in bleed-out until its owner stands up, dies or is released",
                 "[copies][actor-state][req:general/same-on-every-game:R4]")
{
    Scan();
    auto& owner = homeActors.population->front().actor->state;
    auto& copy = awayActors.actors.at(kInnkeeper);
    owner.health.current = 3;
    owner.down = 8;
    Scan();
    CHECK(copy.state.down == 8);
    CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));

    // Health ticking up while kneeling keeps both life state 8 and the hold across frames.
    owner.health.current = 4;
    Scan();
    CHECK(copy.state.down == 8);
    CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));

    SECTION("Owner stands up")
    {
        owner.health.current = 6;
        owner.down = 0;
        Scan();
        CHECK(copy.state.down == 0);
        CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Owner dies while kneeling")
    {
        owner.dead = true;
        owner.down = 0;
        owner.health.current = 0;
        Scan();
        CHECK(copy.state.dead);
        CHECK(copy.state.down == 0);
        CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Copy dies locally before the host's death report arrives")
    {
        copy.state.dead = true;
        copy.state.down = 0;
        copy.state.health.current = 0;
        Frame();
        CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Released by retirement while kneeling")
    {
        homeActors.population->clear();
        Scan();
        CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
        CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Released by leaving the session while kneeling")
    {
        REQUIRE(guest.ReleaseWorld());
        CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
        CHECK_FALSE(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
}

TEST_CASE_METHOD(Inn, "A kneeling NPC that already has kNoBleedoutRecovery from its record keeps it",
                 "[copies][actor-state][req:general/same-on-every-game:R4]")
{
    awayActors.noBleedoutRecovery.insert(kOrgnar);
    Scan();
    auto& owner = homeActors.population->front().actor->state;
    owner.health.current = 3;
    owner.down = 8;
    Scan();
    const auto& copy = awayActors.actors.at(kInnkeeper);
    CHECK(copy.state.down == 8);
    CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));

    SECTION("Owner stands up")
    {
        owner.down = 0;
        Scan();
        CHECK(copy.state.down == 0);
        CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Owner dies")
    {
        owner.dead = true;
        owner.down = 0;
        owner.health.current = 0;
        Scan();
        CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
    SECTION("Released while kneeling")
    {
        homeActors.population->clear();
        Scan();
        CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
        CHECK(awayActors.noBleedoutRecovery.contains(kOrgnar));
    }
}

TEST_CASE_METHOD(Inn, "A live faction change reaches the innkeeper and a neighbour whose reference loads later",
                 "[copies][factions][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t neighbour = 0x10245;
    constexpr uint32_t faction = 0x5c84e;
    awayActors.unavailable.insert(neighbour);
    homeActors.population->push_back({neighbour, 23, Dressed({})});
    home.locations[23] = {hall, 100, 20, 12};
    Scan();
    REQUIRE(awayActors.actors.contains(kInnkeeper));
    REQUIRE(awayActors.factions.at(kOrgnar).empty());
    REQUIRE_FALSE(awayActors.actors.contains(SubjectId{neighbour}));
    auto& ranks = homeActors.factions[kOrgnar];
    ranks = {{faction, 2}};
    homeActors.factions[neighbour] = {{faction, 1}};
    homeActors.factionChanges = {kOrgnar, neighbour};
    Scan();
    CHECK(awayActors.factions.at(kOrgnar) == ranks);
    awayActors.unavailable.clear();
    Scan();
    CHECK(awayActors.factions.at(neighbour) == std::vector<FactionRank>{{faction, 1}});
    const auto ownerReads = homeActors.factionReads;
    const auto copyReads = awayActors.factionReads;
    for (int i = 0; i < 5; ++i)
    {
        homeActors.population->front().actor->state.health.current += 1;
        Scan();
    }
    CHECK(awayActors.actors.at(kInnkeeper).state.health.current == 185);
    CHECK(homeActors.factionReads == ownerReads);
    CHECK(awayActors.factionReads == copyReads);

    awayActors.factions[kOrgnar].clear();
    awayActors.factionChanges.insert(kOrgnar);
    Frames(2);
    CHECK(awayActors.factions.at(kOrgnar) == ranks);
    ranks.clear();
    homeActors.factionChanges.insert(kOrgnar);
    Scan();
    CHECK(awayActors.factions.at(kOrgnar).empty());
    CHECK(awayActors.factions.at(neighbour) == std::vector<FactionRank>{{faction, 1}});
}

TEST_CASE_METHOD(ActorGames, "A guest's ranks reach the host and a later arrival without a fresh actor report",
                 "[copies][factions][req:general/arriving-later:R1]")
{
    away.factions[0x14] = {{0x1234, 1}};
    guest.Actors().Report(Dressed(second));
    Settle();
    const auto& copy = home.actors.at(second.actor);
    REQUIRE(home.factions.at(copy.key.form) == away.factions.at(0x14));
    away.factions[0x14].front().rank = 4;
    away.factionChanges.insert(0x14);
    Settle();
    CHECK(home.factions.at(copy.key.form) == away.factions.at(0x14));

    // A same-race barber edit installs a new private base before any model replacement.
    const auto original = copy.key;
    const auto reads = away.factionReads;
    auto edited = Dressed(second);
    edited.looks.face.sliders[0] = .5f;
    home.reenter = [&] {
        REQUIRE(home.calls.back() == BuildStep::Appearance);
        home.factions.at(original.form).clear();
    };
    guest.Actors().Report(edited);
    Settle();
    CHECK(copy.key == original);
    CHECK(home.factions.at(original.form) == away.factions.at(0x14));
    CHECK(away.factionReads == reads);

    FakeInventory bag;
    FakeCopies actors;
    Game later{world, cy, ana, third, {.inventory = bag, .copies = &actors}};
    REQUIRE(host.Join(cy, {third}));
    for (auto& packet : host.Outgoing())
        if (packet.destination == cy)
            later.Bind(ana).Receive(std::move(packet.bytes));
    for (int i = 0; i < 10; ++i)
    {
        later.UpdateAt(0);
        later.BetweenFrames();
    }
    const auto& other = actors.actors.at(second.actor);
    CHECK(actors.factions.at(other.key.form) == away.factions.at(0x14));
    actors.factions[other.key.form].clear();
    const auto previous = other.key;
    actors.Rebuild(second.actor);
    later.Actors().Changed({previous, other.key});
    for (int i = 0; i < 10; ++i)
    {
        later.UpdateAt(0);
        later.BetweenFrames();
    }
    CHECK(actors.factions.at(other.key.form) == away.factions.at(0x14));
}

TEST_CASE_METHOD(Inn, "Instant opacity waits for middle process and later fades reach the same model",
                 "[copies][alpha][req:features/actors:E14]")
{
    awayActors.unavailable.insert(kOrgnar);
    Scan();
    auto& alpha = homeActors.population->front().actor->state.alpha;
    alpha = 2.25f;
    Scan();
    awayActors.unavailable.clear();
    awayActors.hasProcess = GENERATE(true, false);
    Scan();
    auto& copy = awayActors.actors.at(kInnkeeper);
    const auto key = copy.key;
    REQUIRE(key.model);
    if (!copy.process)
    {
        CHECK(copy.state.alpha == 1.f);
        copy.process = true;
        guest.Actors().Changed({key, key});
        Frames(5);
    }
    REQUIRE(copy.state.alpha == 2.25f);
    for (const auto opacity : {.5f, 1.f})
    {
        alpha = opacity;
        Scan();
        CHECK(copy.state.alpha == opacity);
        CHECK(copy.key == key);
    }
}

TEST_CASE_METHOD(Inn, "A refused draw retries without a new report and a real draw gets time to finish",
                 "[copies][weapon-draw][actor-state][req:features/animation:E15]")
{
    auto& owner = homeActors.population->front().actor->state;
    owner.drawn = false;
    Scan();
    auto& copy = awayActors.actors.at(kInnkeeper);
    REQUIRE_FALSE(copy.state.drawn);
    const bool refused = GENERATE(false, true);
    awayActors.refuseDraw = refused;
    owner.drawn = true;
    auto report = *homeActors.population->front().actor;
    report.body = copy.key.body;
    host.Actors().Report(report);
    copy.weaponChanging = !refused;
    Frames(5);
    CHECK_FALSE(copy.state.drawn);
    CHECK(copy.weaponChanging != refused);
    const auto attempts = awayActors.draws;
    now += 200;
    Frames(10);
    CHECK(awayActors.draws == attempts);
    CHECK_FALSE(copy.state.drawn);
    CHECK(guest.Actors().Waiting().drawCorrections == 0);
    awayActors.refuseDraw = false;
    copy.weaponChanging = false; // the clip finished on the wrong side
    now += 50;
    Frames(4);
    CHECK(copy.state.drawn);
    CHECK(awayActors.draws == attempts + 1);
    CHECK(guest.Actors().Waiting().drawCorrections == 1);
    CHECK(away.events.empty());
    owner.drawn = false;
    Scan();
    CHECK_FALSE(copy.state.drawn);
}

TEST_CASE_METHOD(Inn, "Death between the down report and the state write wins on the same frame",
                 "[copies][actor-state][req:general/same-on-every-game:R4]")
{
    Scan();
    auto& copy = awayActors.actors.at(kInnkeeper);
    auto& owner = homeActors.population->front().actor->state;
    owner.down = 7;
    owner.drawn = false;
    const auto attempts = awayActors.draws;
    awayActors.reenter = [&] {
        REQUIRE(awayActors.calls.back() == BuildStep::State);
        copy.state.dead = true;
        copy.state.health.current = 0;
    };
    Scan();
    REQUIRE_FALSE(awayActors.reenter);
    CHECK(copy.state.dead);
    CHECK(copy.state.down == 0);
    CHECK(copy.state.health.current == 0);
    CHECK(awayActors.draws == attempts);
}

TEST_CASE_METHOD(Inn, "A dying guard dropping his hands cannot order a sheathe on the guest",
                 "[copies][weapon-draw][actor-state][req:general/same-on-every-game:R4]")
{
    Scan();
    const auto& shown = awayActors.actors.at(kInnkeeper);
    REQUIRE(shown.state.drawn);
    const auto attempts = awayActors.draws;
    auto& owner = homeActors.population->front().actor->state;
    owner.dead = true;
    owner.drawn = false;
    Scan();
    CHECK(guest.Actors().Status()->actors.at(kInnkeeper).record.actor.state.dead);
    CHECK(shown.state.drawn);
    CHECK(awayActors.draws == attempts);
}

TEST_CASE_METHOD(Inn, "A refused model still in the loader at adoption queues once its first job ends",
                 "[copies][guest-own-npc][req:general/arriving-later:R5]")
{
    REQUIRE(awayActors.guest);
    REQUIRE_FALSE(awayActors.StartModel(kOrgnar));
    const ActorKey local{world, {kInnkeeper, LifeId{1}}};
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), local, true, Activity::Ai));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), local, true, Activity::Render));
    Scan();
    const auto& copy = awayActors.actors.at(kInnkeeper);
    const auto registration = copy.key.registration;
    CHECK_FALSE(copy.key.model);
    CHECK_FALSE(awayActors.visible.contains(kInnkeeper));
    awayActors.FinishModel(kOrgnar);
    Scan();
    REQUIRE(awayActors.loading.contains(kOrgnar));
    CHECK_FALSE(copy.key.model);
    homeActors.population->front().actor->looks.name = "The new innkeeper";
    Scan();
    awayActors.FinishModel(kOrgnar);
    Scan();
    CHECK(copy.key.registration == registration);
    CHECK(copy.key.model);
    CHECK(copy.looks.name == "The new innkeeper");
    CHECK(copy.state == homeActors.population->front().actor->state);
    CHECK(awayActors.visible.at(kInnkeeper) == copy.key);
    CHECK_FALSE(awayActors.hidden.contains(kOrgnar));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), copy.key, true, Activity::Ai));
}

TEST_CASE("A model started before joining cannot appear as a guest NPC after attachment",
          "[guest-own-npc][copies][req:general/same-on-every-game:R3]")
{
    ActorGames party;
    REQUIRE(party.away.StartModel(kOrgnar));
    party.guest.Actors().Report(Dressed(second));
    party.Settle();
    REQUIRE(party.away.guest);
    REQUIRE(party.home.actors.contains(second.actor));
    party.away.FinishModel(kOrgnar);
    party.Settle();
    CHECK(party.away.hidden.contains(kOrgnar));
    CHECK_FALSE(party.away.actors.contains(kInnkeeper));
    CHECK_FALSE(AllowActivity(party.guest.Actors().Status().get(), {world, {kInnkeeper, LifeId{1}}}, true, Activity::Ai));
    CHECK(AllowActivity(party.guest.Actors().Status().get(), {world, second}, false, Activity::Ai));
    REQUIRE(party.guest.ReleaseWorld());
    CHECK_FALSE(party.away.hidden.contains(kOrgnar));
    CHECK(party.away.StartModel(kOrgnar));
}

TEST_CASE_METHOD(Inn, "A retired resident stays hidden until a new host announcement or leave",
                 "[copies][guest-own-npc][req:general/same-on-every-game:R3]")
{
    Scan();
    const auto old = awayActors.actors.at(kInnkeeper).key;
    REQUIRE(awayActors.visible.at(kInnkeeper) == old);
    homeActors.population->clear();
    Scan();
    CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
    CHECK_FALSE(awayActors.visible.contains(kInnkeeper));
    CHECK_FALSE(awayActors.deleted.contains(kInnkeeper));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Ai));
    CHECK_FALSE(awayActors.StartModel(kOrgnar));
    awayActors.FinishModel(kOrgnar);
    Scan();
    CHECK(awayActors.hidden.contains(kOrgnar));

    SECTION("The host returns")
    {
        // Even a local engine move while hidden must lose to the new host observation.
        away.positions[kInnkeeper] = {hall, -3200, 114, 5};
        CHECK_FALSE(host.Actors().Status()->actors.contains(kInnkeeper));
        homeActors.population->push_back({kOrgnar, 31, Dressed({})});
        home.locations[31] = {hall, 150, 80, 10};
        Scan();
        REQUIRE(awayActors.loading.contains(kOrgnar));
        awayActors.FinishModel(kOrgnar);
        Scan();
        const auto next = awayActors.visible.at(kInnkeeper);
        CHECK(next.form == old.form);
        CHECK(next.body != old.body);
        CHECK(next.registration != old.registration);
        CHECK(away.positions.at(kInnkeeper) == home.locations.at(31));
        CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Render));
    }
    SECTION("Leave")
    {
        REQUIRE(guest.ReleaseWorld());
        CHECK_FALSE(awayActors.hidden.contains(kOrgnar));
        CHECK_FALSE(awayActors.deleted.contains(kInnkeeper));
    }
}

TEST_CASE_METHOD(Inn, "A resolved Chief keeps its pooled reference name on the Outlaw face through refresh",
                 "[copies][npc-choice][npc-name-pool][req:features/actors:E3][req:general/same-on-every-game:R5]")
{
    const bool placed = GENERATE(false, true);
    const bool pooled = GENERATE(false, true);
    constexpr uint32_t face = 0x3dee0;
    const uint32_t form = placed ? 0xd8c56 : kSummon;
    const auto id = NpcSubject(form);
    auto chief = Dressed({});
    chief.looks.base = face;
    chief.looks.name = "Bandit Chief";
    auto outlaw = chief.looks;
    outlaw.name = "Bandit Outlaw";
    awayActors.bases[face] = {outlaw};
    if (pooled)
        awayActors.names.emplace("bandit chief", "bandit chief");
    homeActors.population = std::vector<NpcObservation>{{form, 22, chief}};
    Scan();
    const auto& actor = awayActors.actors.at(id);
    const auto key = actor.key;
    REQUIRE(actor.npcBase == face);
    CHECK((key.form == form) == placed);
    CHECK(actor.looks.name == (pooled ? "bandit chief" : "Bandit Chief"));
    CHECK(actor.looks.race == chief.looks.race);
    CHECK(awayActors.bases.at(face).looks == outlaw);
    CHECK(guest.Actors().Status()->actors.at(id).ready);
    const auto count = awayActors.actors.size();
    awayActors.changes.push_back({key, key});
    awayActors.calls.clear();
    Scan();
    CHECK(awayActors.actors.size() == count);
    CHECK(awayActors.actors.at(id).key == key);
    CHECK(std::ranges::count(awayActors.calls, BuildStep::Appearance) == 0);
    // A stores-text quest alias can clear a custom name without touching the base.
    awayActors.actors.at(id).looks.name.clear();
    awayActors.changes.push_back({key, key});
    Scan();
    CHECK(awayActors.actors.at(id).looks.name == (pooled ? "bandit chief" : "Bandit Chief"));
    REQUIRE(guest.ReleaseWorld());
    CHECK(awayActors.bases.contains(face));
    CHECK(awayActors.deleted.contains(id) == !placed);
}

TEST_CASE_METHOD(Inn, "Onmund's saved attributes leave his dialogue base in place",
                 "[copies][npc-choice][req:features/actors:E3]")
{
    constexpr uint32_t onmund = 0x1c194;
    auto actor = Dressed({});
    actor.looks.base = onmund;
    actor.looks.name = "Onmund";
    actor.state.health = {335, 5, 301};
    awayActors.bases[onmund] = {actor.looks};
    homeActors.population = std::vector<NpcObservation>{{kSummon, 22, actor}};
    Scan();
    const auto& seen = awayActors.actors.at(NpcSubject(kSummon));
    CHECK(seen.npcBase == onmund);
    CHECK(seen.looks.name == "Onmund");
    CHECK(seen.state.health == actor.state.health);
    CHECK(awayActors.bases.size() == 1);
}

TEST_CASE_METHOD(Inn, "A matching guard keeps its resolved level multiplier across adoption",
                 "[copies][npc-choice][copy-level][req:features/actors:E1][req:general/same-on-every-game:R5]")
{
    constexpr uint32_t face = 0x3dee0, resolved = 0xff000f00;
    auto guardActor = Dressed({});
    guardActor.looks.base = face;
    guardActor.looks.name = "Whiterun Guard";
    guardActor.state.level = 44;
    awayActors.bases[face] = {guardActor.looks, 1};
    awayActors.bases[resolved] = {guardActor.looks, 1000};
    awayActors.placedBase[kOrgnar] = resolved;
    homeActors.population->front().actor = guardActor;
    Scan();
    const auto& seen = awayActors.actors.at(kInnkeeper);
    CHECK(seen.npcBase == resolved);
    CHECK(seen.state.level == 44);
    CHECK(awayActors.bases.at(seen.npcBase).looks.base == face);
    CHECK(awayActors.bases.at(seen.npcBase).level == 1000);
    CHECK(awayActors.bases.at(face).level == 1);
}

TEST_CASE_METHOD(Inn, "A rerolled placed predator takes the host's wolf on a disposable leveled base every time",
                 "[copies][npc-choice][copy-level][req:features/actors:E2][req:general/same-on-every-game:R5]")
{
    constexpr uint32_t wolf = 0x23abe, ice = 0x23ab7, resolved = 0xff000f00, placed = 0xdc8e3;
    constexpr SubjectId id{placed};
    auto owner = Dressed({});
    owner.looks.base = wolf;
    owner.looks.name = "Wolf";
    auto local = owner.looks;
    local.base = ice;
    local.name = "Ice Wolf";
    awayActors.bases[wolf] = {owner.looks};
    awayActors.bases[ice] = awayActors.bases[resolved] = {local};
    awayActors.placedBase[placed] = resolved;
    homeActors.population = std::vector<NpcObservation>{{placed, 22, owner}};
    Scan();
    auto& actor = awayActors.actors.at(id);
    REQUIRE(actor.npcBase >= 0xff000000);
    CHECK(actor.npcBase != resolved);
    CHECK(awayActors.bases.at(actor.npcBase).looks.base == wolf);
    const auto before = actor.key;
    // 36460 destroys whatever base is attached before installing the local roll.
    awayActors.bases.erase(actor.npcBase);
    actor.npcBase = resolved;
    actor.looks = local;
    awayActors.changes.push_back({before, before});
    Scan();
    REQUIRE(awayActors.bases.contains(wolf));
    REQUIRE(actor.npcBase >= 0xff000000);
    CHECK(awayActors.bases.at(actor.npcBase).looks.base == wolf);
    CHECK(actor.key.form == placed);
    CHECK(actor.key.registration == before.registration);
    CHECK(actor.looks.name == "Wolf");

    // A later host roll on this same reference supersedes the repaired pick.
    auto& rerolled = *homeActors.population->front().actor;
    rerolled.looks = local;
    rerolled.state.level = 44;
    Scan();
    const auto& next = awayActors.actors.at(id);
    CHECK(next.key.form == placed);
    CHECK(next.key.registration == before.registration);
    CHECK(next.npcBase >= 0xff000000);
    CHECK(awayActors.bases.at(next.npcBase).looks.base == ice);
    CHECK(next.looks.name == "Ice Wolf");
    CHECK(next.state.level == rerolled.state.level);
}

TEST_CASE_METHOD(Inn, "A leveled placed copy whose queued 3D load was in flight reloads its model for the host's pick",
                 "[copies][npc-choice][copy-level][req:features/actors:E2][req:general/same-on-every-game:R5]")
{
    constexpr uint32_t hare = 0x6dc9d, wolf = 0x23abe, resolved = 0xff000f00, placed = 0x105987;
    constexpr SubjectId id{placed};
    auto owner = Dressed({});
    owner.looks.base = hare;
    owner.looks.name = "Rabbit";
    auto local = owner.looks;
    local.base = wolf;
    local.name = "Wolf";
    awayActors.bases[hare] = {owner.looks};
    awayActors.bases[wolf] = awayActors.bases[resolved] = {local};
    awayActors.placedBase[placed] = resolved;
    // The guest's cell load starts a QueuedCharacter job for its local Wolf roll before the host's Hare pick arrives.
    awayActors.guest = false;
    REQUIRE(awayActors.StartModel(placed));
    awayActors.guest = true;
    SECTION("Finish removed the handle but left the queued byte on an actor with a model")
    {
        awayActors.FinishModel(placed);
        Scan();
        awayActors.queuedByte.insert(placed);
        REQUIRE_FALSE(awayActors.loading.contains(placed));
        REQUIRE(awayActors.modelBase.at(placed) == wolf);
        homeActors.population = std::vector<NpcObservation>{{placed, 22, owner}};
        Scan();
        CHECK(awayActors.modelBase.at(placed) == hare);
    }
    SECTION("End attaches the old model after the host pick")
    {
        homeActors.population = std::vector<NpcObservation>{{placed, 22, owner}};
        Scan();
        REQUIRE(awayActors.actors.contains(id));
        CHECK(awayActors.actors.at(id).looks.base == hare);
        awayActors.FinishModel(placed);
        Scan();
        REQUIRE(awayActors.loading.contains(placed));
        awayActors.FinishModel(placed);
        Scan();
        REQUIRE(awayActors.modelBase.contains(placed));
        CHECK(awayActors.modelBase.at(placed) == hare);
    }
}

TEST_CASE_METHOD(Inn, "A reference in a generated exterior cell waits for the guest grid and lands at the host spot",
                 "[copies][guest-own-npc][req:features/actors:E6][req:general/arriving-later:R1]")
{
    constexpr auto cell = GeneratedCell(0x3c, 1, -2);
    constexpr Location summit{cell, 4196, -8190, 100};
    awayActors.unavailable.insert(kOrgnar);
    home.locations[22] = summit;
    Scan();
    CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
    REQUIRE(guest.Movement().Current(kInnkeeper));
    CHECK(guest.Movement().Current(kInnkeeper)->latest.place == summit);
    awayActors.unavailable.clear();
    Scan();
    CHECK(away.positions.at(kInnkeeper) == summit);
    CHECK(awayActors.visible.at(kInnkeeper).form == kOrgnar);
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), awayActors.visible.at(kInnkeeper), true, Activity::Ai));
}

TEST_CASE_METHOD(Inn, "A player catching up from a detached cell lands before the new model is visible",
                 "[copies][copy-step][req:features/actors:E6][req:general/arriving-later:R6]")
{
    awayActors.player = Dressed(second);
    away.player = Location{hall, 90, 100, 0};
    Scan();
    auto& copy = homeActors.actors.at(second.actor);
    const auto original = copy.key;
    REQUIRE(home.positions.at(second.actor).cell == hall);
    copy.key.model = 0;
    homeActors.visible.erase(second.actor);
    host.Actors().Changed({original, copy.key});
    away.player = Location{GeneratedCell(0x3c, 3, 0), 16084, 100, 0};
    Scan();
    CHECK(home.positions.at(second.actor) == *away.player);
    CHECK_FALSE(homeActors.visible.contains(second.actor));
    const auto unloaded = copy.key;
    homeActors.Rebuild(second.actor);
    copy.key.model = original.model + 1;
    host.Actors().Changed({unloaded, copy.key});
    Scan();
    CHECK(homeActors.visible.at(second.actor) == copy.key);
    CHECK(copy.key.registration == original.registration);
    CHECK(copy.looks.tints == awayActors.player->looks.tints);
    CHECK(home.positions.at(second.actor) == *away.player);
}

TEST_CASE_METHOD(Inn, "A retired placed actor can unload without a guest hold and reappear at its new host position",
                 "[copies][placed-identity][req:features/actors:E6][req:features/actors:E7]")
{
    Scan();
    const auto old = awayActors.actors.at(kInnkeeper).key;
    homeActors.departures[22] = {false, Location{SubjectId{0x9a26}, 48000, -110, 70}};
    homeActors.population->clear();
    Scan();
    CHECK_FALSE(guest.Actors().Status()->actors.contains(kInnkeeper));
    CHECK_FALSE(awayActors.questTargets.contains(kOrgnar));
    CHECK(awayActors.hidden.contains(kOrgnar));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Script));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Ai));
    CHECK_FALSE(awayActors.StartModel(kOrgnar));
    awayActors.FinishModel(kOrgnar);
    Scan();

    // A cell unload can collect the unowned reference. The host doesn't wait for this grid.
    awayActors.unavailable.insert(kOrgnar);
    homeActors.population->push_back({kOrgnar, 31, Dressed({})});
    home.locations[31] = {hall, 200, 100, 0};
    Scan();
    CHECK_FALSE(awayActors.visible.contains(kInnkeeper));
    CHECK_FALSE(awayActors.actors.contains(kInnkeeper));
    awayActors.unavailable.clear();
    Scan();
    awayActors.FinishModel(kOrgnar);
    Scan();
    const auto fresh = awayActors.visible.at(kInnkeeper);
    CHECK(fresh.form == old.form);
    CHECK(fresh.body != old.body);
    CHECK(fresh.registration != old.registration);
    CHECK(away.positions.at(kInnkeeper) == home.locations.at(31));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Render));
    REQUIRE(guest.ReleaseWorld());
    CHECK_FALSE(awayActors.deleted.contains(kInnkeeper));
}

TEST_CASE_METHOD(Inn, "A host disable or deletion hides the placed actor without deleting the guest's reference",
                 "[copies][placed-identity][req:general/same-on-every-game:R4]")
{
    Scan();
    homeActors.departures[22] = {.disabled = true};
    homeActors.population->clear();
    Scan();
    CHECK(awayActors.disabled.contains(kOrgnar));
    CHECK_FALSE(awayActors.StartModel(kOrgnar));
    awayActors.FinishModel(kOrgnar);
    Scan();
    CHECK_FALSE(awayActors.visible.contains(kInnkeeper));
    SECTION("The host enables it")
    {
        homeActors.population->push_back({kOrgnar, 22, Dressed({})});
        Scan();
        awayActors.FinishModel(kOrgnar);
        Scan();
        CHECK(awayActors.visible.at(kInnkeeper).form == kOrgnar);
        CHECK_FALSE(awayActors.disabled.contains(kOrgnar));
    }
    SECTION("Leaving does not enable it")
    {
        REQUIRE(guest.ReleaseWorld());
        CHECK(awayActors.disabled.contains(kOrgnar));
    }
    CHECK_FALSE(awayActors.deleted.contains(kInnkeeper));
}

TEST_CASE_METHOD(Inn, "An NPC whose face the guest's game made differently still runs its owner's package",
                 "[ai][copies][req:general/same-on-every-game:R1]")
{
    // A fox's base on the guest held generated face values, the host's the unset ones (golden-claw, 2026-12-17).
    constexpr uint32_t package = 0x10d485;
    auto& source = *homeActors.population->front().actor;
    source.state.package = package;
    auto own = source.looks;
    own.face.sliders.fill(0.5F);
    awayActors.bases[source.looks.base].looks = own;
    Scan();
    REQUIRE(awayActors.actors.contains(kInnkeeper));
    const auto& copy = awayActors.actors.at(kInnkeeper);
    REQUIRE(copy.npcBase == source.looks.base);
    CHECK(copy.looks.face != source.looks.face);
    CHECK(copy.state.package == package);
    CHECK(guest.Actors().Status()->actors.at(kInnkeeper).ready);
}

TEST_CASE_METHOD(Inn, "The copy reads the owner's scene and package without starting a local scene or breaking a save",
                 "[ai][scene][copies][scene-clear][req:general/same-on-every-game:R1]")
{
    constexpr uint32_t scene = 0xc791a, package = 0x10ff42;
    Scan();
    auto& sourceState = homeActors.population->front().actor->state;
    const auto& copy = awayActors.actors.at(kInnkeeper);
    auto& stored = awayActors.storedPackage[kInnkeeper];
    stored = {package, 0x1234}; // ExtraPackage can outlive the running package.
    sourceState.scene = scene;
    sourceState.package = package;
    Scan();
    CHECK(copy.state.scene == scene);
    CHECK(awayActors.CurrentScene(kInnkeeper) == scene);
    CHECK(host.Actors().Status()->packageChanges == 1);
    CHECK(host.Actors().Status()->packageOnly == 0);
    CHECK(copy.state.package == package);
    CHECK(awayActors.localScene[kInnkeeper] == 0);
    sourceState.scene = 0xc791b; // A replacement has already started when the first scene's end is observed.
    Scan();
    CHECK(awayActors.CurrentScene(kInnkeeper) == 0xc791b);
    CHECK(copy.state.package == package);
    sourceState.scene = 0;
    Scan();
    CHECK(copy.state.scene == 0);
    CHECK(awayActors.CurrentScene(kInnkeeper) == 0);
    CHECK(copy.state.package == package);
    CHECK(awayActors.localScene[kInnkeeper] == 0);
    sourceState.package = 0;
    Scan();
    CHECK(copy.state.package == 0);
    CHECK(host.Actors().Status()->packageChanges == 2);
    CHECK(host.Actors().Status()->packageOnly == 1);
    Scan();
    CHECK(host.Actors().Status()->packageChanges == 2);
    CHECK(stored.first == package);
    CHECK(stored.second == 0x1234);
    CHECK(awayActors.CanSavePackage(kInnkeeper));
    CHECK(guest.Actors().Status()->actors.at(kInnkeeper).ready);
}

TEST_CASE_METHOD(PlaybackGames, "A forced greeting on the host keeps its guest actor in the host's scene",
                 "[ai][scene][copies][req:party/who-the-player-is:R6]")
{
    auto visitor = Dressed(second);
    guest.Actors().Report(visitor);
    Frames(12);
    REQUIRE(homeActors.created.at(second.actor) == CopyKind::Player);
    homeActors.localScene[second.actor] = 0xc791a;
    CHECK(homeActors.CurrentScene(second.actor) == 0xc791a);
    visitor.state.scene = 0x1000;
    visitor.state.health.current -= 1.f;
    guest.Actors().Report(visitor);
    Frames(8);
    CHECK(homeActors.actors.at(second.actor).state.health == visitor.state.health);
    CHECK(homeActors.CurrentScene(second.actor) == 0xc791a);
    homeActors.localScene[second.actor] = 0;
    CHECK(homeActors.CurrentScene(second.actor) == 0);
}

TEST_CASE_METHOD(Inn, "A conditional alias fill skips a guest player's copy as a scene spectator",
                 "[ai][scene][copies][quests][req:party/who-the-player-is:R6]")
{
    constexpr uint32_t spectatorScene = 0x50CE6;
    constexpr uint32_t kBystanderForm = 0x13487;
    constexpr SubjectId kBystander{kBystanderForm};

    awayActors.player = Dressed(second);
    Scan();
    REQUIRE(homeActors.created.at(second.actor) == CopyKind::Player);

    // Host kills the nearby NPC (as in WIDragonKilled 0x50CE3), leaving only the host's own player and the guest's
    // copy nearby. Conditional/closest-match alias fill (25160) must skip both players and cast no spectator.
    homeActors.Kill(kOrgnar);
    Scan();
    const std::array soloCandidates{first.actor, kInnkeeper, second.actor};
    CHECK(homeActors.FillConditionalScene(spectatorScene, first.actor, soloCandidates) == SubjectId{});
    CHECK(homeActors.CurrentScene(second.actor) == 0);

    // When a real living NPC bystander is present, the same fill skips both players and casts the NPC.
    homeActors.population->push_back({kBystanderForm, 23, Dressed({})});
    Scan();
    const std::array withBystander{first.actor, second.actor, kBystander};
    CHECK(homeActors.FillConditionalScene(spectatorScene, first.actor, withBystander) == kBystander);
    CHECK(homeActors.CurrentScene(second.actor) == 0);
    CHECK(homeActors.localScene[kBystander] == spectatorScene);
}

TEST_CASE_METHOD(Inn, "Race previews stay private and the latest finished face waits for a save",
                 "[copies][copy-looks][req:general/same-on-every-game:R4]")
{
    awayActors.player = Dressed(second);
    Scan();
    auto& owner = awayActors.player->looks;
    const auto& copy = homeActors.actors.at(second.actor);
    const auto registration = copy.key.registration;
    const auto before = copy.looks;
    homeActors.calls.clear();
    awayActors.raceMenu = true;
    owner.race = 0x13745;
    Scan();
    owner.race = 0x13741;
    owner.weight = 0.f;
    owner.tints.front().Alpha = 1.f;
    Scan();
    CHECK(copy.looks == before);
    CHECK(std::ranges::count(homeActors.calls, BuildStep::Appearance) == 0);
    awayActors.raceMenu = false;
    Scan();
    CHECK(copy.looks == owner);
    CHECK(std::ranges::count(homeActors.calls, BuildStep::Appearance) == 1);

    const auto painted = copy.looks;
    homeActors.saving = true;
    owner.face.sliders[2] = .2f;
    owner.weight = 25.f;
    owner.tints.clear();
    Scan();
    REQUIRE(copy.looks == painted);
    CHECK(std::ranges::count(homeActors.calls, BuildStep::Appearance) == 2);
    homeActors.saving = false;
    Scan();
    CHECK(copy.looks == owner);
    CHECK(copy.key.registration == registration);
    CHECK(std::ranges::count(homeActors.calls, BuildStep::Appearance) == 3);
}

TEST_CASE_METHOD(Inn, "A quest name and a silent script rename stay on one guard reference",
                 "[names][copies][actor-state][req:features/actors:E3]")
{
    constexpr uint32_t base = 0x3dee0, other = 0xd8c56;
    auto guardReport = Dressed({});
    guardReport.looks.base = base;
    guardReport.looks.name = "Whiterun Guard";
    awayActors.bases[base] = {guardReport.looks};
    homeActors.population->front().actor = guardReport;
    homeActors.population->push_back({other, 23, guardReport});
    home.locations[23] = {hall, 200};
    Scan();
    const auto key = awayActors.actors.at(kInnkeeper).key;
    auto& name = homeActors.population->front().actor->looks.name;
    CHECK(awayActors.actors.at(kInnkeeper).looks.name == "Whiterun Guard");
    // Alias acquired and cleared, then SKSE SetDisplayName. None needs a change event.
    for (const auto* text : {"Suspicious Guard", "Whiterun Guard", "Captain"})
    {
        name = text;
        Scan();
        const auto& copy = awayActors.actors.at(kInnkeeper);
        CHECK(copy.key == key);
        CHECK(copy.looks.name == name);
        CHECK(awayActors.bases.at(base).looks.name == "Whiterun Guard");
        CHECK(awayActors.actors.at(NpcSubject(other)).looks.name == "Whiterun Guard");
    }
}

TEST_CASE_METHOD(Inn, "A transferred quest message can no longer hide the host clearing that alias",
                 "[names][copies][req:features/actors:E3][req:general/arriving-later:R5]")
{
    auto& owner = *homeActors.population->front().actor;
    awayActors.bases[owner.looks.base] = {owner.looks};
    const auto before = owner.looks.name;
    owner.looks.name = "Suspicious Guard";
    awayActors.aliasMessages[kOrgnar] = owner.looks.name;
    Scan();
    auto& copy = awayActors.actors.at(kInnkeeper);
    REQUIRE(copy.looks.name == "Suspicious Guard");
    owner.looks.name = before;
    Scan();
    CHECK(copy.looks.name == before);
    CHECK_FALSE(awayActors.customNames.contains(copy.key.registration));
    awayActors.ClearCachedName(copy);
    REQUIRE(copy.looks.name == "Suspicious Guard");
    Scan();
    CHECK(copy.looks.name == before);
    CHECK(awayActors.aliasMessages.at(kOrgnar) == "Suspicious Guard");
    CHECK(awayActors.bases.at(owner.looks.base).looks.name == before);
}

namespace
{
constexpr uint32_t kTamriel = 0x3c;
constexpr uint32_t kDragonRef = 0x43788;
constexpr SubjectId kDragon{kDragonRef};
constexpr uint32_t kPeakForm = 0x9747;
constexpr SubjectId kPeak{kPeakForm};

// The vision's dragon flies high: Skyrim keeps it in Tamriel's sky cell, a generated cell read as grid (0,0).
struct Sky : PlaybackGames
{
    void Scan()
    {
        now += 160;
        Frames(12);
    }
    void Fly(float aX, float aY, float aZ, std::optional<CellName> aUnder)
    {
        home.flying[22] = {{0xff000a15, kTamriel, Grid{0, 0}}, aUnder};
        home.locations[22] = {SubjectId{}, aX, aY, aZ};
    }
    Sky()
    {
        // Grid (0,0) is far from the guest.
        away.unloaded.insert(GeneratedCell(kTamriel, 0, 0));
        homeActors.population = std::vector<NpcObservation>{{kDragonRef, 22, Dressed({})}};
    }
};
} // namespace

TEST_CASE_METHOD(Sky, "A dragon in its worldspace's sky cell is named by the cell under it and shows on time",
                 "[copies][spawn-loading][cells][req:general/arriving-later:R6]")
{
    const auto& copies = guest.Actors();
    SECTION("It lands in the cell it flew over: no cell change")
    {
        Fly(60417, -49773, 36413, CellName{kPeakForm, kTamriel, Grid{14, -13}});
        Scan();
        now += 1000;
        Scan();
        REQUIRE(away.positions.contains(kDragon));
        CHECK(away.positions.at(kDragon).cell == kPeak);
        CHECK(away.positions.at(kDragon).z == 36413);
        CHECK(awayActors.visible.contains(kDragon));
        CHECK(copies.Waiting().timeouts == 0);
        home.flying.erase(22);
        home.locations[22] = {kPeak, 59518, -49938, 35424};
        Scan();
        CHECK(away.positions.at(kDragon) == home.locations[22]);
        CHECK(copies.Waiting().timeouts == 0);
    }
    SECTION("It crosses a grid border in flight: the copy follows as any NPC")
    {
        Fly(61430, -49773, 36413, std::nullopt);
        Scan();
        REQUIRE(away.positions.contains(kDragon));
        CHECK(away.positions.at(kDragon).cell == GeneratedCell(kTamriel, 14, -13));
        Fly(61450, -49773, 36413, std::nullopt);
        Scan();
        CHECK(away.positions.at(kDragon).x > 61430);
        for (int i = 0; i < 3; ++i)
        {
            now += 50;
            Frames(2);
        }
        CHECK(away.positions.at(kDragon).cell == GeneratedCell(kTamriel, 15, -13));
        CHECK(away.positions.at(kDragon).x == 61450);
        CHECK(copies.Waiting().timeouts == 0);
    }
    SECTION("A guest without that grid attached gets no destination")
    {
        away.unloaded.insert(kPeak);
        Fly(60417, -49773, 36413, CellName{kPeakForm, kTamriel, Grid{14, -13}});
        Scan();
        CHECK((!away.positions.contains(kDragon) || away.positions.at(kDragon).cell != kPeak));
        PlayFor(1000);
        Scan();
        CHECK(copies.Waiting().timeouts == 1);
    }
}
