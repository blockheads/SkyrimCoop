#include <algorithm>
#include <fake/BodyGames.h>
#include <fake/SaveGames.h>
#include <join/rules/CoSaveFiles.h>
#include <scripts/DirectTypes.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
Character Saved(const NativeSave& aSave, CharacterId aId)
{
    const auto records = ReadRecords(aSave);
    REQUIRE(records);
    const auto it = std::ranges::find(records->characters, aId, &Character::id);
    REQUIRE(it != records->characters.end());
    return *it;
}
} // namespace

TEST_CASE_METHOD(SaveGames, "Rewinding before a friend joined carries their bag through the loaded reward count",
                 "[join][saves][records][rewards][load][req:features/session:R2]")
{
    REQUIRE(host.Grant({token, 2}));
    REQUIRE(host.Grant({token, 3}));
    host.Movement().Change({MotionChange::Start, {first, {}, 800, {hall, 15}}});
    const auto beforeBen = SaveNow();
    Arrive();
    REQUIRE(awayBag.bag[StackKey{token}] == 5);
    REQUIRE(host.Grant({token, 4}));
    guest.Movement().Change({MotionChange::Start, {second, {}, 900, {hall, 51}}});
    guest.Actors().Report(Dressed(second));
    Tap(guest);
    Frame(6);
    REQUIRE(awayBag.bag[StackKey{token}] == 9);
    REQUIRE(awayBag.bag[plainMug] == 1);
    REQUIRE(host.Load(rewindWorld, beforeBen));
    Frame(24);
    REQUIRE(host.World() == rewindWorld);
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(homeBag.bag[StackKey{token}] == 5);
    CHECK(awayBag.bag[StackKey{token}] == 9);
    CHECK(awayBag.bag[plainMug] == 1);
    CHECK(awayBag.bag[StackKey{boots}] == 2);
    CHECK(awayBag.bag[StackKey{keepsake}] == 0);
    CHECK(guest.Items().Status()->objects.at(cup).present);
    REQUIRE(host.Movement().Current(second.actor));
    CHECK(host.Movement().Current(second.actor)->latest.place.x == 15);
    CHECK(host.Actors().Status()->actors.at(second.actor).record.actor.looks == Dressed(second).looks);
    const auto carried = Saved(SaveNow(), guestId);
    CHECK(carried.lastWorld == static_cast<StoryId>(world));
    CHECK(carried.receivedThrough == 2);
    CHECK(carried.bag.at(StackKey{token}) == 9);

    REQUIRE(host.Grant({token, 7}));
    Frame(4);
    CHECK(homeBag.bag[StackKey{token}] == 12);
    CHECK(awayBag.bag[StackKey{token}] == 16);
    const auto after = Saved(SaveNow(), guestId);
    CHECK(after.receivedThrough == 3);
    CHECK(after.bag.at(StackKey{token}) == 16);
}

TEST_CASE_METHOD(SaveGames, "A guest's character reaches the host's save, and loading that save brings it back",
                 "[join][saves][records][load][req:features/session:R3]")
{
    Arrive();
    REQUIRE(host.Grant({token, 6}));
    guest.Movement().Change({MotionChange::Start, {second, {}, 900, {hall, 75}}});
    guest.Actors().Report(Dressed(second));
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 901, {hall, 44}}});
    home.captured = Loop();
    home.Emit(source, Loop());
    InventoryOrders::Restock(*host.HostItems(), {plate, boots}, 4, 36);
    Tap(guest);
    Frame(12);
    const auto earlier = SaveNow();
    CHECK(Saved(earlier, guestId).receivedThrough == 1);
    REQUIRE(host.Grant({token, 20}));
    awayBag.bag[StackKey{boots}] += 9;
    guest.Items().Applied({StackKey{boots}, 9});
    const auto track = guest.Movement().Current(second.actor);
    REQUIRE(track);
    guest.Movement().Change({MotionChange::Teleport, {second, track->latest.action, 950, {hall, 93}}});
    InventoryOrders::Restock(*host.HostItems(), {plate, boots}, 100, 77);
    Frame(5);
    CHECK(awayBag.bag[StackKey{token}] == 26);
    CHECK(awayBag.bag[StackKey{boots}] == 11);
    CHECK(host.Movement().Current(second.actor)->latest.place.x == 93);
    REQUIRE_FALSE(guest.Load(rewindWorld, earlier));
    for (const auto stamp : {rewindWorld, nextWorld})
    {
        REQUIRE(host.Load(stamp, earlier));
        Frame(24);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(guest.World() == stamp);
        CHECK(host.World() == stamp);
        CHECK_FALSE(host.Load(world, earlier));
        CHECK(awayBag.bag[StackKey{token}] == 6);
        CHECK(awayBag.bag[StackKey{boots}] == 2);
        CHECK(awayBag.bag[plainMug] == 1);
        CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
        REQUIRE(guest.Movement().Current(second.actor));
        REQUIRE(away.player);
        CHECK(away.player->x == 75);
        CHECK(guest.Movement().Current(second.actor)->latest.place.x == 75);
        CHECK(guest.Movement().Current(second.actor)->writer == ben);
        REQUIRE(guest.Movement().Current(guard.actor));
        CHECK(guest.Movement().Current(guard.actor)->latest.place.x == 44);
        REQUIRE_FALSE(away.restores.empty());
        auto pose = Loop(1, 0);
        pose.next = {{guard, 1}};
        CHECK(away.restores.back() == pose);
        CHECK(awayActors.actors.at(guard.actor).key.world == stamp);
        CHECK(away.events.empty());
        InventoryOrders::Quote(*host.HostItems(), ben, {plate, boots}, {7, 4});
        REQUIRE(host.Grant({token, 1}));
        Frame(3);
        CHECK(awayBag.bag[StackKey{token}] == 7);
        CHECK(guest.Items().Status()->offers.at({plate, boots}).count == 4);
    }
}

TEST_CASE_METHOD(SaveGames, "A friend picks the retained character, a travelled one or a new one",
                 "[join][pick][records][rewards][req:features/session:R2]")
{
    REQUIRE(host.Grant({token, 2}));
    Arrive();
    host.Leave(ben);
    REQUIRE(host.Grant({token, 5}));
    Character choice{guestId, third, {{StackKey{token}, 33}}, static_cast<StoryId>(world), 999};
    int expected = 7;
    SECTION("This world has the character")
    {
    }
    SECTION("A character that played elsewhere returns with that progress")
    {
        choice.lastWorld = StoryId{15};
        expected = 38;
    }
    SECTION("Another character starts at zero")
    {
        choice.id = CharacterId{777};
        choice.bag.clear();
    }
    const auto preview = host.Preview(choice);
    REQUIRE(preview);
    CHECK(preview->bag.at(StackKey{token}) == expected);
    CHECK(preview->receivedThrough == 2);
    FakeInventory bag;
    FakeCopies actors;
    FakeSave port(bag, actors);
    Game fresh{world, cy, ana, third, {.inventory = bag, .saves = &port}};
    writer.onSave = [&] { host.Files({writer.key, writer.saved}); };
    REQUIRE(host.Enter(cy, choice));
    for (int i = 0; i < 20; ++i)
    {
        for (auto& packet : fresh.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        host.UpdateAt(++now);
        for (auto& packet : host.Outgoing())
        {
            REQUIRE(packet.destination == cy);
            fresh.Bind(ana).Receive(std::move(packet.bytes));
        }
        fresh.UpdateAt(now);
        host.BetweenFrames();
        fresh.BetweenFrames();
    }
    REQUIRE(fresh.Entry().phase == EntryPhase::Ready);
    CHECK(port.loads == 1);
    CHECK(bag.bag[StackKey{token}] == expected);
    CHECK(host.HostItems()->CountStack(cy, StackKey{token}) == expected);
}

TEST_CASE_METHOD(SaveGames, "Refusing a load resumes the old world but a failed revert stops shared edits",
                 "[load][req:features/session:R3]")
{
    const auto earlier = SaveNow();
    Arrive();
    writer.result = LoadResult::Pending;
    REQUIRE(host.Load(rewindWorld, earlier));
    CHECK_FALSE(host.HostItems());
    Frame(2);
    REQUIRE(writer.loads == 1);
    const auto load = writer.key;
    now += 250000;
    host.Loaded({{world, ActionId{998}}, LoadResult::Loaded});
    Frame(2);
    REQUIRE(host.Loading() == LoadResult::Pending);
    REQUIRE(host.World() == world);
    CHECK_FALSE(host.Grant({token, 1}));
    SECTION("Pre-revert refusal clears the fade and keeps the session")
    {
        host.Loaded({load, LoadResult::Refused});
        Frame(2);
        CHECK(writer.fades == 1);
        CHECK(host.Loading() == LoadResult::Refused);
        REQUIRE(host.HostItems());
        Tap(guest);
        Frame(5);
        CHECK(awayBag.bag[plainMug] == 1);
        host.Loaded({load, LoadResult::Loaded});
        Frame();
        CHECK(host.World() == world);
    }
    SECTION("Revert is destructive even if the final observation says refused")
    {
        host.Loaded({load, LoadResult::Reverting});
        Frame(2);
        REQUIRE(host.Loading() == LoadResult::Reverting);
        host.Loaded({load, LoadResult::Refused});
        Frame(3);
        CHECK(host.Loading() == LoadResult::Failed);
        CHECK_FALSE(host.HostItems());
        CHECK_FALSE(host.SavingRecords());
        CHECK_FALSE(host.SavePoint());
        CHECK_FALSE(host.Load(nextWorld, earlier));
        CHECK_FALSE(host.Items().PickUp(cup));
        CHECK_FALSE(homeBag.held);
        CHECK(writer.fades == 0);
        CHECK(writer.loads == 1);
    }
    SECTION("The confirmed load may take a long time")
    {
        const auto update = writer.FinishLoad();
        REQUIRE(update.transfer);
        host.Loaded(*update.transfer);
        Frame(23);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(guest.World() == rewindWorld);
        CHECK(host.World() == rewindWorld);
    }
}

TEST_CASE_METHOD(SaveGames, "A guest whose load fails leaves the rest of the party playing",
                 "[join][load][req:features/session:R3]")
{
    reader.result = GENERATE(LoadResult::Failed, LoadResult::Refused);
    REQUIRE(host.Enter(ben, brought));
    Frame();
    PickUp();
    Frame(12);
    REQUIRE(reader.loads == 1);
    CHECK(guest.Loading() == reader.result);
    CHECK(reader.fades == (reader.result == LoadResult::Refused ? 1 : 0));
    REQUIRE(host.HostItems());
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 0);
    Tap(host);
    Frame(4);
    CHECK(homeBag.bag[plainMug] == 1);
    CHECK(host.SavingRecords());
    CHECK(host.Enter(cy, {CharacterId{803}, third}));
}

TEST_CASE_METHOD(SaveGames, "A newer rewind supersedes even a complete image still queued for native load",
                 "[join][load][save-sync][req:features/session:R3]")
{
    Arrive();
    const auto earlier = SaveNow();
    REQUIRE(host.Load(rewindWorld, earlier));
    for (int i = 0; i < 20 && guest.World() != rewindWorld; ++i)
        Frame();
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Waiting);

    // Let the host see the acknowledgement and queue every chunk. Hold the guest's next receive pass.
    for (auto& packet : guest.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    const auto hostFrame = [&] {
        host.UpdateAt(now++);
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        host.BetweenFrames();
        homeActors.Render();
    };
    for (int i = 0; i < 20; ++i)
        hostFrame();
    REQUIRE(host.AcceptingInput());
    REQUIRE(host.Load(nextWorld, earlier));
    for (int i = 0; i < 20 && host.World() != nextWorld; ++i)
        hostFrame();
    REQUIRE(host.World() == nextWorld);
    guest.UpdateAt(now);
    guest.BetweenFrames();
    REQUIRE(guest.World() == nextWorld);
    CHECK(reader.loads == 1);
    Frame(25);
    CHECK(reader.loads == 2);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().fromStore); // The first image finished decoding before the second transition.
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 41);
}

TEST_CASE_METHOD(SaveGames, "A host load drops pending capture, retained edits and late files from the old world",
                 "[join][load][save-sync][req:features/session:R3]")
{
    const auto earlier = SaveNow();
    REQUIRE(host.Enter(ben, brought));
    Frame(2);
    const auto pending = writer.key;
    const auto files = writer.saved;
    Tap(host);
    Frame(3);
    REQUIRE(host.Load(rewindWorld, earlier));
    host.Files({pending, files});
    Frame(10);
    CHECK(reader.loads == 0);
    CHECK(guest.Entry().phase == EntryPhase::Failed);
    REQUIRE(host.World() == rewindWorld);
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(homeBag.bag[plainMug] == 0);
    CHECK(host.SavingRecords());
    CHECK(host.Enter(cy, {CharacterId{803}, third}));
}

TEST_CASE_METHOD(SaveGames, "A save assigning the same actor to two current players is refused before native load",
                 "[join][load][req:features/session:R3]")
{
    Arrive();
    auto previous = SaveNow();
    auto records = ReadRecords(previous);
    REQUIRE(records);
    REQUIRE(records->characters.size() == 2);
    records->characters.back().body = records->characters.front().body;
    previous.coSave = ProjectCoSave(previous.coSave, WriteRecords(*records)).value();
    CHECK_FALSE(host.Load(nextWorld, previous));
    Frame(3);
    CHECK(writer.loads == 0);
    CHECK(host.World() == world);
    CHECK(host.HostItems());
}

TEST_CASE_METHOD(BodyGames, "A saved body keeps its last position without reviving the old writer or its victim",
                 "[load][movement][kill-move][req:features/kill-moves:R3][req:features/physics:R1]")
{
    const auto save = [&] {
        REQUIRE(host.Save());
        Frame(5);
        REQUIRE(host.Saving() == SaveResult::Writing);
        host.Files({home.files.key, home.files.saved});
        Frame(2);
        REQUIRE(host.Saving() == SaveResult::Saved);
        return home.files.saved;
    };
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {hall, 58}}});
    Frame(5);
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    host.Actors().Report(dead);
    Frame(4);
    const auto before = save();
    REQUIRE(host.Load(rewindWorld, before));
    Frame(48);
    REQUIRE(away.game.Entry().phase == EntryPhase::Ready);
    REQUIRE(host.World() == rewindWorld);
    const auto* rest = host.Movement().Current(guard.actor);
    REQUIRE(rest);
    CHECK(rest->latest.place == Location{hall, 58});
    CHECK(rest->writer == ana);
    CHECK(rest->resting);
    CHECK(rest->driver == ActorLife{});
    const auto claim = rest->latest.action;

    // An early alive report from the same life cannot undo the loaded death.
    host.Actors().Report(Dressed(guard));
    home.native.Add(fallen, 58, BodyPhase::Dead).held = true;
    Frame(5);
    const auto* dragged = host.Movement().Current(guard.actor);
    REQUIRE(dragged);
    CHECK(dragged->driver == first);
    CHECK(dragged->latest.action != claim);
    const auto held = home.Track(fallen);
    REQUIRE(held.dragger == first);
    CHECK(held.latest.action == dragged->latest.action);
    CHECK_FALSE(held.resting);
    home.native.Move(fallen, 110);
    home.native.At(fallen).sample.parts.back().position.z = 19;
    Frame(5);
    const auto during = save();
    const auto saved = ReadRecords(during);
    REQUIRE(saved);
    const auto row =
        std::ranges::find_if(saved->actors, [](const ActorRecord& aRow) { return aRow.actor.body == guard; });
    REQUIRE(row != saved->actors.end());
    CHECK(row->actor.state.dead);
    REQUIRE(saved->bodies.size() == 1);
    CHECK(saved->bodies.front().parts == home.native.At(fallen).sample.parts);

    // Load an unheld ragdoll elsewhere so the saved bones must actually be presented.
    home.native.Add(fallen, 295, BodyPhase::Dead);
    REQUIRE(host.Load(nextWorld, during));
    Frame(48);
    REQUIRE(host.World() == nextWorld);
    const auto restored = home.Track(fallen);
    CHECK(restored.writer == ana);
    CHECK(restored.resting);
    CHECK(restored.dragger == ActorLife{});
    CHECK(restored.latest.root.x == 110);
    CHECK(restored.latest.parts == saved->bodies.front().parts);
    CHECK(home.native.At(fallen).sample.root.x == 110);
    CHECK(home.native.At(fallen).sample.parts == saved->bodies.front().parts);
}

TEST_CASE("Restoring a position from an earlier session accepts movement immediately",
          "[load][copy-clock][req:features/session:R3]")
{
    SaveGames old;
    old.home.player = Location{hall, 10};
    old.now = 240000;
    old.Frame(5);
    const auto saved = old.SaveNow();
    SaveGames next;
    next.home.player = Location{hall, 20};
    REQUIRE(next.host.Load(nextWorld, saved));
    next.Frame(20);
    const auto* current = next.host.Movement().Current(first.actor);
    REQUIRE(current);
    CHECK(current->latest.place == *next.home.player);
    CHECK(current->latest.tick <= next.now);
}

TEST_CASE_METHOD(SaveGames, "A host resumes grants after a deferred bag install",
                 "[load][rewards][req:features/session:R3]")
{
    const auto saved = SaveNow();
    homeBag.reader = true;
    REQUIRE(host.Load(nextWorld, saved));
    Frame(6);
    REQUIRE(host.World() == nextWorld);
    CHECK_FALSE(host.Grant({kGold, 5}));
    homeBag.reader = false;
    Frame(8);
    REQUIRE(host.Grant({kGold, 5}));
    Frame(5);
    CHECK(host.HostItems()->CountItem(ana, kGold) == 17);
    CHECK(homeBag.bag.at(goldStack) == 17);
}

TEST_CASE_METHOD(SaveGames, "The first graph in a loaded world can replace a saved high generation",
                 "[load][animation][req:features/animation:R3]")
{
    host.Actors().Report(Dressed(guard));
    home.Emit(source, Loop(17, 240000));
    Frame(6);
    Arrive();
    const auto save = SaveNow();
    REQUIRE(host.Load(nextWorld, save));
    Frame(26);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    auto fresh = source;
    fresh.world = nextWorld;
    home.local[guard.actor] = fresh;
    auto pose = Loop(1, now - 100);
    pose.state = "IdleReady";
    home.Emit(fresh, pose);
    Frame(5);
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.restores.back() == pose);
}

TEST_CASE_METHOD(SaveGames, "A late guest sees fresh movement and graph updates after a long idle",
                 "[join][copy-clock][req:features/animation:R4]")
{
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 1000, {hall, 4}}});
    const auto pose = Loop(1, 1000);
    home.Emit(source, pose);
    Frame(4);
    auto sample = host.Movement().Current(guard.actor)->latest;
    sample.tick = 1100;
    host.Movement().Change({MotionChange::Rest, sample});
    Frame(4);
    now = 31000;
    Arrive();
    sample = host.Movement().Current(guard.actor)->latest;
    sample.tick = now;
    host.Movement().Change({MotionChange::Start, sample});
    Frame(3);
    sample = host.Movement().Current(guard.actor)->latest;
    sample.tick += 100;
    sample.place.x = 14;
    host.Movement().Report({sample, {}});
    home.Emit(source, {pose.next, {Event(9), StepAt(sample.tick)}});
    now += 210;
    Frame(6);
    CHECK(away.positions.at(guard.actor).x >= 14);
    CHECK(away.events.size() == 1);
}

TEST_CASE_METHOD(SaveGames,
                 "Leaving keeps the selected skills, effects and knowledge private to the authenticated account",
                 "[join][records][knowledge][req:features/session:R2]")
{
    brought.account = 707;
    auto& sheet = brought.sheet.emplace();
    sheet.name = "Bryn";
    sheet.base = "player base";
    sheet.level = 19;
    for (uint8_t value = 6; value <= 26; ++value)
        sheet.values[value] = 50;
    sheet.values[32] = 300;
    sheet.values[133] = 2;
    for (auto value : {24, 25, 26, 32})
        sheet.permanent[value] = sheet.values[value];
    sheet.skills[4] = {57, 12.5f, 50, 1};
    sheet.perks[23] = 1;
    sheet.ingredients[31] = {5, 3};
    sheet.enchantments = {25};
    sheet.personal.effects.push_back({55, 0, 9, 20});
    sheet.personal.cooldowns[25] = 1.25f;
    sheet.personal.counters[0xed06d] = 0.f;
    sheet.personal.counters[0xfe0aa801] = 9.f;
    sheet.personal.favorites.push_back({StackKey{boots}, 3});
    sheet.words = {41, 42};
    sheet.personal.damage[0] = -8.f;
    sheet.personal.rightSpell = 51;
    writer.inheritedSheet = sheet;
    const auto snapshot = ReadCharacter(writer);
    REQUIRE(snapshot.sheet == sheet);
    writer.inheritedSheet.base.clear();
    const auto incomplete = ReadCharacter(writer);
    CHECK_FALSE(incomplete.sheet);
    CHECK_FALSE(incomplete.problem.empty());
    reader.shouts = {{32, 33}, {32}, {41}};
    reader.inheritedSheet.words = {43};
    reader.inheritedSheet.perks[99] = 2;
    reader.inheritedSheet.personal.rightSpell = 52;
    reader.inheritedSheet.personal.counters[0xed06d] = 3.f;
    reader.afterEffects.damage[0] = -2.f;
    StackKey worn{ItemId{502}};
    worn.wornLeft = true;
    brought.bag[worn] = 1;
    Arrive();
    CHECK(reader.calls == std::vector<std::string>{"base", "skills", "shouts", "learned", "talents", "knowledge",
                                                   "discoveries", "learned", "equipment", "equipment", "hands",
                                                   "select", "select", "favorites", "globals", "effects", "condition",
                                                   "finish"});
    CHECK(reader.added == std::vector<uint32_t>{33});
    CHECK(reader.talents.unlockWords == std::vector<uint32_t>{41});
    CHECK(reader.talents.lockWords == std::vector<uint32_t>{43});
    CHECK(reader.talents.removePerks == std::vector<uint32_t>{99});
    CHECK(reader.discoveries.learnEnchantments == sheet.enchantments);
    CHECK(reader.selections == std::vector<Personal::Selection>{{1, 0}, {1, 51}});
    CHECK(reader.favorites == sheet.personal.favorites);
    CHECK(reader.inheritedSheet.personal.counters == sheet.personal.counters);
    CHECK(reader.whenPersonal.at(StackKey{boots}) == 2);
    CHECK(reader.whenPersonal.at(worn) == 1);
    CHECK(reader.casts == std::vector<uint32_t>{55});
    CHECK(reader.deltas.damage[0] == -6.f);
    const ScriptCause picker{world, {{}, {}, ben, second}};
    const auto prior = host.ScriptInput()->View();
    CHECK(DirectTest::Counter(*prior, picker, 0xed06d) == 0.f);
    REQUIRE(DirectTest::Counter(*prior, picker, 0xfe0aa801) == 9.f);
    const auto counters = [](const ScriptView& view) {
        const auto member = std::ranges::find(view.party, ben, &ScriptMember::player);
        REQUIRE(member != view.party.end());
        return member->counters;
    };
    ++sheet.level;
    guest.ReportCharacter(guestId, second, sheet);
    Frame(5);
    const auto updated = host.PlayingCharacter(ben);
    REQUIRE(updated);
    CHECK(updated->sheet == sheet);
    CHECK(counters(*prior) == counters(*host.ScriptInput()->View()));
    sheet.personal.counters[0xfe0aa801] = 14.f;
    guest.ReportCharacter(guestId, second, sheet);
    Frame(5);
    CHECK(counters(*prior) != counters(*host.ScriptInput()->View()));
    CHECK(DirectTest::Counter(*host.ScriptInput()->View(), picker, 0xfe0aa801) == 14.f);
    CHECK(DirectTest::Counter(*prior, picker, 0xfe0aa801) == 9.f);
    const auto captured = SaveNow();
    CHECK(Saved(captured, guestId).sheet == sheet);
    CHECK(host.SavedCharacters(707).empty());
    host.Leave(ben);
    REQUIRE(host.SavedCharacters(707).size() == 1);
    CHECK(host.SavedCharacters(707).front().sheet == sheet);
    CHECK(host.SavedCharacters(0).empty());
    CHECK(host.SavedCharacters(708).empty());
    brought.account = 708;
    CHECK_FALSE(host.Preview(brought));
    CHECK_FALSE(host.Enter(cy, brought));
}

TEST_CASE_METHOD(SaveGames, "A queued player move is submitted once and a missing arrival does not fail installation",
                 "[load][movement][req:features/session:R3]")
{
    brought.position = Location{hall, 150};
    Installation install(brought, now);
    awayBag.bag = brought.bag;
    away.player = Location{hall, 20};
    away.deferPlacement = true;
    REQUIRE(install.Apply(reader, now, &away));
    install.InventorySettled();
    for (int frame = 1; frame <= 3; ++frame)
        CHECK_FALSE(install.Apply(reader, now + frame, &away));
    CHECK(away.placements == 1);
    CHECK(install.Current() == Installation::Step::Placement);
    CHECK_FALSE(install.Apply(reader, now + 180000, &away));
    CHECK(install.Current() == Installation::Step::Finished);
    CHECK(install.Problem().empty());
    CHECK(away.placements == 1);
}

namespace
{
void Share(SaveGames& aGames, const NativeSave& aSave)
{
    const auto distribution = aGames.host.Distribution();
    REQUIRE(distribution);
    aGames.host.Distribute(PrepareWorld(aSave, *distribution));
    aGames.Frame();
}

void FinishSharing(SaveGames& aGames)
{
    for (int i = 0; i < 6; ++i)
    {
        aGames.now += 125;
        aGames.Frame();
    }
}
} // namespace

TEST_CASE_METHOD(SaveGames, "A background save sends no world bytes on two reloads and applies each new private key",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    REQUIRE(host.Grant({token, 4}));
    Frame(4);
    const auto files = SaveNow();
    Share(*this, files);
    FinishSharing(*this);
    REQUIRE(guest.Transfer().ahead == 1);
    REQUIRE(reader.loads == 1);
    const auto image = ShareWorld(files);
    REQUIRE(image);
    const auto copy = held->Verified(image->Id);
    REQUIRE(copy);
    const auto shared = SaveTransfer::Unpack(copy->Data);
    REQUIRE(shared);
    CHECK_FALSE(ReadCoSave(shared->CoSave));
    CHECK(shared->CoSave.contains("other plugin"));
    REQUIRE(host.Grant({token, 9}));
    Frame(3);
    for (const auto stamp : {rewindWorld, nextWorld})
    {
        REQUIRE(host.Load(stamp, files));
        Frame(25);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(guest.Transfer().fromStore);
        CHECK(guest.Transfer().payloadBytes == 0);
        CHECK_FALSE(guest.Transfer().retried);
        CHECK(reader.loaded.game == files.game);
        const auto records = ReadRecords(reader.loaded);
        REQUIRE(records);
        CHECK(records->key.world == stamp);
        REQUIRE(records->characters.size() == 1);
        CHECK(records->characters.front().id == guestId);
        CHECK(awayBag.bag.at(StackKey{token}) == 4);
    }
}

TEST_CASE_METHOD(SaveGames, "An unseen world comes as a difference once and then loads from the guest store",
                 "[join][save-cache][req:features/session:R3]")
{
    const auto before = SaveNow();
    Arrive();
    REQUIRE(host.Load(rewindWorld, before));
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().againstHeld);
    CHECK(guest.Transfer().payloadBytes > 0);
    CHECK_FALSE(guest.Transfer().fromStore);
    CHECK(reader.loaded.game == before.game);
    REQUIRE(host.Load(nextWorld, before));
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().fromStore);
    CHECK(guest.Transfer().payloadBytes == 0);
}

TEST_CASE_METHOD(SaveGames, "A newer background save supersedes a partial one while the party keeps playing",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    const auto firstSave = SaveNow();
    Share(*this, firstSave);
    const auto firstImage = ShareWorld(firstSave);
    REQUIRE(firstImage);
    REQUIRE_FALSE(held->Verified(firstImage->Id));
    auto later = firstSave;
    later.game.back() ^= 1;
    const auto latest = ShareWorld(later);
    REQUIRE(latest);
    Share(*this, later);
    REQUIRE(host.Grant({token, 1}));
    Frame(10);
    CHECK(host.Transfer().superseded == 1);
    CHECK(guest.Transfer().ahead == 0);
    FinishSharing(*this);
    CHECK(guest.Transfer().aheadDropped == 1);
    CHECK(guest.Transfer().ahead == 1);
    CHECK(awayBag.bag.at(StackKey{token}) == 1);
    REQUIRE(held->Verified(latest->Id));
    CHECK_FALSE(held->Verified(firstImage->Id));
    REQUIRE(host.Load(rewindWorld, firstSave));
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().againstHeld);
    CHECK(reader.loaded.game == firstSave.game);
}

TEST_CASE_METHOD(SaveGames, "A lost or damaged advertised save gets a single full replacement before loading",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    const auto files = SaveNow();
    Share(*this, files);
    FinishSharing(*this);
    const auto image = ShareWorld(files);
    REQUIRE(image);
    REQUIRE(held->Verified(image->Id));
    REQUIRE(host.Load(rewindWorld, files));
    for (int frame = 0; frame < 6 && guest.World() != rewindWorld; ++frame)
        Frame();
    REQUIRE(guest.World() == rewindWorld);
    SECTION("evicted after announcing its id")
    {
        held->Forget(image->Id);
    }
    SECTION("same id, corrupt data")
    {
        held->Keep(std::make_shared<const SaveTransfer::Image>(image->Id, "damage"));
    }
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().retried);
    CHECK_FALSE(guest.Transfer().fromStore);
    CHECK_FALSE(guest.Transfer().againstHeld);
    CHECK(guest.Transfer().payloadBytes > 0);
    REQUIRE(held->Verified(image->Id));
    CHECK(reader.loaded.game == files.game);
    CHECK(reader.loads == 2);
}

TEST_CASE_METHOD(SaveGames, "A guest losing its difference base before or during transfer still receives the right world",
                 "[join][save-cache][req:features/session:R3]")
{
    const auto older = SaveNow();
    Arrive();
    const auto base = ShareWorld(writer.saved);
    REQUIRE(base);
    REQUIRE(held->Verified(base->Id));
    const auto damage = [&] { held->Keep(std::make_shared<const SaveTransfer::Image>(base->Id, "damage")); };
    SECTION("base corrupted before the reload")
    {
        damage();
        REQUIRE(host.Load(rewindWorld, older));
    }
    SECTION("base corrupted while the difference is arriving")
    {
        REQUIRE(host.Load(rewindWorld, older));
        for (int frame = 0; frame < 10 && guest.Entry().phase != EntryPhase::Transfer; ++frame)
            Frame();
        REQUIRE(guest.Entry().phase == EntryPhase::Transfer);
        damage();
    }
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().retried);
    CHECK_FALSE(guest.Transfer().againstHeld);
    CHECK(guest.Transfer().payloadBytes > 0);
    CHECK(reader.loaded.game == older.game);
    CHECK(reader.loads == 2);
}

TEST_CASE_METHOD(SaveGames, "A quiet host shares nothing and a changed save uses the acknowledged world as its base",
                 "[join][save-cache][req:features/session:R3]")
{
    CHECK_FALSE(host.Distribution());
    Arrive();
    const auto files = SaveNow();
    const auto firstImage = ShareWorld(files);
    REQUIRE(firstImage);
    Share(*this, files);
    Frame(50);
    CHECK(guest.Transfer().ahead == 0);
    FinishSharing(*this);
    REQUIRE(guest.Transfer().ahead == 1);
    const auto sent = guest.Transfer().aheadBytes;
    REQUIRE(sent > NotifySaveChunk::kMaxData);
    const auto agreed = host.Distribution();
    REQUIRE(agreed);
    REQUIRE(*agreed);
    CHECK((*agreed)->Id == firstImage->Id);
    CHECK(PrepareWorld(files, *agreed).stream.Data.empty());

    auto updated = files;
    updated.game.back() ^= 1;
    const auto replacement = ShareWorld(updated);
    REQUIRE(replacement);
    Share(*this, updated);
    FinishSharing(*this);
    CHECK(guest.Transfer().ahead == 2);
    CHECK(guest.Transfer().aheadBytes - sent < 512);
    REQUIRE(held->Verified(replacement->Id));
    REQUIRE(host.Load(rewindWorld, updated));
    Frame(25);
    CHECK(guest.Transfer().fromStore);
    CHECK(reader.loaded.game == updated.game);
}

TEST_CASE_METHOD(SaveGames, "A busy guest verifies one save at a time without blocking play or the next load",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    reader.delayDecode = true;
    const auto files = SaveNow();
    const auto shared = ShareWorld(files);
    REQUIRE(shared);
    Share(*this, files);
    FinishSharing(*this);
    REQUIRE(reader.decoding);
    REQUIRE(guest.Transfer().ahead == 0);
    CHECK_FALSE(held->Lookup(shared->Id));

    REQUIRE(host.Grant({token, 8}));
    Frame(4);
    CHECK(awayBag.bag.at(StackKey{token}) == 8);
    auto later = files;
    later.game.back() ^= 1;
    Share(*this, later);
    FinishSharing(*this);
    CHECK(guest.Transfer().aheadDropped == 1);
    REQUIRE(host.Load(rewindWorld, files));
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(reader.loaded.game == files.game);
    CHECK_FALSE(guest.Transfer().fromStore);

    // The new world has its own cache offer. The old completion cannot replace it.
    const auto loaded = held->Lookup(shared->Id);
    REQUIRE(loaded);
    reader.decoding->set_value({shared});
    Frame(3);
    CHECK(held->Lookup(shared->Id) == loaded);
    CHECK(guest.Transfer().ahead == 0);
}

TEST_CASE_METHOD(SaveGames, "A guest withdraws a corrupt prefix and verifies the next background save in full",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    const auto files = SaveNow();
    Share(*this, files);
    FinishSharing(*this);
    REQUIRE(guest.Transfer().ahead == 1);
    const auto image = ShareWorld(files);
    REQUIRE(image);
    held->Keep(std::make_shared<const SaveTransfer::Image>(image->Id, "damaged"));
    auto later = files;
    later.game.back() ^= 1;
    Share(*this, later);
    FinishSharing(*this);
    CHECK_FALSE(held->Lookup(image->Id));
    CHECK(guest.Transfer().aheadDropped == 1);
    CHECK(guest.Transfer().ahead == 1);
    Share(*this, later);
    FinishSharing(*this);
    CHECK(guest.Transfer().ahead == 2);
    const auto replacement = ShareWorld(later);
    REQUIRE(replacement);
    REQUIRE(held->Verified(replacement->Id));
}

TEST_CASE_METHOD(SaveGames, "A guest with no offer does not force the party to resend a known world",
                 "[join][save-cache][req:features/session:R3]")
{
    Arrive();
    const auto files = SaveNow();
    Share(*this, files);
    FinishSharing(*this);
    REQUIRE(guest.Transfer().ahead == 1);
    REQUIRE(host.Join(cy, {third}));
    const auto pending = host.Distribution();
    REQUIRE(pending);
    REQUIRE(*pending);
    CHECK((*pending)->Id == ShareWorld(files)->Id);
}

TEST_CASE_METHOD(SaveGames, "With no guest offers yet the first background save uses no prefix",
                 "[join][save-cache][req:features/session:R3]")
{
    REQUIRE(host.Join(ben, {second}));
    const auto basis = host.Distribution();
    REQUIRE(basis);
    CHECK_FALSE(*basis);
}
