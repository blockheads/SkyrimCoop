#include <copy/rules/Population.h>
#include <fake/ConversationGames.h>
#include <fake/RideGames.h>
#include <fake/SaveGames.h>
#include <fake/TravelGames.h>
#include <game/GameInput.h>
#include <join/rules/CoSaveFiles.h>
#include <scripts/DirectTypes.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t kPlaced = 0xa2c94;
constexpr uint32_t kCreated = 0xff001234;
constexpr uint32_t kDog = 0x109487;

FollowerEvent Order(const Companion& aMember, FollowerWrite aWhat, PlayerId aPlayer, ActorLife aBody)
{
    return {aMember.ref.form, aMember.ref.handle, aWhat, {ActionId{1}, aMember.body, aPlayer, aBody}};
}

void Procedure(Game& aGame, const Companion& aNpc)
{
    aGame.FollowerChanged({aNpc.ref.form, aNpc.ref.handle, FollowerWrite::StartProcedure, {}, aNpc.package});
}

Companion& StableHorse(RideGames& aGames)
{
    auto& horse = aGames.home.followers.Horse(711, bay);
    auto report = Dressed(bay);
    report.state.mountOwner = 0x777;
    aGames.home.actors.population =
        std::vector<NpcObservation>{{711, horse.ref.handle, report}, {712, 713, Dressed(grey)}};
    aGames.now += 200;
    aGames.Frame(8);
    return horse;
}
} // namespace

TEST_CASE_METHOD(ConversationGames, "The picked line alone cannot override Skyrim's refusal of a second follower",
                 "[dialogue][followers][req:features/followers:R1]")
{
    auto& npc = home.followers.Add(kPlaced, guard);
    npc.teammate = false;
    Procedure(host, home.followers.Add(kCreated, {NpcSubject(kCreated), LifeId{1}}));
    home.menu.reading.lines = {{ana, {10, 11, 12, "Follow me."}}, {ben, {10, 13, 12, "Follow me."}}};
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    const auto picked = home.menu.picks.front();
    REQUIRE(picked.player == ben);
    REQUIRE(picked.character == second);
    CHECK_FALSE(guest.game.Companions().FindMember(guard));
    // A mod that allows both makes the actual teammate write on the host.
    npc.teammate = true;
    GameInput input;
    input.playing = true;
    input.followerEvents.Post({kPlaced, npc.ref.handle, FollowerWrite::Recruit, picked});
    input.Deliver(host, true);
    Frame();
    REQUIRE(home.followers.targets.size() == 2);
    CHECK(home.followers.targets.at(kCreated).leader == 14);
    REQUIRE(guest.game.Companions().FindMember(guard));
    CHECK(guest.game.Companions().FindMember(guard)->leader == second);
    CHECK(guest.followers.reads == 0);
    CHECK(guest.followers.tracked.at(guard.actor) == guard);
    REQUIRE(host.Join(cy, {third}));
    Frame();
    REQUIRE(witness.game.Companions().FindMember(guard));
    CHECK(witness.game.Companions().FindMember(guard)->leader == second);
    // An unrelated player orders Wait and Follow, then the former leader dismisses it.
    npc.waiting = true;
    host.FollowerChanged(Order(npc, FollowerWrite::Wait, cy, third));
    Frame();
    CHECK_FALSE(home.followers.targets.contains(kPlaced));
    REQUIRE(guest.game.Companions().FindMember(guard));
    CHECK(guest.game.Companions().FindMember(guard)->waiting);
    npc.waiting = false;
    host.FollowerChanged(Order(npc, FollowerWrite::Follow, cy, third));
    Frame();
    REQUIRE(host.Companions().FindMember(guard));
    CHECK(host.Companions().FindMember(guard)->leader == third);
    npc.teammate = false;
    host.FollowerChanged(Order(npc, FollowerWrite::Dismiss, ben, second));
    Frame();
    CHECK_FALSE(guest.game.Companions().FindMember(guard));
    CHECK_FALSE(witness.game.Companions().FindMember(guard));
    CHECK_FALSE(witness.followers.tracked.contains(guard.actor));
    CHECK(home.followers.targets.size() == 1);
}

TEST_CASE_METHOD(TravelGames, "A guest presses one spawned dog once and takes no saved dog into the party",
                 "[followers][actors][req:general/once:R1][req:features/followers:R1]")
{
    auto& dog = home.followers.Add(kCreated, {}, kDog);
    dog.teammate = false;
    auto report = Dressed({});
    report.looks.base = kDog;
    home.copies.population = std::vector<NpcObservation>{{kCreated, dog.ref.handle, report}};
    away.followers.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
    away.copies.localModels.insert(kCreated);
    Frames(24);
    const auto id = NpcSubject(kCreated);
    REQUIRE(away.copies.actors.contains(id));
    CHECK(away.copies.created.at(id) == CopyKind::Created);
    const auto body = away.copies.actors.at(id).key.body;
    CHECK(away.copies.actors.at(id).key.form != kCreated);
    CHECK(host.Companions().Members().empty());
    GameInput input;
    input.playing = true;
    input.followerPresses.Post({second, body});
    input.replaced = true;
    input.Deliver(guest, true);
    Frames(4);
    CHECK(home.followers.activated.empty());
    input.replaced = false;
    input.followerPresses.Post({second, body});
    input.Deliver(guest, true);
    other.game.Companions().Press(thirdTraveler, body);
    Frames(6);
    REQUIRE(home.followers.activated.size() == 1);
    CHECK(home.followers.activated.front().first == dog.ref);
    CHECK(home.followers.activated.front().second == static_cast<uint32_t>(ben));
    CHECK(host.Companions().Members().empty());
    dog.teammate = true;
    // OnActivate's VM stack retains the activator even when the write arrives much later.
    now += 8000;
    auto event = Order(dog, FollowerWrite::Recruit, ben, second);
    event.world = world;
    host.FollowerChanged(event);
    Frames(4);
    REQUIRE(other.game.Companions().FindMember(body));
    CHECK(other.game.Companions().FindMember(body)->leader == second);
    CHECK(away.followers.activated.empty());
    CHECK(other.followers.activated.empty());
}

TEST_CASE_METHOD(TravelGames, "The guest's final destination carries only those coming, once and without retargeting",
                 "[travel][followers][req:features/followers:R4]")
{
    auto& ai = home.followers;
    auto& active = ai.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
    active.place = inn;
    auto& waiting = ai.Add(kCreated, {NpcSubject(kCreated), LifeId{1}});
    waiting.place = inn;
    waiting.waiting = true;
    Procedure(host, waiting);
    auto& landed = ai.Add(101, {});
    landed.place = cave; // already placed by vanilla
    Procedure(host, landed);
    ai.Horse(102, {}).place = inn;
    ai.scene.lastHorse = 102;
    host.FollowerChanged(Order(active, FollowerWrite::Recruit, cy, thirdTraveler));
    away.native.queue = QueuedMove{jail, 0, true};
    away.native.landing = cave;
    ai.loaded = false;
    Frames(20);
    Together(cave);
    CHECK(ai.moved.empty());
    ai.loaded = true;
    Frames(16);
    REQUIRE(ai.moved.size() == 1);
    CHECK(active.place.place.cell == cave.place.cell);
    CHECK(active.place != cave);
    CHECK(waiting.place == inn);
    CHECK(ai.scene.actors.at(102).place == inn);
    CHECK(ai.targets.at(kPlaced).leader == static_cast<uint32_t>(cy));
    CHECK_FALSE(ai.targets.contains(kCreated));
    CHECK(away.followers.moved.empty());
    CHECK(other.followers.moved.empty());
    away.native.markers.emplace(88, road);
    away.native.queue = QueuedMove{{}, 88};
    Frames(20);
    Together(road);
    CHECK(ai.scene.actors.at(102).place.space == road.space);
    CHECK(active.place.space == road.space);
    CHECK(active.place != road);
    CHECK(active.place != ai.scene.actors.at(102).place);
    CHECK(waiting.place == inn);
    CHECK(ai.moved.size() == 4);
}

TEST_CASE_METHOD(TravelGames, "A load door cannot drag a newly waiting follower or a replacement at the same form",
                 "[travel][followers][req:features/followers:R4]")
{
    auto& ai = home.followers;
    auto& firstNpc = ai.Add(kPlaced, {});
    auto& secondNpc = ai.Add(kCreated, {});
    Procedure(host, firstNpc);
    Procedure(host, secondNpc);
    away.native.loading = true;
    away.native.queue = QueuedMove{jail, 0, true};
    Frames(12);
    REQUIRE(home.native.Here() == jail);
    firstNpc.waiting = true;
    ++secondNpc.ref.handle;
    away.native.loading = false;
    Frames(20);
    CHECK(ai.moved.empty());
    CHECK(ai.missed.at(kCreated));
}

TEST_CASE_METHOD(TravelGames, "A story NPC follows the nearest player without joining the party",
                 "[story][followers][req:party/which-player:R2][req:party/who-the-player-is:R5]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kPlaced, {});
    npc.teammate = false;
    npc.target = 14;
    ai.places[ana].place.x = 150.f;
    ai.places[ben].place.x = 10.f;
    ai.places[cy].place.x = 40.f;
    Procedure(host, npc);
    Frames(4);
    REQUIRE(npc.target == static_cast<uint32_t>(ben));
    CHECK(host.Companions().Members().empty());
    CHECK(guest.Companions().Members().empty());
    REQUIRE(host.SavePoint());
    CHECK(host.SavePoint()->followers.empty());
    host.Leave(ben);
    Frames(4);
    CHECK(npc.target == static_cast<uint32_t>(cy));
    CHECK(ai.restarts.size() == 2);
    ++npc.package; // a new procedure has not asked for PlayerRef
    host.SetPlayer(cy, {thirdTraveler, false});
    Frames(4);
    CHECK_FALSE(ai.targets.contains(kPlaced));
    CHECK(ai.restarts.size() == 2);
}

TEST_CASE_METHOD(TravelGames, "A story Follow loses its last living target and picks again on revival",
                 "[story][followers][req:party/which-player:R3][req:party/which-player:R4]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kCreated, {});
    npc.teammate = false;
    npc.target = 14;
    ai.places[ana].place.x = 100.f;
    host.SetPlayer(cy, {thirdTraveler, false});
    Procedure(host, npc);
    Frames(4);
    CHECK(npc.target == static_cast<uint32_t>(ben));
    host.SetPlayer(ben, {second, false});
    Frames(4);
    CHECK(npc.target == 14);
    host.SetPlayer(ana, {first, false});
    Frames(4);
    CHECK(ai.targets.empty());
    host.SetPlayer(cy, {{thirdTraveler.actor, LifeId{8}}, true});
    Frames(4);
    CHECK(npc.target == static_cast<uint32_t>(cy));
    const auto restarts = ai.restarts.size();
    ++npc.ref.handle;
    now += 2000; // A replacement alone has no roster event. The pursuit check expires it.
    Frames(4);
    CHECK(ai.targets.empty());
    host.SetPlayer(ana, {{first.actor, LifeId{9}}, true});
    Frames(4);
    CHECK(ai.targets.empty());
    CHECK(ai.restarts.size() == restarts);
}

TEST_CASE_METHOD(TravelGames, "Changing leaders during combat waits for a safe restart and leaves an idle follower alone",
                 "[followers][death][req:features/followers:R2][req:features/followers:R3]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kCreated, {NpcSubject(kCreated), LifeId{1}});
    npc.combat = true;
    ai.sneaking.insert(ben);
    host.FollowerChanged(Order(npc, FollowerWrite::Follow, ben, second));
    Frames(4);
    CHECK(ai.targets.at(kCreated).sneaking);
    CHECK(ai.restarts.empty());
    npc.combat = false;
    Frames(70);
    CHECK(npc.target == static_cast<uint32_t>(ben));
    REQUIRE(ai.restarts.size() == 1);
    host.SetPlayer(ben, {second, false});
    Frames(18);
    CHECK(npc.target == 14);
    const auto saved = host.SavePoint();
    REQUIRE(saved);
    REQUIRE(saved->followers.size() == 1);
    CHECK(saved->followers.front().character == static_cast<CharacterId>(second.actor));
    host.SetPlayer(ben, {{second.actor, LifeId{8}}, true});
    Frames(18);
    CHECK(npc.target == static_cast<uint32_t>(ben));
    Frames(70);
    REQUIRE(ai.restarts.size() == 3);
    const auto reads = ai.reads;
    npc.target = 0; // Skyrim idles after catching up.
    for (int i = 0; i < 30; ++i)
    {
        now += 1000;
        Frames();
    }
    CHECK(ai.restarts.size() == 3);
    CHECK(ai.reads == reads);
}

TEST_CASE_METHOD(SaveGames, "An unavailable temporary follower and a placed one keep their character across a reload",
                 "[followers][death][join][req:features/followers:R3]")
{
    Arrive();
    auto& temporary = followers.Add(kCreated, {NpcSubject(kCreated), LifeId{1}});
    auto& placed = followers.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
    const auto previous = host.SavingRecords();
    REQUIRE(previous);
    for (const auto* actor : {&temporary, &placed})
        host.FollowerChanged(Order(*actor, FollowerWrite::Follow, ben, second));
    Frame(5);
    REQUIRE(host.SavingRecords() != previous);
    const auto original = temporary;
    followers.scene.actors.erase(kCreated);
    const auto save = SaveNow();
    const auto records = ReadRecords(save);
    REQUIRE(records);
    REQUIRE(records->followers.size() == 2);
    CHECK(records->followers.front().character == guestId);
    host.FollowerChanged(Order(placed, FollowerWrite::Follow, ana, first));
    Frame();
    REQUIRE(host.Load(rewindWorld, save));
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    auto replacement = original;
    ++replacement.ref.handle;
    replacement.target = 0;
    followers.scene.actors[kCreated] = replacement;
    homeActors.population = std::vector<NpcObservation>{{kCreated, replacement.ref.handle, Dressed({}), true}};
    now += 250;
    Frame(8);
    REQUIRE(followers.targets.size() == 2);
    CHECK(followers.targets.at(kCreated).leader == static_cast<uint32_t>(ben));
    CHECK(followers.targets.at(kPlaced).leader == static_cast<uint32_t>(ben));
}

TEST_CASE_METHOD(RideGames, "Only a confirmed driver adds an owned horse to the fast travel list",
                 "[followers][mounts][req:features/mounts:R4]")
{
    StableHorse(*this);
    Drive(benGame);
    JoinSeat(cyGame);
    const auto record = host.SavePoint();
    REQUIRE(record);
    REQUIRE(record->horses.size() == 1);
    CHECK(record->horses.front().form == 711);
    CHECK(record->horses.front().character == static_cast<CharacterId>(second.actor));
}

TEST_CASE_METHOD(TravelGames, "An unavailable destination ends its companion move with one diagnostic",
                 "[travel][followers][req:features/followers:R4]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kPlaced, {});
    npc.place = inn;
    Procedure(host, npc);
    ai.loaded = false;
    away.native.queue = QueuedMove{jail, 0, true};
    Frames(20);
    REQUIRE(home.native.Here() == jail);
    now += 6000;
    Frames(2);
    CHECK_FALSE(ai.missed.at(kPlaced));
    ai.loaded = true;
    Frames(16);
    CHECK(ai.moved.empty());
}

TEST_CASE("A guest's stable purchase reaches the other rider and its last ride survives a trip and a host load",
          "[mounts][followers][travel][join][req:features/mounts:R4][req:party/the-partys:R8]")
{
    RideGames games{inn, {{goldStack, 500}}};
    auto& host = games.host;
    auto& home = games.home;
    auto& buyer = games.benGame;
    const auto& ai = home.followers;
    auto& horse = StableHorse(games);
    horse.place = inn;
    horse.owned = false;
    REQUIRE(buyer.actors.actors.at(bay.actor).state.mountOwner == 0x777);

    // The stable fragment runs in Skyrim. Feed its two observable writes through the production paths.
    host.HostItems()->Charge(ben, kGold, 1000, {Operation::WorldScript});
    horse.owned = true;
    home.actors.population->front().actor->state.mountOwner = 0xdb1; // PlayerFaction
    games.now += 200;
    games.Frame(12);
    // Gold is rounded down for each of the three players.
    for (const auto id : {ana, ben, cy})
        CHECK(host.HostItems()->CountStack(id, goldStack) == 167);
    CHECK(host.HostItems()->QuantityFor(ben, kGold, {Operation::WorldScript}) == 501);
    REQUIRE(buyer.actors.actors.at(bay.actor).state.mountOwner == 0xdb1);
    CHECK(games.cyGame.actors.actors.at(bay.actor).state.mountOwner == 0xdb1);

    games.Drive(buyer);
    buyer.Dismount();
    games.Frame(12);
    buyer.travel.markers[88] = road;
    buyer.travel.queue = QueuedMove{{}, 88};
    games.Frame(32);
    REQUIRE(home.travel.Here() == road);
    REQUIRE(ai.moved.size() == 1);
    CHECK(horse.place.space == road.space);
    REQUIRE(host.Save());
    games.Frame(6);
    REQUIRE(host.Saving() == SaveResult::Writing);
    host.Files({home.files.key, home.files.saved});
    games.Frame(2);
    REQUIRE(host.Load(rewindWorld, home.files.saved));
    games.Frame(60);
    REQUIRE(buyer.game.Entry().phase == EntryPhase::Ready);
    const auto loaded = host.SavePoint();
    REQUIRE(loaded);
    REQUIRE(loaded->horses.size() == 1);
    CHECK(loaded->horses.front().form == 711);
    CHECK(loaded->horses.front().character == static_cast<CharacterId>(second.actor));
    // Neither a fresh ride nor the host's native last-horse slot is required after the load.
    REQUIRE_FALSE(ai.scene.lastHorse);
    home.travel.markers[89] = inn;
    home.travel.queue = QueuedMove{{}, 89};
    games.Frame(32);
    REQUIRE(ai.moved.size() == 2);
    CHECK(horse.place.place.cell == inn.place.cell);
}

TEST_CASE("A stolen horse is never recalled and a horse last ridden by two players moves once",
          "[followers][mounts][travel][req:features/mounts:R4]")
{
    RideGames games{inn};
    auto& ai = games.home.followers;
    auto& horse = StableHorse(games);
    horse.place = inn;
    horse.owned = false;
    games.Drive(games.benGame);
    games.benGame.Dismount();
    games.Frame(12);
    const auto before = games.host.SavePoint();
    REQUIRE(before);
    CHECK(before->horses.empty());
    horse.owned = true;
    ai.scene.lastHorse = 711;
    games.Drive(games.benGame);
    games.benGame.Dismount();
    games.Frame(12);
    const auto after = games.host.SavePoint();
    REQUIRE(after);
    CHECK(after->horses.size() == 2);
    games.home.travel.markers[31] = road;
    games.home.travel.queue = QueuedMove{{}, 31};
    games.Frame(32);
    REQUIRE(ai.moved.size() == 1);
    CHECK(horse.place.space == road.space);
}

TEST_CASE_METHOD(SaveGames, "A removed character loses its claims without stranding the rest of the save",
                 "[followers][join][req:features/followers:R3]")
{
    Arrive();
    auto saved = SaveNow();
    auto records = ReadRecords(saved);
    REQUIRE(records);
    records->followers = {{kPlaced, 0x41, guestId}, {kPlaced, 0x41, CharacterId{9999}}};
    records->horses = {{711, 0x41, CharacterId{9999}}};
    const auto patched = ProjectCoSave(saved.coSave, WriteRecords(*records));
    REQUIRE(patched);
    saved.coSave = *patched;
    REQUIRE(host.Load(rewindWorld, saved));
    Frame(32);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const auto next = host.SavePoint();
    REQUIRE(next);
    REQUIRE(next->followers.size() == 1);
    CHECK(next->followers.front().character == guestId);
    CHECK(next->horses.empty());
}

TEST_CASE_METHOD(TravelGames, "The existing census finds a mod teammate on load and wakes only on relevant changes",
                 "[followers][actors][req:features/followers:R2]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kCreated, {});
    home.copies.population = std::vector<NpcObservation>{{kCreated, npc.ref.handle, Dressed({}), true}};
    Frames(20);
    REQUIRE(ai.targets.at(kCreated).leader == 14);
    const auto id = NpcSubject(kCreated);
    REQUIRE(guest.Companions().Members().contains(id));
    const auto copy = away.copies.actors.at(id).key;
    REQUIRE(copy.form != kCreated);
    // The guest discovers the host save's temporary NPC only after the party copy exists.
    CHECK_FALSE(away.copies.StartModel(kCreated));
    away.copies.FinishModel(kCreated);
    Frames(70);
    CHECK(away.copies.hidden.contains(kCreated));
    CHECK(away.copies.actors.at(id).key == copy);
    CHECK(guest.Companions().Members().size() == 1);
    CHECK(ai.targets.size() == 1);
    const auto reads = ai.reads;
    home.copies.population->front().actor->state.health.current -= 5;
    Frames(30);
    CHECK(ai.reads == reads);
    npc.teammate = false;
    home.copies.population->front().teammate = false;
    Frames(20);
    CHECK_FALSE(ai.targets.contains(kCreated));
    CHECK(guest.Companions().Members().empty());
}

TEST_CASE_METHOD(RideGames, "A follower keeps its claim while its guest is away and recognizes a new seat",
                 "[followers][join][req:features/followers:R2][req:features/followers:R3]")
{
    auto& ai = home.followers;
    const auto& npc = ai.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
    host.Actors().Report(Dressed(npc.body));
    host.FollowerChanged(Order(npc, FollowerWrite::Recruit, ben, second));
    Frame(8);
    REQUIRE(npc.target == static_cast<uint32_t>(ben));
    host.Leave(ben);
    guests = {&cyGame};
    Frame(8);
    REQUIRE(npc.target == 14);
    const auto saved = host.SavePoint();
    REQUIRE(saved);
    REQUIRE(saved->followers.size() == 1);
    const auto returning = saved->followers.front().character;
    REQUIRE(returning == static_cast<CharacterId>(second.actor));
    const bool newOrder = GENERATE(false, true);
    if (newOrder)
    {
        host.FollowerChanged(Order(npc, FollowerWrite::Follow, cy, third));
        Frame(8);
        REQUIRE(npc.target == static_cast<uint32_t>(cy));
    }
    guests.push_back(&late);
    REQUIRE(host.Join(dan, {fourth}, {}, returning));
    late.game.Actors().Report(Dressed(fourth));
    Frame(10);
    CHECK(npc.target == static_cast<uint32_t>(newOrder ? cy : dan));
    REQUIRE(late.game.Companions().FindMember(npc.body));
    CHECK(late.game.Companions().FindMember(npc.body)->leader == (newOrder ? third : fourth));
}

TEST_CASE("The trade picker takes a follower's item once without changing who it follows",
          "[followers][items][dialogue][req:features/followers:R1][req:features/followers:R2][req:features/items:R1]")
{
    ConversationGames party{true};
    auto& home = party.home;
    auto& buyer = party.guest;
    auto& leader = party.witness;
    party.JoinThird();
    const ActorLife body{NpcSubject(kPlaced), LifeId{1}};
    auto& npc = home.followers.Add(kPlaced, body);
    home.copies.population = std::vector<NpcObservation>{{kPlaced, npc.ref.handle, Dressed(body), true}};
    party.Frame(10);
    party.host.FollowerChanged(Order(npc, FollowerWrite::Follow, cy, third));
    party.Frame();
    REQUIRE(home.followers.targets.at(kPlaced).leader == static_cast<uint32_t>(cy));

    const StackKey pick{ItemId{0xa}};
    const auto& buyerCopy = buyer.copies.actors.at(body.actor).key;
    const auto& leaderCopy = leader.copies.actors.at(body.actor).key;
    const HolderMenu firstMenu{buyerCopy.form, 97, true};
    const HolderMenu secondMenu{leaderCopy.form, 98, true};
    auto& inventory = home.holders.objects[kPlaced];
    inventory = {npc.ref.handle, {}, {{pick, 1}}, true};
    buyer.holders.objects[firstMenu.form] = {firstMenu.handle, {}, {}, true};
    leader.holders.objects[secondMenu.form] = {secondMenu.handle, {}, {}, true};
    buyer.Ask(body);
    party.Frame();
    REQUIRE(buyer.menu.screen.open);
    buyer.Press(DialogueAction::Pick, 1);
    party.Frame();
    REQUIRE(home.menu.picks.size() == 1);
    const auto cause = home.menu.picks.front();
    REQUIRE(cause.player == ben);
    REQUIRE(cause.character == second);
    REQUIRE(cause.info == 21);
    const auto vm = party.host.ScriptInput();
    REQUIRE(vm);
    vm->Open({world, cause, 1}, NativeTask::Inventory, kPlaced);
    party.Frame();
    CHECK(home.scripts.menus.empty());
    CHECK(leader.scripts.menus.empty());
    REQUIRE(buyer.scripts.menus == std::vector<ScriptMenu>{{ScriptOp::Inventory, second, body}});
    REQUIRE(buyer.scripts.targets.front() == buyerCopy);
    buyer.menu.screen.otherMenu = true;
    buyer.game.Holders().Use({firstMenu});
    party.Frame();
    CHECK_FALSE(buyer.menu.screen.open);
    CHECK(home.menu.reading.active);
    leader.game.Holders().Use({secondMenu});
    party.Frame();
    REQUIRE(buyer.holders.objects.at(firstMenu.form).items == Bag{{pick, 1}});
    REQUIRE(leader.holders.objects.at(secondMenu.form).items == Bag{{pick, 1}});
    buyer.game.Holders().Use({firstMenu, HolderMove{HolderActions::Take, {pick, 1}}});
    party.Frame(12);
    CHECK(inventory.items.empty());
    CHECK(home.holders.writes == 1);
    CHECK(leader.holders.objects.at(secondMenu.form).items.empty());
    CHECK(buyer.holders.objects.at(firstMenu.form).items.empty());
    CHECK(buyer.bag.bag.at(pick) == 1);
    CHECK_FALSE(home.bag.bag.contains(pick));
    CHECK_FALSE(leader.bag.bag.contains(pick));
    CHECK(party.host.HostItems()->CountStack(ben, pick) == 1);
    CHECK(home.followers.targets.at(kPlaced).leader == static_cast<uint32_t>(cy));

    home.menu.reading.lines = {{ben, {31, 34, 12, "Follow me."}}};
    buyer.menu.screen.otherMenu = false;
    party.Frame();
    REQUIRE(buyer.menu.screen.open);
    REQUIRE(buyer.menu.drawn.size() == 1);
    CHECK(home.menu.starts.size() == 1);
    buyer.Press(DialogueAction::Pick);
    party.Frame();
    REQUIRE(home.menu.picks.size() == 2);
    party.host.FollowerChanged({kPlaced, npc.ref.handle, FollowerWrite::Follow, home.menu.picks.back()});
    party.Frame();
    CHECK(home.followers.targets.at(kPlaced).leader == static_cast<uint32_t>(ben));
    REQUIRE(leader.game.Companions().FindMember(body));
    CHECK(leader.game.Companions().FindMember(body)->leader == second);
}

TEST_CASE("Hosting keeps the temporary follower already in the player's world",
          "[followers][actors][req:party/the-partys:R9][req:general/arriving-later:R1]")
{
    FakeInventory inventory;
    FakeCopies actors;
    FakeFollowers ai;
    const auto& npc = ai.Add(kCreated, {});
    actors.population = std::vector<NpcObservation>{{kCreated, npc.ref.handle, Dressed({}), true}};
    Game game{world, ana, ana, first, {.inventory = inventory, .copies = &actors, .followers = &ai}};
    REQUIRE(game.Join(ana, {first}));
    for (uint64_t frame = 1; frame <= 12; ++frame)
    {
        game.UpdateAt(frame * 50);
        game.BetweenFrames();
    }
    const auto id = NpcSubject(kCreated);
    REQUIRE(game.Companions().Members().contains(id));
    CHECK(ai.targets.at(kCreated).leader == 14);
    CHECK(game.Actors().Status()->actors.at(id).record.owner == ana);
    CHECK_FALSE(actors.actors.contains(id));
    CHECK_FALSE(actors.deleted.contains(id));
}

TEST_CASE_METHOD(RideGames, "A stable's horse changes hands for a nearby guest and a later visitor, including no owner",
                 "[world][ownership][mounts][req:party/the-partys:R8]")
{
    StableHorse(*this);
    auto& horse = home.actors.population->front().actor->state;
    REQUIRE(benGame.actors.actors.at(bay.actor).state.mountOwner == 0x777);
    horse.mountOwner = 0xdb1;
    now += 200;
    Frame(12);
    REQUIRE(benGame.actors.actors.at(bay.actor).state.mountOwner == 0xdb1);
    late.actors.unavailable.insert(711);
    guests.push_back(&late);
    REQUIRE(host.Join(dan, {fourth}));
    Frame(12);
    REQUIRE_FALSE(late.actors.actors.contains(bay.actor));
    late.actors.unavailable.clear();
    Frame(16);
    CHECK(late.actors.actors.at(bay.actor).state.mountOwner == 0xdb1);

    horse.mountOwner = 0;
    now += 200;
    Frame(12);
    for (const auto* visitor : guests)
        CHECK(visitor->actors.actors.at(bay.actor).state.mountOwner == 0);
}
