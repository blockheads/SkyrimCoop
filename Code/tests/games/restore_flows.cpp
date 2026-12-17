#include <algorithm>
#include <fake/BodyGames.h>
#include <fake/FakeQuests.h>
#include <fake/FakeScenes.h>
#include <fake/SaveGames.h>
#include <fake/TransportGames.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
#include <scenes/rules/Screen.h>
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
    home.player = Location{hall, 15};
    const auto beforeBen = SaveNow();
    Arrive();
    REQUIRE(awayBag.bag[StackKey{token}] == 5);
    REQUIRE(host.Grant({token, 4}));
    away.player = Location{hall, 51};
    now += 100;
    guest.Actors().Report(Dressed(second));
    Tap(guest);
    Frame(6);
    REQUIRE(awayBag.bag[StackKey{token}] == 9);
    REQUIRE(awayBag.bag[plainMug] == 1);
    REQUIRE(host.Movement().Current(second.actor));
    REQUIRE(host.Movement().Current(second.actor)->latest.place.x == 51);
    awayActors.player = Dressed(second);
    Resume(rewindWorld, beforeBen);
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
    Frame(5);
    CHECK(awayBag.bag[StackKey{token}] == 26);
    CHECK(awayBag.bag[StackKey{boots}] == 11);
    CHECK(host.Movement().Current(second.actor)->latest.place.x == 93);
    const auto local = host.PlayingCharacter(ana);
    REQUIRE(local);
    REQUIRE_FALSE(guest.ResumeHost(rewindWorld, *local, nullptr));
    const auto records = ReadRecords(earlier);
    REQUIRE(records);
    awayActors.player = Dressed(second);
    for (const auto stamp : {rewindWorld, nextWorld})
    {
        Resume(stamp, earlier);
        // Skyrim has loaded the NPC. The new world observes its current state
        // without reusing an action or a graph cursor from the previous session.
        host.Actors().Report(Dressed(guard));
        host.Movement().Change({MotionChange::Start, {guard, {}, now, {hall, 44}}});
        auto pose = Loop(1, now - 100);
        pose.next = {{guard, 1}};
        home.captured = pose;
        home.Emit(home.local.at(guard.actor), pose);
        Frame(24);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(guest.World() == stamp);
        CHECK(host.World() == stamp);
        CHECK_FALSE(host.ResumeHost(world, *local, &*records));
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
        CHECK(away.restores.back() == pose);
        CHECK(awayActors.actors.at(guard.actor).key.world == stamp);
        CHECK(away.events.empty());
        REQUIRE(host.Grant({token, 1}));
        Frame(3);
        CHECK(awayBag.bag[StackKey{token}] == 7);
    }
}

TEST_CASE_METHOD(SaveGames, "A merchant reopens from the loaded native inventory after a rewind",
                 "[records][load][barter][req:features/session:R3]")
{
    Arrive();
    constexpr HolderMenu counter{0x13486, 72, true};
    homeActors.population = std::vector<NpcObservation>{{counter.form, 22, Dressed({})}};
    auto& vendor = homeHolders.objects[counter.form];
    vendor = {22, {}, {{StackKey{boots}, 4}, {goldStack, 36}}};
    awayHolders.objects[counter.form].handle = counter.handle;
    now += 100; // Let the next NPC scan see the merchant.
    Frame(8);
    auto earlier = SaveNow();
    const auto nativeStock = vendor.items;
    auto records = ReadRecords(earlier);
    REQUIRE(records);
    REQUIRE(records->inventory.legacyStock.empty());
    // A v23 listing can be stale. The loaded merchant's real lists take precedence.
    records->inventory.legacyStock.push_back({SubjectId{counter.form}, boots, 1, 99, 1});
    earlier.coSave = ProjectCoSave(earlier.coSave, WriteRecords(*records)).value();
    const auto open = [&] {
        guest.Holders().Use({counter, {}, false, BarterPrice{}});
        Frame(8);
        REQUIRE(awayHolders.objects.at(counter.form).items == vendor.items);
    };
    open();
    guest.Holders().Use(
        {counter, HolderMove{HolderActions::Take, {StackKey{boots}, 1}}, false, BarterPrice{{}, 7, 36}});
    Frame(8);
    REQUIRE(vendor.items == Bag{{StackKey{boots}, 3}, {goldStack, 43}});
    REQUIRE(awayBag.bag.at(StackKey{boots}) == 3);

    // The native save owns merchant lists. The party record owns the customer's bag.
    awayActors.player = Dressed(second);
    Resume(rewindWorld, earlier);
    vendor.items = nativeStock;
    Frame(24);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag.at(StackKey{boots}) == 2);
    CHECK(awayBag.bag.at(goldStack) == 41);
    open();
    CHECK(awayHolders.objects.at(counter.form).items == nativeStock);
    const auto after = ReadRecords(SaveNow());
    REQUIRE(after);
    CHECK(after->inventory.legacyStock.empty());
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

TEST_CASE_METHOD(TransportGames, "Refusing a load resumes the old world but a failed revert stops shared edits",
                 "[transport][load][req:features/session:R3][req:features/session:E8]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    Connect();
    host.Playing()->HostItems()->Place({cup, plainMug, true});
    Until([&] { return guest.Playing()->Items().Status()->objects.contains(cup); });
    const auto old = local.native.input;
    REQUIRE(old);
    auto& frame = local.native.frame;
    frame.ordinary = LoadResult::Pending;
    frame.changingWorld = true;
    Step();
    REQUIRE_FALSE(old->CanAct());
    REQUIRE_FALSE(host.Held());
    REQUIRE(host.Playing()->World() == world);
    // An unrelated private completion cannot finish an ordinary load.
    host.Playing()->Loaded({{world, ActionId{998}}, LoadResult::Loaded});
    Step();
    CHECK_FALSE(old->CanAct());
    CHECK(local.files.loads == 0);
    const auto outcome = GENERATE(LoadResult::Refused, LoadResult::Failed, LoadResult::Loaded);
    CAPTURE(outcome);
    if (outcome == LoadResult::Refused)
    {
        const bool journal = GENERATE(false, true);
        local.native.journalFade = journal;
        frame.ordinary = LoadResult::Refused;
        frame.changingWorld = false;
        Step();
        REQUIRE(local.native.input == old);
        CHECK(old->CanAct());
        CHECK(local.native.notices == std::vector<std::string>{std::string(LoadRefusalNotice())});
        CHECK_FALSE(local.native.journalFade);
        CHECK(local.files.fades == (journal ? 1 : 0));
        Tap(*guest.Playing());
        Until([&] { return there.bag[plainMug] == 1; });
        CHECK(local.files.fades == (journal ? 1 : 0));
        CHECK(host.Playing()->World() == world);
        return;
    }

    frame.ordinary = LoadResult::Reverting;
    frame.ready = false;
    Step();
    REQUIRE(host.Held());
    CHECK(old->replaced.load());
    CHECK_FALSE(local.native.input);
    // A refusal after a revert is destructive. The host cannot let play resume in that world.
    if (outcome == LoadResult::Failed)
    {
        frame.ordinary = LoadResult::Refused;
        frame.changingWorld = false;
        Until([&] { return local.play.Idle() && guest.Closed(); });
        CHECK(host.Reason() == JoinReason::HostLoadFailed);
        CHECK_FALSE(host.Playing());
        CHECK_FALSE(old->CanAct());
        CHECK_FALSE(here.held);
        CHECK(local.files.fades == 0);
        CHECK(local.files.loads == 0);
    }
    else
    {
        now += 250000; // No arrival deadline while Skyrim is still loading.
        local.native.nextWorld = rewindWorld;
        frame.ordinary = LoadResult::Loaded;
        frame.changingWorld = false;
        frame.ready = true;
        Until([&] { return guest.InParty() && guest.Playing()->World() == rewindWorld; });
        CHECK(host.Playing()->World() == rewindWorld);
        CHECK(visitor.files.loads == 2);
        CHECK_FALSE(old->CanAct());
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
    Resume(rewindWorld, earlier);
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
    Resume(nextWorld, earlier);
    hostFrame(); // Deliver the new transition behind the old image before the guest pumps either.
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
                 "[join][load][save-sync][req:features/session:R3][req:features/session:R6]")
{
    const auto earlier = SaveNow();
    REQUIRE(host.Enter(ben, brought));
    Frame(2);
    const auto pending = writer.key;
    const auto files = writer.saved;
    Tap(host);
    Frame(3);
    Resume(rewindWorld, earlier);
    host.Files({pending, files});
    Frame(10);
    CHECK(reader.loads == 0);
    CHECK(guest.Entry().phase == EntryPhase::Failed);
    REQUIRE(host.World() == rewindWorld);
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text == "A guest couldn't join because you loaded a save.");
    CHECK(host.Items().Status()->objects.at(cup).present);
    CHECK(homeBag.bag[plainMug] == 0);
    CHECK(host.SavingRecords());
    CHECK(host.Enter(cy, {CharacterId{803}, third}));
}

TEST_CASE_METHOD(SaveGames, "A historical seat collision cannot assign two current players the same actor",
                 "[join][load][req:features/session:R3]")
{
    Arrive();
    writer.inheritedSheet.name = "Loaded host";
    auto previous = SaveNow();
    auto records = ReadRecords(previous);
    REQUIRE(records);
    REQUIRE(records->characters.size() == 2);
    auto& roster = records->characters;
    const auto owner = std::ranges::find(roster, hostId, &Character::id);
    const auto visitor = std::ranges::find(roster, guestId, &Character::id);
    REQUIRE(owner != roster.end());
    REQUIRE(visitor != roster.end());
    visitor->body = owner->body;
    // The co-save authenticates the host. Skyrim supplies the loaded player, even when these copies disagree.
    REQUIRE(owner->sheet);
    owner->sheet->name = "Stale host";
    owner->bag[goldStack] = 900;
    writer.inheritedSheet.name = "Later host";
    homeBag.bag[goldStack] = 47;
    previous.coSave = ProjectCoSave(previous.coSave, WriteRecords(*records)).value();
    Resume(nextWorld, previous);
    Frame(32);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const auto local = host.PlayingCharacter(ana);
    const auto remote = host.PlayingCharacter(ben);
    REQUIRE(local);
    REQUIRE(remote);
    CHECK(local->id == hostId);
    CHECK(local->body == first);
    REQUIRE(local->sheet);
    CHECK(local->sheet->name == "Loaded host");
    CHECK(local->bag.at(goldStack) == 12);
    CHECK(homeBag.bag.at(goldStack) == 12);
    CHECK(remote->id == guestId);
    CHECK(remote->body == second);
    CHECK(guest.Actors().Status()->local == second);
    CHECK(awayBag.bag.at(goldStack) == 41);
}

TEST_CASE_METHOD(BodyGames, "A saved body keeps its last position without reviving the old writer or its victim",
                 "[load][movement][kill-move][req:features/kill-moves:R3][req:features/physics:R1]")
{
    const auto save = [&] {
        Frame(5);
        REQUIRE(home.files.Write(host.SavePoint()));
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
    const auto atRest = home.native.Add(fallen, 58, BodyPhase::Dead).sample.root;
    Frame(36);
    const auto before = save();
    home.files.Resume(host, rewindWorld, before);
    host.Actors().Report(dead);
    Frame(48);
    REQUIRE(away.game.Entry().phase == EntryPhase::Ready);
    REQUIRE(host.World() == rewindWorld);
    const auto* rest = host.Movement().Current(guard.actor);
    REQUIRE(rest);
    CHECK(rest->latest.place == atRest);
    CHECK(rest->writer == ana);
    CHECK(rest->resting);
    CHECK(rest->driver == ActorLife{});
    const auto claim = rest->latest.action;

    // An early alive report from the same life cannot undo the loaded death.
    host.Actors().Report(Dressed(guard));
    home.native.At(fallen).held = true;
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

    // Skyrim restores the host's bones from its ESS. Let the guest's rebuilt model
    // start elsewhere so the new writer has to present all the saved bones.
    home.native.Add(fallen, 295, BodyPhase::Dead);
    home.files.Resume(host, nextWorld, during);
    CHECK_FALSE(home.native.At(fallen).held);
    host.Actors().Report(dead);
    for (int i = 0; i < 32 && away.files.loads < 2; ++i)
        Frame();
    REQUIRE(away.files.loads == 2);
    away.native.Add(fallen, 295, BodyPhase::Dead);
    Frame(56);
    REQUIRE(away.game.Entry().phase == EntryPhase::Ready);
    REQUIRE(host.World() == nextWorld);
    const auto restored = home.Track(fallen);
    CHECK(restored.writer == ana);
    CHECK(restored.resting);
    CHECK(restored.dragger == ActorLife{});
    CHECK(restored.latest.root.x == 110);
    CHECK(restored.latest.parts == saved->bodies.front().parts);
    CHECK(home.native.At(fallen).sample.root.x == 110);
    CHECK(home.native.At(fallen).sample.parts == saved->bodies.front().parts);
    CHECK(away.Track(fallen).resting);
    CHECK(away.native.At(fallen).sample.root.x == 110);
    CHECK(away.native.At(fallen).sample.parts == saved->bodies.front().parts);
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
    next.Resume(nextWorld, saved);
    REQUIRE(next.home.player == Location{hall, 10});
    next.home.player = Location{hall, 20};
    next.Frame(20);
    const auto* current = next.host.Movement().Current(first.actor);
    REQUIRE(current);
    CHECK(current->latest.place == *next.home.player);
    CHECK(current->latest.tick <= next.now);
}

TEST_CASE_METHOD(TransportGames, "A host resumes grants after a deferred bag install",
                 "[transport][load][rewards][req:features/session:R3]")
{
    here.bag[goldStack] = 12;
    const StackKey removed{keepsake};
    here.bag[removed] = 1;
    Connect();
    auto& frame = local.native.frame;
    frame.ordinary = LoadResult::Reverting;
    frame.changingWorld = true;
    frame.ready = false;
    Step();
    REQUIRE(host.Held());
    local.native.nextWorld = nextWorld;
    frame.ordinary = LoadResult::Loaded;
    frame.changingWorld = false;
    frame.ready = true;
    here.reader = true;
    Step();
    REQUIRE(host.Playing());
    REQUIRE(host.Playing()->World() == nextWorld);

    // The host already owns the loaded bag. Only the second native read and the guest capture wait.
    const auto player = host.Playing()->Items().Status()->player;
    const auto during = GENERATE(true, false);
    if (during)
        REQUIRE(host.Playing()->Grant({kGold, 5}));
    for (int i = 0; i < 6; ++i)
        Step();
    CHECK(visitor.files.loads == 1);
    CHECK(here.bag.at(goldStack) == 12);
    // The native bag changed before its first free read. Neither removal can undo the
    // queued grant, and no old count should reappear when the menu closes.
    here.bag[goldStack] -= 2;
    here.bag.erase(removed);
    here.bag[plainMug] = 1;
    here.reader = false;
    Until([&] { return guest.InParty() && guest.Playing()->World() == nextWorld; });
    if (!during)
        REQUIRE(host.Playing()->Grant({kGold, 5}));
    Until([&] { return here.bag[goldStack] == 15 && there.bag[goldStack] == 5; });
    CHECK(host.Playing()->HostItems()->CountItem(player, kGold) == 15);
    CHECK(host.Playing()->HostItems()->CountStack(player, removed) == 0);
    CHECK_FALSE(here.bag.contains(removed));
    CHECK(host.Playing()->HostItems()->CountStack(player, plainMug) == 1);
    CHECK(here.bag.at(plainMug) == 1);
    CHECK(visitor.files.loads == 2);
}

TEST_CASE_METHOD(SaveGames, "The first graph in a loaded world can replace a saved high generation",
                 "[load][animation][req:features/animation:R3]")
{
    host.Actors().Report(Dressed(guard));
    home.Emit(source, Loop(17, 240000));
    Frame(6);
    Arrive();
    const auto save = SaveNow();
    Resume(nextWorld, save);
    host.Actors().Report(Dressed(guard));
    Frame(26);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const auto fresh = home.local.at(guard.actor);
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
        Resume(stamp, files);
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

TEST_CASE("A host load callback can reset a quest before the new journal accepts input",
          "[join][save-cache][quests][load-window][req:features/session:R3][req:party/the-partys:R1]")
{
    constexpr uint32_t lute = 0xd93fa;
    FakeQuests journal, copy;
    journal.records[lute] = {lute, kQuestRunning, 15, {15}};
    SaveGames games{{.quests = &journal}, {.quests = &copy}};
    const auto saved = games.SaveNow();
    games.Arrive();
    games.held->Keep(ShareWorld(saved));
    copy.records = journal.records;
    copy.notices.clear();
    games.writer.onHostLoad = [&] {
        journal.records[lute] = {lute};
        games.writer.justLoaded.resetQuests.push_back(lute);
    };
    games.Resume(rewindWorld, saved);
    games.Frame(32);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    CHECK(games.guest.Transfer().fromStore);
    CHECK(games.guest.Transfer().payloadBytes == 0);
    CHECK(copy.records == journal.records);
    CHECK(copy.notices.empty());
}

TEST_CASE("A cached reload catches up a quest and clears a fade that ended before guest projection",
          "[join][save-cache][quests][screen][req:features/session:R3][req:party/the-partys:R1]"
          "[req:general/arriving-later:R5]")
{
    constexpr uint32_t lute = 0xd93fa, fade = 0xf756e;
    FakeQuests journal, copy;
    FakeScenes screen, mirror;
    journal.records[lute] = {lute, kQuestRunning, 15, {15}};
    journal.log.push_back({lute, 15, 2});
    screen.images[fade] = {};
    SaveGames games{{.quests = &journal, .scenes = &screen}, {.quests = &copy, .scenes = &mirror}};
    const auto saved = games.SaveNow();
    games.Arrive();
    games.held->Keep(ShareWorld(saved));
    const auto savedImages = screen.images;
    games.writer.justLoaded.screenImages = CapturedImages(savedImages);
    const bool early = GENERATE(false, true);
    if (early)
        screen.images.erase(fade); // The native load returned, but the loading menu is still open.
    games.Resume(rewindWorld, saved);

    // Both game files contain the old journal and the held fade. The host ticks before
    // it can project the loaded save for the guest.
    copy.records = journal.records;
    copy.log = journal.log;
    copy.notices.clear();
    mirror.images = savedImages;
    constexpr uint32_t personal = 0x4e77d;
    mirror.images[personal] = {}; // A guest-local effect during entry.
    if (GENERATE(false, true))
        journal.records[lute] = {lute}; // A reset looks like a quest that never ran.
    else
    {
        journal.records[lute] = {lute, kQuestRunning, 20, {15, 20}};
        journal.log.push_back({lute, 20, 7});
        games.host.JournalInput()->Notice(journal.log.back());
    }
    games.host.JournalInput()->Changed(lute);
    if (!early)
        screen.images.erase(fade);
    games.Frame(32);

    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    CHECK(games.guest.Transfer().fromStore);
    CHECK(games.guest.Transfer().payloadBytes == 0);
    CHECK(copy.records == journal.records);
    CHECK(copy.log == journal.log);
    CHECK(copy.notices.empty());
    CHECK_FALSE(mirror.images.contains(fade));
    CHECK(mirror.images.contains(personal));
    CHECK(mirror.imageStarts == 0);
}

TEST_CASE_METHOD(SaveGames, "A same-size co-save edit from another plugin changes the world a guest loads",
                 "[join][save-cache][req:features/session:R3]")
{
    const auto original = SaveNow();
    Arrive();
    Resume(rewindWorld, original);
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(reader.loaded.coSave.find("other plugin") != std::string::npos);

    auto edited = original;
    const auto offset = edited.coSave.find("other plugin");
    REQUIRE(offset != std::string::npos);
    edited.coSave.replace(offset, 12, "fresh plugin");
    REQUIRE(edited.coSave.size() == original.coSave.size());
    REQUIRE(OrdinaryRecords(edited.coSave) == OrdinaryRecords(original.coSave));
    Resume(nextWorld, edited);
    Frame(25);

    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK_FALSE(guest.Transfer().fromStore);
    CHECK(guest.Transfer().payloadBytes > 0);
    CHECK(reader.loaded.coSave.find("fresh plugin") != std::string::npos);
    CHECK(reader.loaded.coSave.find("other plugin") == std::string::npos);
}

TEST_CASE_METHOD(SaveGames, "An unseen world comes as a difference once and then loads from the guest store",
                 "[join][save-cache][req:features/session:R3]")
{
    const auto before = SaveNow();
    Arrive();
    Resume(rewindWorld, before);
    Frame(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Transfer().againstHeld);
    CHECK(guest.Transfer().payloadBytes > 0);
    CHECK_FALSE(guest.Transfer().fromStore);
    CHECK(reader.loaded.game == before.game);
    Resume(nextWorld, before);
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
    Resume(rewindWorld, firstSave);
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
    Resume(rewindWorld, files);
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
        Resume(rewindWorld, older);
    }
    SECTION("base corrupted while the difference is arriving")
    {
        Resume(rewindWorld, older);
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
    Resume(rewindWorld, updated);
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
    Resume(rewindWorld, files);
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

TEST_CASE("A guest returns only the controls the host took before the joining save",
          "[screen][join][save-sync][req:party/the-partys:R10]")
{
    FakeScenes host, guest;
    SaveGames games{{.scenes = &host}, {.scenes = &guest}};
    constexpr auto mask = Control::move | Control::fight | Control::menus;
    const SceneSource quest{{world}, 99};
    const auto scene = [&](bool release) {
        REQUIRE(games.host.ScreenInput()->Post(quest, {.op = ScreenOp::Controls, .release = release, .flags = mask}));
        games.Frame(4);
    };
    const auto locked = GENERATE(0u, Control::fight);
    host.view.enabled &= ~locked; // Already unavailable before the quest.
    scene(false);
    REQUIRE(host.view.enabled == ~mask);
    games.writer.onSave = [&] { guest.view.enabled = host.view.enabled; }; // 68548 and 68549
    REQUIRE(games.host.Enter(ben, games.brought));
    games.Frame(4);
    REQUIRE(guest.view.enabled == ~mask);
    const auto ended = GENERATE(false, true);
    if (ended)
        scene(true);
    games.PickUp();
    games.Frame(18);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    if (!ended)
    {
        CHECK(guest.view.enabled == ~mask);
        scene(true);
    }
    CHECK(host.view.enabled == ~locked);
    CHECK(guest.view.enabled == ~locked);
}
