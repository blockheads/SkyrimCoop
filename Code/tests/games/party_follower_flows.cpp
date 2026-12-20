#include <copy/rules/Population.h>
#include <fake/ConversationGames.h>
#include <fake/FightGames.h>
#include <fake/FixtureGame.h>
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

TEST_CASE_METHOD(ConversationGames, "All three players see the same order and a guest can stop the host's follower",
                 "[dialogue][followers][req:party/the-partys:R9][req:features/dialogue:R4]")
{
    JoinThird();
    auto& npc = home.followers.Add(kPlaced, guard);
    host.FollowerChanged(Order(npc, FollowerWrite::Follow, ana, first));
    Frame();
    REQUIRE(guest.game.Companions().FindMember(guard));
    REQUIRE(guest.game.Companions().FindMember(guard)->leader == first);

    home.menu.reading.lines = {{ana, {10, 11, 12, "Wait here."}},
                               {ben, {10, 13, 12, "Wait here."}},
                               {cy, {10, 15, 12, "Wait here."}}};
    for (auto* side : {&home, &guest, &witness})
        side->Ask();
    Frame();
    REQUIRE(home.menu.starts.size() == 1);
    for (const auto* side : {&home, &guest, &witness})
    {
        REQUIRE(side->menu.screen.open);
        REQUIRE(side->menu.drawn.size() == 1);
        CHECK(side->menu.drawn.front().line.text == "Wait here.");
        CHECK(side->menu.drawn.front().eligible == std::vector<PlayerId>{ana, ben, cy});
    }
    witness.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    const auto& order = home.menu.picks.front();
    REQUIRE(order.player == cy);
    CHECK(order.info == 15);
    npc.waiting = true;
    host.FollowerChanged({kPlaced, npc.ref.handle, FollowerWrite::Wait, order});
    Frame();
    CHECK_FALSE(home.followers.targets.contains(kPlaced));
    for (auto* side : {&home, &guest, &witness})
    {
        const auto* follower = side->game.Companions().FindMember(guard);
        REQUIRE(follower);
        CHECK(follower->waiting);
    }
}

TEST_CASE("A guest hires a follower from both purses and a host load restores the paid hire",
          "[dialogue][followers][join][req:party/party-payment:R4][req:features/followers:R3]")
{
    FakeConversation talk, mirror;
    SaveGames games{{.dialogue = &talk}, {.dialogue = &mirror}};
    games.brought.bag[goldStack] = 9;
    games.Arrive();
    REQUIRE(games.homeBag.CountStack(goldStack) == 12);
    REQUIRE(games.awayBag.CountStack(goldStack) == 9);
    const ActorLife body{NpcSubject(kPlaced), LifeId{1}};
    auto& npc = games.followers.Add(kPlaced, body);
    npc.teammate = false;
    games.host.Actors().Report(Dressed(body));
    games.Frame(8);
    talk.reading.lines = {{ben, {10, 13, 12, "Hire for 16 gold"}}};
    // Supply the hire fragment's calls only for a line the host actually runs.
    talk.onSay = [&](const LineCause& line) {
        REQUIRE(line.player == ben);
        REQUIRE(line.speaker == body);
        REQUIRE(line.info == 13);
        const auto vm = games.host.ScriptInput();
        const ScriptInvocation fragment{vm->View(), {world, line}};
        constexpr auto gold = static_cast<uint32_t>(kGold);
        const auto count = fragment.Plan({{"ObjectReference", "GetItemCount"}, 0x14, gold});
        REQUIRE(count.answer == 21);
        const auto price = fragment.Plan({{"ObjectReference", "RemoveItem"}, 0x14, gold});
        REQUIRE(price.debit);
        vm->Removed(price.cause, kGold, 16);
        npc.teammate = true;
        games.host.FollowerChanged({kPlaced, npc.ref.handle, FollowerWrite::Recruit, line});
    };
    auto& dialog = games.guest.Conversations();
    dialog.Vote({DialogueAction::Talk, second, body});
    games.Frame(6);
    REQUIRE(mirror.screen.open);
    REQUIRE(mirror.drawn.size() == 1);
    const auto pick = MakeVote(dialog.Current(), second, DialogueAction::Pick);
    dialog.Vote(pick);
    dialog.Vote(pick);
    games.Frame(10);
    talk.reading.active = false;
    games.Frame(6);

    const auto checkHire = [&] {
        CHECK(talk.picks.size() == 1);
        CHECK(mirror.picks.empty());
        CHECK(games.homeBag.CountStack(goldStack) == 4);
        CHECK(games.awayBag.CountStack(goldStack) == 1);
        const auto* follower = games.guest.Companions().FindMember(body);
        REQUIRE(follower);
        CHECK(follower->leader == games.host.HostItems()->Player(ben).body);
        CHECK(games.followers.targets.at(kPlaced).leader == static_cast<uint32_t>(ben));
    };
    checkHire();
    const auto save = games.SaveNow();
    const auto records = ReadRecords(save);
    REQUIRE(records);
    CHECK(records->followers == std::vector<SavedCompanion>{{kPlaced, npc.ref.base, guestId}});

    // Change both the order and the balances so keeping the live state cannot pass as a reload.
    games.host.FollowerChanged(Order(npc, FollowerWrite::Follow, ana, first));
    games.host.ScriptInput()->Removed({world}, kGold, 2);
    games.Frame(8);
    REQUIRE(games.followers.targets.at(kPlaced).leader == 14);
    REQUIRE(games.homeBag.CountStack(goldStack) == 3);
    REQUIRE(games.awayBag.CountStack(goldStack) == 0);
    games.Resume(rewindWorld, save);
    games.Frame(32);
    REQUIRE(games.guest.World() == rewindWorld);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    checkHire();
}

TEST_CASE_METHOD(TravelGames, "A guest presses one spawned dog once and takes no saved dog into the party",
                 "[followers][actors][req:general/once:R1][req:features/followers:R1]")
{
    auto& dog = home.followers.Add(kCreated, {}, kDog);
    dog.teammate = false;
    dog.talks = true; // 37469 is true for a dog's race, though it has no greeting.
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

TEST_CASE_METHOD(FightGames, "A guest hitting the host leaves the host's follower fighting the party's enemy",
                 "[combat][followers][friendly-fire][req:party/between-players:R3]")
{
    constexpr ActorLife wolf{SubjectId{0x7334}, LifeId{8}};
    constexpr ActorLife follower{NpcSubject(kPlaced), LifeId{1}};
    host.Actors().Report(Dressed(follower));
    host.Actors().Report(Dressed(wolf));
    auto& npc = home.followers.Add(kPlaced, follower);
    host.FollowerChanged(Order(npc, FollowerWrite::Follow, ana, first));
    Frames(12);
    REQUIRE(guest.game.Companions().FindMember(follower));
    REQUIRE(guest.game.Companions().FindMember(follower)->leader == first);

    // Skyrim chose the wolf. Even a remembered injury from the guest must not make the follower pursue players.
    npc.combat = true;
    home.native.local[wolf.actor] = {wolf, 1, 17, second, {second}};
    home.native.local[follower.actor] = {follower, 1, 18, wolf, {wolf}};
    REQUIRE(home.native.input);
    home.native.input->LostHealth(follower, second, 1);
    Frames(12);
    REQUIRE(guest.game.InCombat(ben));
    REQUIRE(guest.native.copies.at(follower.actor).target == wolf);
    guest.StrikeAt(first, 7);
    Frames(12);
    CHECK(home.native.hits == std::vector{Strike{second, first, 7, 0, 1}});
    CHECK(home.native.retaliated.empty());
    CHECK(home.native.enemies.at(wolf.actor).hostile);
    const auto& ally = home.native.enemies.at(follower.actor);
    REQUIRE(ally.injuries.size() == 1);
    CHECK(ally.injuries.front().player == second);
    CHECK_FALSE(ally.hostile);
    CHECK(guest.native.copies.at(follower.actor).target == wolf);
    CHECK(guest.native.copies.at(follower.actor).enemies == std::vector{wolf});
    CHECK_FALSE(guest.game.InCombat(ana));
}

TEST_CASE_METHOD(TravelGames, "Changing leaders during combat waits for a safe restart and leaves an idle follower alone",
                 "[followers][death][req:features/followers:R2][req:features/followers:R3]"
                 "[req:party/who-the-player-is:R5]")
{
    auto& ai = home.followers;
    auto& npc = ai.Add(kCreated, {NpcSubject(kCreated), LifeId{1}});
    Procedure(host, npc);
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
    CHECK_FALSE(ai.targets.at(kCreated).sneaking);
    const auto saved = host.SavePoint();
    REQUIRE(saved);
    REQUIRE(saved->followers.size() == 1);
    CHECK(saved->followers.front().character == static_cast<CharacterId>(second.actor));
    host.SetPlayer(ben, {{second.actor, LifeId{8}}, true});
    Frames(18);
    CHECK(npc.target == static_cast<uint32_t>(ben));
    CHECK(ai.targets.at(kCreated).sneaking);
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
                 "[followers][death][join][req:features/followers:R3][req:general/arriving-later:R1]")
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
    Resume(rewindWorld, save);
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
    const auto& members = guest.Companions().Members();
    REQUIRE(members.size() == 2);
    for (const auto form : {kCreated, kPlaced})
    {
        const auto& member = members.at(NpcSubject(form));
        CHECK(member.leader == host.HostItems()->Player(ben).body);
        CHECK_FALSE(member.waiting);
    }
}

TEST_CASE_METHOD(SaveGames, "A loaded follower whose package started while loading follows its guest again",
                 "[followers][join][req:features/followers:R2][req:features/session:R3]")
{
    Arrive();
    auto& npc = followers.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
    Procedure(host, npc);
    host.FollowerChanged(Order(npc, FollowerWrite::Follow, ben, second));
    Frame(5);
    REQUIRE(npc.target == static_cast<uint32_t>(ben));
    const auto save = SaveNow();
    const auto before = followers.restarts.size();
    Resume(rewindWorld, save);
    // Skyrim restarts 5C84B while the game loads, before input is accepted, so on the host's player.
    npc.ref.handle += 1;
    npc.target = 14;
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    now += 250;
    Frame(8);
    REQUIRE(followers.targets.at(kPlaced).leader == static_cast<uint32_t>(ben));
    CHECK(npc.target == static_cast<uint32_t>(ben));
    CHECK(followers.restarts.size() > before);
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

    auto& driver = GENERATE(false, true) ? games.cyGame : buyer;
    const auto rider = static_cast<CharacterId>(driver.body.actor);
    games.Drive(driver);
    CHECK(driver.native.steering.contains(driver.body.actor));
    CHECK(home.native.slots.at(bay.actor).rider == driver.body);
    driver.Dismount();
    games.Frame(12);
    buyer.travel.markers[88] = road;
    buyer.travel.queue = QueuedMove{{}, 88};
    games.Frame(32);
    REQUIRE(home.travel.Here() == road);
    REQUIRE(ai.moved.size() == 1);
    CHECK(horse.place.space == road.space);
    games.Frame(6);
    REQUIRE(home.files.Write(host.SavePoint()));
    games.Frame(2);
    home.files.Resume(host, rewindWorld, home.files.saved);
    games.Frame(60);
    REQUIRE(buyer.game.Entry().phase == EntryPhase::Ready);
    const auto loaded = host.SavePoint();
    REQUIRE(loaded);
    REQUIRE(loaded->horses.size() == 1);
    CHECK(loaded->horses.front().form == 711);
    CHECK(loaded->horses.front().character == rider);
    // Neither a fresh ride nor the host's native last-horse slot is required after the load.
    REQUIRE_FALSE(ai.scene.lastHorse);
    home.travel.markers[89] = inn;
    home.travel.queue = QueuedMove{{}, 89};
    games.Frame(32);
    REQUIRE(ai.moved.size() == 2);
    CHECK(horse.place.place.cell == inn.place.cell);
}

TEST_CASE("A guest's last horse outlives its cell on the host and travels with the party",
          "[followers][mounts][travel][req:features/mounts:R4]")
{
    RideGames games{inn};
    auto& ai = games.home.followers;
    StableHorse(games).place = inn;
    games.Drive(games.benGame);
    CHECK(ai.held.contains(711));
    games.benGame.Dismount();
    games.Frame(12);
    games.home.travel.markers[31] = road;
    games.home.travel.queue = QueuedMove{{}, 31};
    games.Frame();
    ai.UnloadCell();
    games.Frame(32);
    CHECK(ai.missed.empty());
    REQUIRE(ai.moved.size() == 1);
    CHECK(ai.moved.front().first == 711);

    // No longer the party's: the next trip leaves it, and it is Skyrim's to unload again.
    ai.scene.actors.at(711).owned = false;
    games.home.travel.markers[32] = inn;
    games.home.travel.queue = QueuedMove{{}, 32};
    games.Frame(32);
    REQUIRE(games.home.travel.Here() == inn);
    CHECK(ai.held.empty());
    CHECK(ai.moved.size() == 1);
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
    Resume(rewindWorld, saved);
    Frame(32);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const auto next = host.SavePoint();
    REQUIRE(next);
    REQUIRE(next->followers.size() == 1);
    CHECK(next->followers.front().character == guestId);
    CHECK(next->horses.empty());
}

TEST_CASE_METHOD(TravelGames, "The existing census finds a mod teammate on load and wakes only on relevant changes",
                 "[followers][actors][req:features/followers:R2][req:general/same-on-every-game:R3]")
{
    away.followers.Add(kPlaced, {NpcSubject(kPlaced), LifeId{1}});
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
    CHECK_FALSE(host.Companions().Members().contains(NpcSubject(kPlaced)));
    CHECK(away.followers.reads == 0);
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
    Procedure(host, npc);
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
          "[followers][items][dialogue][req:features/followers:R1][req:features/followers:R2][req:features/items:R1]"
          "[req:party/each-players-own:R8]")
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
    const ScriptInvocation fragment{vm->View(), {world, cause, 1}};
    NativeCall open{{"Actor", "OpenInventory"}, kPlaced};
    open.teammate = npc.teammate;
    const auto plan = fragment.Plan(open);
    REQUIRE(plan.open);
    REQUIRE(plan.task == NativeTask::Inventory);
    vm->Open(plan.cause, plan.task, kPlaced);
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

    buyer.game.Holders().Use({firstMenu, HolderMove{HolderActions::Store, {pick, 1}}});
    party.Frame(12);
    REQUIRE(inventory.items == Bag{{pick, 1}});
    CHECK(buyer.bag.CountStack(pick) == 0);
    CHECK(buyer.holders.objects.at(firstMenu.form).items == inventory.items);
    REQUIRE(leader.holders.objects.at(secondMenu.form).items == inventory.items);
    leader.game.Holders().Use({secondMenu, HolderMove{HolderActions::Take, {pick, 1}}});
    party.Frame(12);
    CHECK(home.holders.writes == 3);
    CHECK(inventory.items.empty());
    CHECK(buyer.holders.objects.at(firstMenu.form).items.empty());
    CHECK(leader.holders.objects.at(secondMenu.form).items.empty());
    CHECK(home.bag.CountStack(pick) == 0);
    CHECK(buyer.bag.CountStack(pick) == 0);
    CHECK(leader.bag.CountStack(pick) == 1);
    CHECK(party.host.HostItems()->CountStack(ben, pick) == 0);
    CHECK(party.host.HostItems()->CountStack(cy, pick) == 1);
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
    FixtureGame game{world, ana, ana, first, {.inventory = inventory, .copies = &actors, .followers = &ai}};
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
