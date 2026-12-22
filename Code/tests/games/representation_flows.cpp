#include <algorithm>
#include <cmath>
#include <copy/rules/Representation.h>
#include <fake/ActorGames.h>
#include <fake/ArrivalPackets.h>
#include <fake/PairGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("A guest's player gets a copy on the host's game", "[copies][req:general/same-on-every-game:R4]")
{
    ActorGames p;
    auto player = Dressed(second);
    player.looks.weight = 100.f;
    player.state.gaze.aiming = true;
    p.guest.Actors().Report(player);
    p.Settle();
    REQUIRE(p.away.actors.empty());
    const auto& shown = p.home.actors.at(second.actor);
    CHECK(p.host.Actors().Status()->actors.at(second.actor).record.actor.state.gaze.aiming);
    CHECK(AllowActivity(p.host.Actors().Status().get(), shown.key, false, Activity::Render));
    for (const auto action : {Activity::Ai, Activity::Damage, Activity::Script, Activity::Award})
    {
        CHECK_FALSE(AllowActivity(p.host.Actors().Status().get(), shown.key, false, action));
        CHECK(AllowActivity(p.guest.Actors().Status().get(), {world, second}, false, action));
    }
    CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), {world, guard}, true, Activity::Ai));
    CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), {world, guard}, true, Activity::Render));
    auto owner = Dressed(first);
    owner.looks.weight = 100.f;
    owner.looks.name = "Ana";
    p.host.Actors().Report(owner);
    p.Settle();
    REQUIRE(p.home.actors.size() == 1);
    REQUIRE(p.away.actors.size() == 1);
    CHECK(shown.looks == player.looks);
    CHECK(p.away.actors.at(first.actor).looks == owner.looks);
    const auto key = shown.key;
    p.host.Leave(ben);
    p.Settle();
    CHECK(p.home.actors.empty());
    CHECK_FALSE(AllowActivity(p.host.Actors().Status().get(), key, false, Activity::Script));
}

TEST_CASE("A player's looks change on the existing copies",
          "[copies][copy-looks][hand-spell][actor-state][req:features/head-tracking:R5][req:features/actors:E16]")
{
    ActorGames p;
    p.away.hasProcess = false;
    auto owner = Dressed(first);
    p.host.Actors().Report(owner);
    p.Settle();
    auto& shown = p.away.actors.at(first.actor);
    CHECK(shown.looks == owner.looks);
    CHECK(shown.inventory == owner.inventory);
    CHECK(shown.hands == Hands{});
    CHECK_FALSE(p.guest.Actors().Status()->actors.at(first.actor).ready);
    p.away.calls.clear();
    p.Settle();
    CHECK(p.away.calls.empty());
    shown.process = true;
    p.away.refuse = BuildStep::Hands;
    p.guest.Actors().Changed({shown.key, shown.key});
    p.Settle();
    CHECK(p.away.calls == std::vector{BuildStep::Hands});
    p.away.refuse.reset();
    p.guest.Actors().Changed({shown.key, shown.key});
    p.Settle();
    CHECK(shown.hands == owner.hands);
    CHECK(shown.state == owner.state);
    const auto before = shown.key;
    owner.state.health = {175, 0, 145};
    p.host.Actors().Report(owner);
    p.Settle();
    REQUIRE(shown.state.health == owner.state.health);
    owner.looks.race = 0x13745;
    owner.looks.face.skin = {53, 35, 20};
    owner.looks.weight = 0.f;
    owner.looks.name = "Farkas";
    ++owner.state.level;
    owner.state.gaze.target = second;
    p.away.calls.clear();
    p.host.Actors().Report(owner);
    p.Settle();
    CHECK(shown.key.body == before.body);
    CHECK(shown.key.registration == before.registration);
    CHECK(shown.key.graph != before.graph);
    CHECK(shown.looks == owner.looks);
    CHECK(shown.hands == owner.hands);
    CHECK(shown.state == owner.state);
    CHECK(p.away.calls == std::vector{BuildStep::Appearance, BuildStep::Paint, BuildStep::Inventory, BuildStep::Hands,
                                      BuildStep::State});
}

TEST_CASE("A player's copy keeps its painted face when its 3D is built again",
          "[copies][copy-looks][outfit-rebuild][req:features/actors:E4]")
{
    ActorGames p;
    const auto owner = Dressed(first);
    p.host.Actors().Report(owner);
    p.Settle();
    const auto pinned = p.guest.Actors().Status();
    auto& shown = p.away.actors.at(first.actor);
    const auto old = shown.key;
    p.away.Rebuild(first.actor);
    p.guest.Actors().Changed({old, old});
    p.away.reenter = [&] {
        CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), shown.key, false, Activity::Damage));
        p.guest.UpdateAt(0);
        p.guest.BetweenFrames();
        p.away.Rebuild(first.actor);
        p.guest.Actors().Changed({old, shown.key});
    };
    p.Settle();
    CHECK(shown.looks == owner.looks);
    CHECK(shown.hands == owner.hands);
    CHECK(shown.state == owner.state);
    CHECK(pinned->actors.at(first.actor).binding == old);
    CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), old, false, Activity::Render));
    shown.looks.tints.clear();
    p.away.calls.clear();
    p.guest.Actors().Changed({old, old});
    auto stale = shown.key;
    stale.world = WorldId{2};
    p.guest.Actors().Changed({stale, stale});
    p.Settle();
    CHECK(p.away.calls.empty());
    CHECK(shown.looks.tints.empty());
}

TEST_CASE_METHOD(ActorGames, "A guest's Vampire Lord body survives a rebuild and comes off on return",
                 "[copies][copy-looks][req:features/actors:E10][req:general/arriving-later:R1]")
{
    const bool custom = GENERATE(false, true);
    const uint32_t lord = custom ? 0x05000810 : 0x0200283a;
    const auto body = custom ? ItemId{0x05000812} : ItemId{0x02011a84};
    const auto human = Dressed(second);
    guest.Actors().Report(human);
    Settle();
    auto& copy = home.actors.at(second.actor);
    const auto original = copy.key;
    auto beast = human;
    beast.looks.race = lord;
    beast.inventory.clear();
    beast.hands = {};
    beast.hands.leftSpell = 0x12744;
    home.racesWithoutFaceMaterial.insert(lord);
    home.refuse = BuildStep::Paint;
    home.calls.clear();
    guest.Actors().Report(beast);
    Settle();
    REQUIRE(copy.key.registration == original.registration);
    REQUIRE(copy.key.graph != original.graph);
    REQUIRE(copy.key.model != original.model);
    const auto transformed = copy.key;
    // The race can arrive before StartTracking equips the actual body. Do not invent equipment.
    REQUIRE(copy.inventory.empty());
    beast.inventory = {{body, 1, true}};
    home.calls.clear();
    guest.Actors().Report(beast);
    Settle();
    REQUIRE(copy.inventory == beast.inventory);
    CHECK(copy.key.graph == transformed.graph);
    CHECK(std::ranges::count(home.calls, BuildStep::Inventory) == 1);
    CHECK(copy.hands == beast.hands);
    CHECK(copy.looks.tints.empty());
    CHECK(std::ranges::count(home.calls, BuildStep::Paint) == 0);
    CHECK(host.Actors().Status()->actors.at(second.actor).ready);
    CHECK(host.Actors().Status()->actors.at(second.actor).record.actor.inventory == beast.inventory);

    // The new model lost its body. The owner has made no further change.
    const auto old = copy.key;
    home.Rebuild(second.actor);
    copy.inventory.clear();
    home.calls.clear();
    host.Actors().Changed({old, copy.key});
    Settle();
    REQUIRE(copy.inventory == std::vector{Garment{body, 1, true}});
    CHECK(copy.hands == beast.hands);
    CHECK(std::ranges::count(home.calls, BuildStep::Inventory) == 1);

    // A repeated report must not equip the same body twice.
    home.calls.clear();
    guest.Actors().Report(beast);
    Settle();
    CHECK(std::ranges::count(home.calls, BuildStep::Inventory) == 0);
    home.refuse.reset();
    const auto beforeReturn = copy.key;
    guest.Actors().Report(human);
    Settle();
    CHECK(copy.key.registration == original.registration);
    CHECK(copy.key.graph != beforeReturn.graph);
    CHECK(copy.looks == human.looks);
    CHECK(copy.inventory == human.inventory);
    CHECK(copy.hands == human.hands);
}

TEST_CASE("A registration replaced during an equip needs a new binding, even at the same form",
          "[copies][lifetime][req:general/arriving-later:R1]")
{
    ActorGames p;
    p.host.Actors().Report(Dressed(guard));
    p.Settle();
    const auto old = p.away.actors.at(guard.actor).key;
    auto now = old;
    ++now.registration;
    p.away.reenter = [&] {
        p.away.actors.erase(guard.actor);
        p.away.actors.emplace(guard.actor, NativeActor{now, true});
    };
    auto changed = Dressed(guard);
    ++changed.hands.leftSpell;
    p.host.Actors().Report(changed);
    p.Settle();
    CHECK(p.away.actors.at(guard.actor).hands == Hands{});
    p.guest.Actors().Changed({old, now});
    p.Settle();
    CHECK(p.away.actors.at(guard.actor).hands == changed.hands);
    CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), old, true, Activity::Render));
    p.away.reenter = [&] { p.away.actors.erase(guard.actor); };
    ++changed.state.level;
    p.host.Actors().Report(changed);
    p.Settle();
    CHECK(p.away.actors.at(guard.actor).state == changed.state);
}

TEST_CASE("Retirement ends one life and late work cannot touch its successor", "[copies][req:general/once:R3]")
{
    ActorGames p;
    p.host.Actors().Report(Dressed(guard));
    p.Settle();
    const auto old = p.away.actors.at(guard.actor).key;
    p.away.nextForm = old.form;
    p.away.refuse = BuildStep::Retire;
    p.host.Actors().RetireNpc(guard);
    p.Settle();
    CHECK_FALSE(AllowActivity(p.guest.Actors().Status().get(), old, true, Activity::Ai));
    p.away.refuse.reset();
    p.guest.Actors().Changed({old, old});
    p.Settle();
    CHECK(p.away.actors.empty());
    const ActorLife next{guard.actor, LifeId{43}};
    p.host.Actors().Report(Dressed(next));
    p.host.Actors().Report(Dressed(guard));
    p.host.Actors().RetireNpc(guard);
    p.Settle();
    const auto key = p.away.actors.at(guard.actor).key;
    CHECK(key.form == old.form);
    CHECK(key.registration != old.registration);
    CHECK(key.body == next);
    p.away.calls.clear();
    p.guest.Actors().Changed({old, old});
    p.Settle();
    CHECK(p.away.calls.empty());
}

TEST_CASE("A later arrival sees the current appearance and hands with no old rebuilds",
          "[copies][req:general/arriving-later:R1]")
{
    ActorGames p;
    auto owner = Dressed(guard);
    p.host.Actors().Report(owner);
    ++owner.looks.race;
    owner.hands = {};
    p.host.Actors().Report(owner);
    p.Settle();
    FakeCopies arriving;
    FakeInventory bag;
    Game newcomer(world, cy, ana, third, {.inventory = bag, .copies = &arriving});
    REQUIRE(p.host.Join(cy, {third}));
    DeliverArrival(p.host, newcomer);
    for (int i = 0; i < 10; ++i)
    {
        newcomer.UpdateAt(0);
        newcomer.BetweenFrames();
    }
    REQUIRE(arriving.actors.size() == 1);
    CHECK(arriving.actors.at(guard.actor).looks == owner.looks);
    CHECK(arriving.actors.at(guard.actor).hands == owner.hands);
    CHECK(std::ranges::count(arriving.calls, BuildStep::Appearance) == 1);
}

TEST_CASE("A new player life replaces both the inventory sender and the represented actor",
          "[copies][req:general/once:R3]")
{
    ActorGames p;
    p.guest.Actors().Report(Dressed(second));
    p.Settle();
    p.host.SetPlayer(ben, {second, false});
    p.guest.Actors().Report(Dressed(second));
    p.Settle();
    CHECK(p.home.actors.at(second.actor).state.dead);
    const ActorLife next{second.actor, LifeId{4}};
    p.host.SetPlayer(ben, {next});
    p.host.SetPlayer(ben, {second});
    p.guest.Actors().Report(Dressed(second));
    p.Settle();
    REQUIRE(p.home.actors.empty());
    p.guest.Actors().Report(Dressed(next));
    p.host.HostItems()->Place({cup, plainMug, true});
    p.awayBag.objects[cup] = p.homeBag.objects[cup] = true;
    p.awayBag.stacks[cup] = p.homeBag.stacks[cup] = {plainMug, 1};
    p.Settle();
    CHECK(p.home.actors.at(second.actor).key.body == next);
    Tap(p.guest);
    p.Settle();
    CHECK(p.host.HostItems()->CountStack(ben, plainMug) == 1);
}

TEST_CASE("New aim and health samples keep an installed actor visible", "[copies][req:features/head-tracking:R5]")
{
    ActorGames p;
    const auto inventory = p.guest.Items().Status();
    auto actor = Dressed(first);
    p.host.Actors().Report(actor);
    p.Settle();
    const auto key = p.away.actors.at(first.actor).key;
    REQUIRE(AllowActivity(p.guest.Actors().Status().get(), key, false, Activity::Render));
    for (int i = 0; i < 12; ++i)
    {
        actor.state.health.current += 1.0f;
        actor.state.gaze.aiming = !actor.state.gaze.aiming;
        p.host.Actors().Report(actor);
        p.Step();
        CHECK(AllowActivity(p.guest.Actors().Status().get(), key, false, Activity::Render));
    }
    p.Settle();
    CHECK(p.away.actors.at(first.actor).state == actor.state);
    CHECK(p.guest.Items().Status() == inventory);
}

TEST_CASE("A retired NPC is distinct from a local NPC the host has never shared", "[copies][req:general/once:R3]")
{
    ActorGames p;
    const ActorKey stale{world, guard, 1, 2, 3, 4};
    REQUIRE(AllowActivity(p.host.Actors().Status().get(), stale, true, Activity::Script));
    p.host.Actors().Report(Dressed(guard));
    p.Settle();
    p.host.Actors().RetireNpc(guard);
    p.Settle();
    CHECK_FALSE(AllowActivity(p.host.Actors().Status().get(), stale, true, Activity::Script));
    auto next = stale;
    next.body.life = LifeId{99};
    CHECK(AllowActivity(p.host.Actors().Status().get(), next, true, Activity::Script));
}

TEST_CASE_METHOD(ActorGames, "An equip can finish after its call without replacing the copy or its graph",
                 "[copies][hands][req:features/actors:E4]")
{
    auto target = Dressed(first);
    target.state = {};
    away.refuse = BuildStep::Hands;
    host.Actors().Report(target);
    Settle();
    REQUIRE_FALSE(guest.Actors().Status()->actors.at(first.actor).ready);
    away.refuse.reset();
    auto& shown = away.actors.at(first.actor);
    shown.hands = target.hands;
    Settle();
    CHECK(guest.Actors().Status()->actors.at(first.actor).ready);
    CHECK(std::ranges::count(away.calls, BuildStep::Hands) == 1);
}

TEST_CASE_METHOD(ActorGames, "An older delayed equip cannot win after a newer report clears the hands",
                 "[copies][hands][req:features/actors:E4]")
{
    auto target = Dressed(first);
    target.state = {};
    away.refuse = BuildStep::Hands;
    host.Actors().Report(target);
    Settle();
    const auto delayed = target.hands;
    target.hands = {};
    host.Actors().Report(target);
    Settle();
    away.refuse.reset();
    auto& shown = away.actors.at(first.actor);
    shown.hands = delayed;
    Settle();
    CHECK(shown.hands == target.hands);
    CHECK(guest.Actors().Status()->actors.at(first.actor).ready);
    CHECK(std::ranges::count(away.calls, BuildStep::Hands) == 2);
}

TEST_CASE_METHOD(ActorGames, "Fortified magicka above the copy's maximum cannot stall the player's animation",
                 "[values][fortified-pools][npc-copies][req:general/same-on-every-game:R4]")
{
    auto mage = Dressed(second);
    mage.state.magicka = {175, 30, 205};
    guest.Actors().Report(mage);
    Settle();
    const auto& shown = home.actors.at(second.actor);
    CHECK(shown.state.magicka == mage.state.magicka);
    CHECK(AllowActivity(host.Actors().Status().get(), shown.key, false, Activity::Render));

    home.valueWrites.clear();
    mage.state.magicka.current = 140;
    guest.Actors().Report(mage);
    Settle();
    CHECK(home.actors.at(second.actor).state.magicka == mage.state.magicka);
    CHECK(home.valueWrites == std::vector<PoolWrite>{{Vital::Magicka, PoolPart::Current, 140}});
}

TEST_CASE_METHOD(ActorGames, "A copy reconciles a local pool write once, even without another owner report",
                 "[values][fortified-pools][req:general/same-on-every-game:R3]")
{
    auto mage = Dressed(guard);
    mage.state.magicka = {175, 30, 205};
    host.Actors().Report(mage);
    Settle();
    auto& shown = away.actors.at(guard.actor);
    away.valueWrites.clear();
    shown.state.magicka = {175, 0, 140};
    away.changes.push_back({shown.key, shown.key});
    Settle();
    REQUIRE(shown.state.magicka == mage.state.magicka);
    REQUIRE(away.valueWrites.size() == 2);
    Settle();
    CHECK(away.valueWrites.size() == 2);

    // Increase the maximum and spend the same amount. The final current value is unchanged.
    mage.state.magicka.temporary = 60;
    host.Actors().Report(mage);
    Settle();
    CHECK(shown.state.magicka == mage.state.magicka);
    mage.state.magicka = {175, -20, 130};
    host.Actors().Report(mage);
    Settle();
    CHECK(shown.state.magicka == mage.state.magicka);
    mage.state.magicka = {175, 0, 175};
    mage.state.alpha = 2.25f;
    host.Actors().Report(mage);
    Settle();
    CHECK(shown.state == mage.state);
}

TEST_CASE_METHOD(ActorGames, "A missed stat write leaves the graph playable and retries on a real change",
                 "[values][copies][req:features/animation:R1]")
{
    away.refuse = BuildStep::State;
    const auto report = Dressed(first);
    host.Actors().Report(report);
    Settle();
    const auto& shown = away.actors.at(first.actor);
    REQUIRE(shown.state != report.state);
    CHECK(AllowActivity(guest.Actors().Status().get(), shown.key, false, Activity::Render));
    away.refuse.reset();
    away.changes.push_back({shown.key, shown.key});
    Settle();
    CHECK(shown.state.health == report.state.health);
    // A rejected draw shares the state call. It still gets the grace period of an in-flight draw.
    CHECK_FALSE(shown.state.drawn);
    Settle(250);
    CHECK(shown.state == report.state);
}

TEST_CASE_METHOD(ActorGames, "The last rounding bit of a restored pool cannot keep waking a copy",
                 "[values][fortified-pools][req:general/same-on-every-game:R3]")
{
    const auto mage = Dressed(guard);
    host.Actors().Report(mage);
    Settle();
    auto& copy = away.actors.at(guard.actor);
    away.valueWrites.clear();
    copy.state.magicka.current = std::nextafter(mage.state.magicka.current, 0.f);
    away.changes.push_back({copy.key, copy.key});
    Settle();
    CHECK(away.valueWrites.empty());
    CHECK(AllowActivity(guest.Actors().Status().get(), copy.key, true, Activity::Render));
    copy.state.magicka.current -= .01f;
    away.changes.push_back({copy.key, copy.key});
    Settle();
    CHECK(away.valueWrites.size() == 1);
    CHECK(copy.state == mage.state);

    auto dragon = mage;
    dragon.state.health = {3000, 50, 40};
    host.Actors().Report(dragon);
    Settle();
    away.valueWrites.clear();
    const auto ulp = std::nextafter(3000.f, 4000.f) - 3000.f;
    copy.state.health.current += ulp;
    copy.state.health.temporary -= ulp;
    away.changes.push_back({copy.key, copy.key});
    Settle();
    CHECK(away.valueWrites.empty());
}

TEST_CASE_METHOD(ActorGames, "A guest joining gets the host's player as it is dressed",
                 "[equipment][copies][req:general/arriving-later:R1][req:features/actors:E5]")
{
    auto owner = Dressed(first);
    owner.looks.weight = 87.5f;
    owner.inventory = {{ItemId{0x12E49}, 1, true}};
    owner.hands = {.right = ItemId{0x13989}};
    owner.state.drawn = true;
    host.Actors().Report(owner);
    Settle();

    FakeCopies arriving;
    FakeInventory items;
    Game newcomer(world, cy, ana, third, {.inventory = items, .copies = &arriving});
    REQUIRE(host.Join(cy, {third}));
    DeliverArrival(host, newcomer);
    for (int i = 0; i < 12; ++i)
    {
        newcomer.UpdateAt(0);
        newcomer.BetweenFrames();
    }
    const auto& shown = arriving.actors.at(first.actor);
    CHECK(shown.looks.weight == owner.looks.weight);
    CHECK(arriving.created.at(first.actor) == CopyKind::Player);
    CHECK(shown.inventory == owner.inventory);
    CHECK(shown.hands == owner.hands);
    CHECK(shown.state.drawn);
}

TEST_CASE_METHOD(ActorGames, "An outfit reset repairs only the missing clothing or hand without another owner report",
                 "[equipment][outfit-rebuild][torch-repair][req:general/same-on-every-game:R4][req:features/actors:E5]")
{
    auto owner = Dressed(second);
    owner.inventory = {{ItemId{0x12E49}, 1, true}, {ItemId{0x12E4D}, 1, true}};
    owner.hands.right = ItemId{0x13989};
    guest.Actors().Report(owner);
    Settle();
    auto& copy = home.actors.at(second.actor);
    REQUIRE(copy.inventory == owner.inventory);
    REQUIRE(copy.hands == owner.hands);
    const auto key = copy.key;
    home.calls.clear();
    SECTION("Only the helmet is stripped, with no hand event")
    {
        copy.inventory.pop_back();
        // ResetWornToOutfit has stripped the flags but has not returned to the hook.
        Settle();
        CHECK(home.calls.empty());
        REQUIRE(copy.inventory.size() == 1);
        // ResetWornToOutfit and an equip event can both report this registration.
        home.changes.push_back({key, key});
        home.changes.push_back({key, key});
        Settle();
        CHECK(home.calls == std::vector{BuildStep::Inventory});
    }
    SECTION("An outfit callback from a prior registration cannot retire its replacement")
    {
        auto old = key;
        ++old.registration;
        home.changes.push_back({old, old});
        Settle();
        CHECK(home.calls.empty());
        REQUIRE(host.Actors().Status()->actors.at(second.actor).binding == key);
    }
    SECTION("The sword and helmet go but the spell stays")
    {
        copy.inventory.pop_back();
        copy.hands.right = {};
        Settle();
        CHECK(home.calls == std::vector{BuildStep::Inventory, BuildStep::Hands});
    }
    SECTION("A missing process spell returns once without redressing the copy")
    {
        REQUIRE(copy.hands.leftSpell != 0);
        copy.hands.leftSpell = 0;
        Settle();
        CHECK(home.calls == std::vector{BuildStep::Hands});
    }
    SECTION("A torch drops out of the left slot while the sword remains")
    {
        owner.hands.leftSpell = 0;
        owner.hands.left = ItemId{0x1D4EC};
        guest.Actors().Report(owner);
        Settle();
        REQUIRE(copy.hands == owner.hands);
        home.calls.clear();
        copy.hands.left = {};
        Settle();
        CHECK(home.calls == std::vector{BuildStep::Hands});
    }
    CHECK(copy.key == key);
    CHECK(copy.inventory == owner.inventory);
    CHECK(copy.hands == owner.hands);
    home.calls.clear();
    Settle();
    CHECK(home.calls.empty());
}

TEST_CASE_METHOD(ActorGames, "Player copies switch hands, armor and ammunition without replacing their actors",
                 "[equipment][copies][req:features/actors:E5][req:general/same-on-every-game:R4]")
{
    auto owner = Dressed(second);
    owner.inventory.clear();
    const ItemId sword{0x12EB7}, steel{0x13989}, dagger{0x1397E};
    const auto show = [&](Hands aHands, bool aDrawn) {
        owner.hands = aHands;
        owner.state.drawn = aDrawn;
        guest.Actors().Report(owner);
        Settle();
        const auto& shown = home.actors.at(second.actor);
        CHECK(shown.hands == owner.hands);
        CHECK(shown.state.drawn == aDrawn);
        CHECK(shown.inventory == owner.inventory);
    };
    const StackKey picks{ItemId{0xA}}, arrows{ItemId{0x10E2DE}};
    show({.right = sword}, false);
    awayBag.bag[picks] = 10;
    guest.Items().StackChanged(picks.base);
    Settle();
    CHECK(host.HostItems()->CountStack(ben, picks) == 10);
    awayBag.bag[picks] = 6;
    guest.Items().StackChanged(picks.base);
    const auto key = home.actors.at(second.actor).key;
    show({.right = sword}, true);
    show({.right = sword}, false);
    show({.right = steel}, false);
    show({}, false);
    show({dagger, sword}, true);
    show({dagger}, true);
    CHECK(host.HostItems()->CountStack(ben, picks) == 6);
    awayBag.bag[arrows] = 12;
    guest.Items().StackChanged(arrows.base);
    owner.inventory = {{ItemId{0x12E49}, 1, true}, {arrows.base, 1, true}};
    show({.right = sword}, false);
    CHECK(host.HostItems()->CountStack(ben, arrows) == 12);
    owner.inventory.erase(owner.inventory.begin());
    show({.right = sword}, false);
    CHECK(home.actors.at(second.actor).key == key);
    CHECK(homeBag.bag.empty());
}

TEST_CASE_METHOD(ActorGames, "A copy repairs health after a value write or model reload with its owner frozen",
                 "[values][req:general/same-on-every-game:R3]")
{
    auto owner = Dressed(guard);
    owner.state.health = {300, 0, 250};
    host.Actors().Report(owner);
    Settle();
    auto& copy = away.actors.at(guard.actor);
    REQUIRE(copy.state.health == owner.state.health);
    if (GENERATE(false, true))
        away.Reload(guard.actor);
    else
        away.changes.push_back({copy.key, copy.key});
    copy.state.health = {100, 0, 50};
    for (int i = 0; i < 12; ++i)
    {
        guest.UpdateAt(0);
        guest.BetweenFrames();
    }
    CHECK(copy.state.health == owner.state.health);
}

TEST_CASE_METHOD(ActorGames, "A guard equips after the spawn snapshot and before its copy has a model",
                 "[items-part][hands][req:general/same-on-every-game:R4]")
{
    auto npc = Dressed(guard);
    npc.hands = {};
    host.Actors().Report(npc);
    Settle();
    auto& shown = away.actors.at(guard.actor);
    const auto old = shown.key;
    shown.key.model = 0;
    guest.Actors().Changed({old, shown.key});
    npc.hands.right = ItemId{0x12eb7};
    host.Actors().Report(npc);
    for (int i = 0; i < 120; ++i)
        Step();
    CHECK(shown.hands == Hands{});
    const auto pending = shown.key;
    shown.key.model = old.model + 1;
    guest.Actors().Changed({pending, shown.key});
    Settle();
    CHECK(shown.hands == npc.hands);
    CHECK(guest.Actors().Status()->actors.at(guard.actor).ready);
}

TEST_CASE_METHOD(ActorGames, "A model rebuild repairs missing process hands and leaves a matching torch and bow alone",
                 "[items-part][hand-weapon][bow][req:general/arriving-later:R1][req:general/same-on-every-game:R4]")
{
    const ItemId sword{0x12eb7}, bow{0x13985}, torch{0x1d4ec};
    auto owner = Dressed(second);
    const Hands cases[] = {Hands{{}, sword}, Hands{bow, bow, true}, Hands{torch, bow}};
    const auto wanted = cases[GENERATE(0, 1, 2)];
    owner.hands = wanted;
    guest.Actors().Report(owner);
    Settle();
    auto& copy = home.actors.at(second.actor);
    REQUIRE(copy.hands == wanted);
    const auto old = copy.key;
    home.Rebuild(second.actor);
    if (wanted.both)
        copy.hands.right = bow;
    if (wanted.left == torch)
        copy.hands = wanted;
    home.calls.clear();
    host.Actors().Changed({old, copy.key});
    for (int i = 0; i < 300; ++i)
        Step();
    CHECK(copy.inventory == owner.inventory);
    CHECK(copy.hands == wanted);
    CHECK(std::ranges::count(home.calls, BuildStep::Hands) == (wanted.left == torch ? 0 : 1));
}

TEST_CASE_METHOD(ActorGames, "A guest selects, switches and clears a shout without touching either hand",
                 "[items-part][shout][req:general/same-on-every-game:R4]")
{
    auto owner = Dressed(second);
    for (const auto voice : {0x13e07u, 0x2f7bau, 0u})
    {
        owner.hands.voice = voice;
        guest.Actors().Report(owner);
        Settle();
        CHECK(home.actors.at(second.actor).hands == owner.hands);
    }
    owner.hands.voice = 0xff000012;
    guest.Actors().Report(owner);
    Settle();
    CHECK(home.actors.at(second.actor).hands.voice == 0);
}

TEST_CASE_METHOD(ActorGames, "Both players level on the existing copies without replacing their models",
                 "[copies][copy-level][actor-state][req:general/same-on-every-game:R4]")
{
    auto left = Dressed(first);
    auto right = Dressed(second);
    host.Actors().Report(left);
    guest.Actors().Report(right);
    Settle();
    const auto guestKey = home.actors.at(second.actor).key;
    const auto hostKey = away.actors.at(first.actor).key;
    for (const auto level : {31u, 13u, 2u})
    {
        left.state.level = level;
        right.state.level = level == 31 ? 77 : level;
        host.Actors().Report(left);
        guest.Actors().Report(right);
        Settle();
        CHECK(home.actors.at(second.actor).state.level == right.state.level);
        CHECK(away.actors.at(first.actor).state.level == left.state.level);
        CHECK(home.actors.at(second.actor).key == guestKey);
        CHECK(away.actors.at(first.actor).key == hostKey);
    }
}

TEST_CASE_METHOD(PairGames, "An observer's victim waits for the attacker's model and exits alive after release",
                 "[copies][actor-state][kill-move][req:features/kill-moves:R1][req:general/close-enough:R6]")
{
    auto missing = observer.native.actors.extract(guard.actor);
    const auto started = Begin(home, Swing(guard, bay));
    Frame(2);
    REQUIRE(observer.Input()->Protected(bay));
    REQUIRE(observer.native.calls.empty());
    auto& victim = observer.native.At(bay);
    CHECK_FALSE(victim.instance);
    CHECK_FALSE(victim.killFlag);
    observer.native.actors.insert(std::move(missing));
    Frame(3);
    REQUIRE(observer.native.calls.size() == 1);
    REQUIRE(victim.instance);
    CHECK(victim.instance->actors.attacker.body == guard);
    CHECK(victim.instance == observer.native.At(guard).instance);
    CHECK(victim.killFlag);
    home.Input()->Ended(started);
    Frame(8);
    CHECK_FALSE(observer.native.At(guard).instance);
    CHECK_FALSE(victim.instance);
    CHECK_FALSE(victim.killFlag);
    CHECK_FALSE(victim.dead);
    CHECK_FALSE(observer.Input()->Protected(bay));
}

TEST_CASE_METHOD(PairGames, "A stale end cannot release a playing copy and a lost local clip restores both halves",
                 "[copies][actor-state][kill-move][req:features/kill-moves:R1]")
{
    const auto started = Begin(guest, Swing());
    Frame(3);
    auto old = observer.Active();
    old.instance.id = InstanceId{999};
    observer.Input()->Ended(old);
    Frame(5);
    auto& victim = observer.native.At(guard);
    REQUIRE(victim.instance);
    REQUIRE(victim.killFlag);
    SECTION("The local clip disappears without an end callback")
    {
        victim.instance.reset();
        Frame(2);
        CHECK_FALSE(victim.killFlag);
        CHECK_FALSE(observer.native.At(second).instance);
        CHECK(observer.Input()->Protected(guard));
    }
    SECTION("The starter finishes while this copy is still paired")
    {
        guest.Input()->Ended(started);
        Frame(8);
        CHECK_FALSE(victim.instance);
        CHECK_FALSE(victim.killFlag);
        CHECK_FALSE(observer.Input()->Protected(guard));
    }
    CHECK_FALSE(victim.dead);
}

TEST_CASE_METHOD(ActorGames, "A copy's name, magicka and mid-sheathe faults are visible before correction",
                 "[copies][desync-checks][req:general/same-on-every-game:R4]")
{
    auto target = Dressed(guard);
    target.looks.name = "Onmund";
    host.Actors().Report(target);
    Settle();
    auto& copy = away.actors.at(guard.actor);
    const auto key = copy.key;
    const auto compare = [&] {
        return DecideBuild(world, guard, &target, key, away.Observe(world, guard.actor), false, CopyKind::Player);
    };
    REQUIRE(compare() == BuildStep::Ready);
    SECTION("A name from a different roll")
    {
        copy.looks.name = "Bandit Outlaw";
        CHECK(compare() == BuildStep::Appearance);
    }
    SECTION("A missing fortification")
    {
        copy.state.magicka.current -= 30.f;
        CHECK(compare() == BuildStep::State);
    }
    SECTION("A draw in progress with the same drawn bit")
    {
        copy.weaponChanging = true;
        CHECK(compare() == BuildStep::State);
    }
    guest.Actors().Changed({key, key});
    Settle();
    CHECK(compare() == BuildStep::Ready);
    CHECK(copy.key == key);
}

TEST_CASE_METHOD(ActorGames, "A refused package repair asks the host once and reapplies its current NPC record",
                 "[copies][ai][records][copy-records][req:features/actors:E13][req:general/same-on-every-game:R4]")
{
    auto owner = Dressed(guard);
    owner.state.package = 0x5c84b;
    host.Actors().Report(owner);
    Settle();
    auto& copy = away.actors.at(guard.actor);
    REQUIRE(copy.state.package == owner.state.package);
    const auto key = copy.key;
    const auto previous = guest.Actors().Status();
    copy.state.package = 0;
    away.refuse = BuildStep::State;
    away.calls.clear();
    guest.Actors().Changed({key, key});
    Step();
    REQUIRE(copy.state.package == 0);
    guest.UpdateAt(0); // Observe the refused write. No new actor sample from the host.
    auto request = guest.Outgoing();
    REQUIRE(request.size() == 1);
    REQUIRE(request.front().reliable);
    host.Bind(ben).Receive(std::move(request.front().bytes));
    host.UpdateAt(0);
    auto reply = host.Outgoing();
    REQUIRE(reply.size() == 1);
    REQUIRE(reply.front().reliable);
    const auto notice = ReadNotice(reply.front());
    const auto* record = MessageAs<NotifyActorRecord>(*notice);
    REQUIRE(record);
    CHECK(record->actor == owner);
    const bool stillBusy = GENERATE(false, true);
    if (!stillBusy)
        away.refuse.reset();
    guest.Bind(ana).Receive(std::move(reply.front().bytes));
    Settle();
    CHECK(guest.Actors().Status() != previous);
    CHECK(copy.key == key);
    CHECK(std::ranges::count(away.calls, BuildStep::State) == 2);
    if (stillBusy)
    {
        CHECK(copy.state.package == 0);
        away.refuse.reset();
        guest.Actors().Changed({key, key});
        Settle();
    }
    CHECK(copy.state.package == owner.state.package);
}

TEST_CASE_METHOD(ActorGames, "A guest announces its own actor once per change and never reports a copy",
                 "[copies][records][req:general/same-on-every-game:R4]")
{
    host.Actors().Report(Dressed(first));
    Settle();
    REQUIRE(away.actors.contains(first.actor));
    away.player = Dressed(second);
    unsigned reports{};
    const auto sample = [&](uint64_t now) {
        guest.UpdateAt(now);
        guest.BetweenFrames();
        reports += DeliverGuestRequests(guest, host, kRequestActorReport, true);
        host.UpdateAt(now);
        host.BetweenFrames();
    };
    sample(10000);
    REQUIRE(reports == 1);
    away.actors.at(first.actor).state.level = 50;
    sample(10200);
    CHECK(reports == 1);
    ++away.player->state.level;
    sample(10400);
    CHECK(reports == 2);
    sample(10600);
    CHECK(reports == 2);
    Settle();
    CHECK(home.actors.at(second.actor).state.level == away.player->state.level);
}

TEST_CASE_METHOD(ActorGames, "A player copy drops taken-off gear while an NPC copy keeps its carried items",
                 "[copies][outfit][req:general/same-on-every-game:R4]")
{
    constexpr ItemId sword{0x12EB7}, ring{0xF6002}, bow{0x13985}, arrow{0x1397D};
    auto owner = Dressed(second);
    owner.inventory = {{ring, 1, true}, {arrow, 1, true}};
    owner.hands = {.right = sword};
    guest.Actors().Report(owner);
    home.population = std::vector{NpcObservation{0x13486, 41, Dressed({SubjectId{0x13486}, LifeId{1}})}};
    home.population->front().actor->hands = {.right = sword};
    Settle();
    REQUIRE(home.carried.at(second.actor) == std::map<ItemId, int32_t>{{sword, 1}, {arrow, 1}, {ring, 1}});
    REQUIRE(away.carried.at(SubjectId{0x13486}).at(sword) == 1);

    // Swap from 1H sword to 2H bow, then take everything off.
    owner.hands = {.left = bow, .right = bow, .both = true};
    guest.Actors().Report(owner);
    Settle();
    CHECK(home.carried.at(second.actor) == std::map<ItemId, int32_t>{{arrow, 1}, {bow, 1}, {ring, 1}});

    owner.inventory.clear();
    owner.hands = {};
    guest.Actors().Report(owner);
    home.population->front().actor->hands = {};
    Settle(200);
    CHECK(home.carried.at(second.actor).empty());
    CHECK(away.actors.at(SubjectId{0x13486}).hands == Hands{});
    CHECK(away.carried.at(SubjectId{0x13486}).at(sword) == 1);
}

TEST_CASE_METHOD(ActorGames, "A refused garment is added once, kept in carried items and causes no loop",
                 "[copies][outfit][req:general/same-on-every-game:R4]")
{
    constexpr ItemId ring{0xF6002};
    auto owner = Dressed(second);
    owner.inventory.clear();
    owner.hands = {};
    guest.Actors().Report(owner);
    Settle();

    home.containerEvents = true;
    home.refuseWear.insert(ring);
    home.bagAdds = 0;
    home.bagRemoves = 0;
    home.calls.clear();
    owner.inventory = {{ring, 1, true}};
    guest.Actors().Report(owner);
    Settle();
    CHECK(home.bagAdds == 1);
    CHECK(home.bagRemoves == 0);
    CHECK(home.carried.at(second.actor) == std::map<ItemId, int32_t>{{ring, 1}});
    CHECK(home.changes.empty());

    home.calls.clear();
    Settle();
    CHECK(home.bagAdds == 1);
    CHECK(home.bagRemoves == 0);
    CHECK(home.calls.empty());
    CHECK(home.changes.empty());
}

TEST_CASE_METHOD(ActorGames, "An open item menu defers only carried-item trimming and trims once closed",
                 "[copies][outfit][req:general/same-on-every-game:R4]")
{
    constexpr ItemId helmet{0x12E4D}, cuirass{0x12E49};
    auto owner = Dressed(second);
    owner.inventory = {{helmet, 1, true}};
    owner.hands = {};
    guest.Actors().Report(owner);
    home.population = std::vector{NpcObservation{0x13486, 41, Dressed({SubjectId{0x13486}, LifeId{1}})}};
    home.population->front().actor->inventory = {{helmet, 1, true}};
    home.population->front().actor->hands = {};
    Settle(100);
    REQUIRE(home.actors.at(second.actor).inventory == std::vector{Garment{helmet, 1, true}});
    REQUIRE(away.actors.at(SubjectId{0x13486}).inventory == std::vector{Garment{helmet, 1, true}});

    // Both games have an item menu open while clothing changes on a player copy and on an NPC copy.
    home.readingItems = true;
    away.readingItems = true;
    owner.inventory = {{cuirass, 1, true}};
    guest.Actors().Report(owner);
    home.population->front().actor->inventory = {{cuirass, 1, true}};
    Settle(300);
    CHECK(home.actors.at(second.actor).inventory == std::vector{Garment{cuirass, 1, true}});
    CHECK(away.actors.at(SubjectId{0x13486}).inventory == std::vector{Garment{cuirass, 1, true}});
    CHECK(host.Actors().Status()->actors.at(second.actor).ready);
    CHECK(home.carried.at(second.actor) == std::map<ItemId, int32_t>{{cuirass, 1}, {helmet, 1}});
    home.calls.clear();
    Settle(500);
    CHECK(home.calls.empty());

    // Closing the menu runs the deferred trim even though worn gear already matches.
    home.readingItems = false;
    away.readingItems = false;
    Settle(700);
    CHECK(home.calls == std::vector{BuildStep::Trim});
    CHECK(home.carried.at(second.actor) == std::map<ItemId, int32_t>{{cuirass, 1}});
}
