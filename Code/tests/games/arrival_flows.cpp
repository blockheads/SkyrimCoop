#include <Wire/NotifyMessageFactory.h>
#include <fake/SaveGames.h>
#include <fake/TravelGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(SaveGames, "A friend loads the captured cup, catches up quietly and enters the current loop",
                 "[join][save-sync][records][rewards][animation][req:features/session:R2]")
{
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {hall}}});
    auto loop = Loop();
    home.Emit(source, loop);
    Frame(4);
    REQUIRE(host.Movement().Current(guard.actor));
    auto sample = host.Movement().Current(guard.actor)->latest;

    REQUIRE(host.Enter(ben, brought));
    REQUIRE_FALSE(host.Enter(cy, brought));
    REQUIRE_FALSE(guest.SavingRecords());
    REQUIRE_FALSE(guest.SavePoint());
    REQUIRE(host.Grant({token, 2}));
    // An already-applied effect travelled through the host inbox after its serial update.
    homeBag.bag[goldStack] += 7;
    host.Items().Applied({goldStack, 7});
    host.BetweenFrames();
    REQUIRE(writer.saves == 0);
    Frame(4);
    REQUIRE(writer.saves == 1);
    const auto captured = ReadRecords(writer.saved);
    REQUIRE(captured);
    REQUIRE(captured->characters.size() == 1);
    CHECK(captured->characters[0].bag.at(goldStack) == 19);
    CHECK(captured->characters[0].receivedThrough == 1);
    CHECK(captured->inventory.objects.front().present);
    REQUIRE(captured->graphs == std::vector{loop});
    REQUIRE(captured->motion.front().latest == sample);
    const auto published = host.SavingRecords();
    REQUIRE(published);
    const auto party = ReadRecords(*published);
    REQUIRE(party);
    CHECK(party->characters == captured->characters);
    CHECK(party->rewards == captured->rewards);
    CHECK(party->inventory.objects.empty());
    CHECK(party->graphs.empty());
    CHECK(party->motion.empty());

    // Between save and file pickup, already past the immutable view.
    REQUIRE(host.Grant({token, 3}));
    host.HostItems()->Place({plate, plainMug, true});
    homeBag.objects[plate] = true;
    auto changed = Dressed(guard);
    changed.state.health.current = 85;
    host.Actors().Report(changed);
    Frame(2);
    PickUp();
    Frame();
    REQUIRE(guest.Entry().phase == EntryPhase::Transfer);
    REQUIRE(reader.loads == 0);

    // The reserved player cannot start a grab and has no share in a charge yet.
    CHECK_FALSE(guest.Items().PickUp(cup));
    CHECK_FALSE(awayBag.held);
    const QuantityContext script{Operation::WorldScript};
    CHECK(host.HostItems()->QuantityFor(ana, kGold, script) == 19);
    host.HostItems()->Charge({}, kGold, 6, script);
    Frame();
    REQUIRE(host.Items().Status()->objects.at(cup).present);
    CHECK(host.HostItems()->CountStack(ben, plainMug) == 0);
    Tap(host);
    homeBag.bag[StackKey{keepsake}] += 2;
    host.Items().Applied({StackKey{keepsake}, 2});
    sample.tick = 1080;
    sample.place.x = 125;
    host.Movement().Report({sample, {}});
    home.Emit(source, {loop.next, {Event(32), StepAt(1090)}});
    loop.next.operation += 2;
    ++loop.next.update;
    loop.tick = 1090;
    loop.state = "ForgeLoop@0.84";
    home.captured = loop;
    awayBag.reader = true;
    Frame(7);
    REQUIRE(reader.loads == 1);
    REQUIRE(reader.loaded.game == writer.saved.game);
    CHECK(reader.loaded.coSave.starts_with("SKSE"));
    CHECK(reader.loaded.coSave.contains("other plugin"));
    REQUIRE(reader.inherited.at(StackKey{keepsake}) == 8);
    REQUIRE(reader.inherited.at(goldStack) == 19);
    const auto guestRecords = ReadRecords(reader.loaded);
    REQUIRE(guestRecords);
    REQUIRE(guestRecords->characters.size() == 1);
    const auto& privateRow = guestRecords->characters.front();
    CHECK(privateRow.id == guestId);
    CHECK(privateRow.bag.at(StackKey{token}) == 2);
    CHECK(privateRow.receivedThrough == 0);
    CHECK_FALSE(privateRow.bag.contains(StackKey{keepsake}));
    CHECK(guestRecords->rewards.empty());
    REQUIRE(guestRecords->inventory.objects.size() == 1);
    CHECK(guestRecords->inventory.objects.front().present);
    CHECK(guestRecords->graphs.empty());
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 0);
    CHECK(host.HostItems()->QuantityFor(ana, kGold, script) == 13);

    awayBag.reader = false;
    guest.Items().ReadersFinished();
    Frame(19);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag[StackKey{keepsake}] == 0);
    CHECK(awayBag.bag[goldStack] == 41);
    CHECK(awayBag.bag[StackKey{boots}] == 2);
    CHECK(awayBag.bag[StackKey{token}] == 5);
    CHECK(awayBag.bag[plainMug] == 0);
    CHECK(homeBag.bag[StackKey{keepsake}] == 10);
    CHECK(homeBag.bag[plainMug] == 1);
    CHECK(homeBag.bag[StackKey{token}] == 5);
    CHECK(host.HostItems()->CountStack(ben, StackKey{token}) == 5);
    CHECK(host.HostItems()->QuantityFor(ana, kGold, script) == 54);
    CHECK(guest.Items().Status()->objects.at(plate).present);
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
    CHECK_FALSE(awayBag.objects.at(cup));
    CHECK(awayBag.removals == 1);
    CHECK(awayActors.actors.at(guard.actor).state.health.current == 85);
    REQUIRE(guest.Movement().Current(guard.actor));
    CHECK(guest.Movement().Current(guard.actor)->latest == sample);
    CHECK(away.positions.at(guard.actor).x == 125);
    CHECK(away.restores == std::vector{loop});
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    home.Emit(source, {loop.next, {Event(47), StepAt(1100)}});
    Frame(4);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 47);
}

TEST_CASE_METHOD(SaveGames, "A busy native inventory postpones capture while actor samples and graph inputs continue",
                 "[join][save][reentry][req:general/arriving-later:R4]")
{
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {hall}}});
    auto point = Loop();
    home.Emit(source, point);
    Frame(4);
    REQUIRE(host.Movement().Current(guard.actor));
    auto sample = host.Movement().Current(guard.actor)->latest;
    REQUIRE(host.Enter(ben, brought));
    homeBag.reader = true;
    REQUIRE(host.Grant({token, 4}));
    Frame(4);
    REQUIRE(writer.saves == 0);
    homeBag.reader = false;
    host.Items().ReadersFinished();
    for (int i = 0; i < 8; ++i)
    {
        auto actor = Dressed(guard);
        actor.state.health.current += static_cast<float>(i);
        host.Actors().Report(actor);
        ++sample.tick;
        ++sample.place.x;
        host.Movement().Report({sample, {}});
        home.Emit(source, {point.next, {StepAt(sample.tick)}});
        ++point.next.operation;
        ++point.next.update;
        Frame();
    }
    REQUIRE(writer.saves == 1);
    PickUp();
    Frame(15);
    CHECK(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag[StackKey{token}] == 4);
    REQUIRE(guest.Movement().Current(guard.actor));
    CHECK(guest.Movement().Current(guard.actor)->latest == sample);
}

TEST_CASE_METHOD(SaveGames, "A join that cannot finish says why and discards its batch",
                 "[join][save][req:features/session:R6]")
{
    REQUIRE(host.Enter(ben, brought));
    SECTION("A temporary refusal waits and times out")
    {
        writer.available = false;
        Frame(2);
        CHECK(guest.Entry().phase == EntryPhase::Waiting);
        CHECK_FALSE(host.SavePoint());
        CHECK(host.SavingRecords());
        CHECK(writer.saves == 0);
        now += 180001;
        Frame(2);
        CHECK(guest.Entry().phase == EntryPhase::TimedOut);
        CHECK(writer.saves == 0);
    }
    SECTION("The native call refuses")
    {
        writer.refuse = true;
        Frame(3);
        CHECK(writer.saves == 1);
        CHECK(writer.saved.game.empty());
        CHECK(guest.Entry().phase == EntryPhase::Refused);
    }
    SECTION("The native file callback reports failure")
    {
        Frame();
        host.Files({writer.key, {}});
        Frame(2);
        CHECK(writer.saves == 1);
        CHECK(guest.Entry().phase == EntryPhase::Failed);
    }
    SECTION("Leaving cuts off delayed success")
    {
        Frame();
        host.Leave(ben);
        host.Files({writer.key, writer.saved});
        Frame(5);
        CHECK_FALSE(host.PlayingCharacter(ben));
    }
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 0);
    CHECK(reader.loads == 0);
    writer.refuse = false;
    writer.available = true;
    const auto attempts = writer.saves;
    REQUIRE(host.Enter(cy, {brought.id, third}));
    host.BetweenFrames();
    CHECK(writer.saves == attempts + 1);
}

TEST_CASE_METHOD(SaveGames, "File pickup requires the same world, request and co-save",
                 "[join][save][records][req:general/arriving-later:R1]")
{
    const auto stale = SaveNow();
    const auto previous = writer.key;
    REQUIRE(host.Enter(ben, brought));
    Frame();
    host.Files({previous, writer.saved});
    host.Files({{nextWorld, writer.key.action}, writer.saved});
    host.Files({writer.key, stale});
    auto malformed = writer.saved;
    malformed.coSave.pop_back();
    host.Files({writer.key, malformed});
    Frame(5);
    CHECK(writer.saves == 2);
    CHECK(writer.key == guest.Entry().key);
    CHECK_FALSE(host.SavePoint());
    CHECK(host.SavingRecords());
    CHECK(guest.Entry().phase == EntryPhase::Waiting);
    CHECK(reader.loads == 0);
    PickUp();
    Frame(15);
    CHECK(reader.loads == 1);
    CHECK(guest.Entry().phase == EntryPhase::Ready);
}

TEST_CASE_METHOD(SaveGames, "A native transfer has to reach its host record before capture",
                 "[join][save-sync][req:general/arriving-later:R1]")
{
    constexpr HolderMenu chest{0x1a001, 71};
    StackKey claw{ItemId{0x39647}};
    claw.alias = SubjectId{0x396450000000b};
    claw.quest = true;
    homeBag.holders[claw.alias] = SubjectId{chest.form};
    homeBag.bound[claw.alias] = claw;
    homeHolders.objects[chest.form].handle = chest.handle;
    const bool reloading = GENERATE(false, true);
    if (reloading)
    {
        const auto saved = SaveNow();
        Arrive();
        held->Keep(ShareWorld(saved));
        Resume(rewindWorld, saved);
    }
    const auto before = writer.saves;
    // The list moved, but a menu still holds the player's bag during the required readback.
    homeHolders.duringWrite = [&] { homeBag.reader = true; };
    host.Holders().Use({chest});
    host.Holders().Use({chest, HolderMove{HolderActions::Take, {claw, 1}}});
    host.BetweenFrames();
    if (!reloading)
        REQUIRE(host.Enter(ben, brought));
    Frame(5);
    CHECK(homeBag.aliasEvents == 1);
    CHECK_FALSE(host.SavingRecords());
    CHECK(writer.saves == before);
    homeBag.reader = false;
    host.Items().ReadersFinished();
    Frame(3);
    // The old file still has the claw in the chest, even if the guest has that file cached.
    REQUIRE(writer.saves == before + 1);
    host.Files({writer.key, writer.saved});
    Frame(15);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Entry().key == writer.key);
    CHECK(reader.inherited.at(claw) == 1);
    CHECK(awayBag.holders.at(claw.alias) == SubjectId{0x14});
    CHECK(awayBag.bag.at(claw) == 1);
    CHECK(awayBag.aliasEvents == 0);
    CHECK(host.HostItems()->CountStack(ben, claw) == 1);
    CHECK_FALSE(guest.Items().Status()->lastMove);
    CHECK(homeBag.aliasEvents == 1);
}

TEST_CASE_METHOD(SaveGames, "A load callback can hand in a quest item acquired while playing solo",
                 "[join][save-cache][load-window][req:features/session:R3][req:general/arriving-later:R1]")
{
    // Solo Skyrim writes the new bag but keeps the existing party record, which predates the claw.
    const auto party = SaveNow();
    Arrive();
    StackKey claw{ItemId{0x39647}};
    claw.alias = SubjectId{0x396450000000b};
    claw.quest = true;
    homeBag.bag[claw] = 1;
    homeBag.bound[claw.alias] = claw;
    homeBag.holders[claw.alias] = SubjectId{0x14};
    const auto records = ReadRecords(party);
    REQUIRE(records);
    REQUIRE(writer.Write(records));
    const auto solo = writer.saved;
    held->Keep(ShareWorld(solo));
    const auto before = writer.saves;
    writer.onHostLoad = [&] {
        // The removal precedes the first player sample. The party record and that sample now agree.
        REQUIRE(homeBag.bag.erase(claw) == 1);
        homeBag.holders[claw.alias] = SubjectId{0x1a001};
        writer.justLoaded.playerTransfer = true;
    };
    Resume(rewindWorld, solo);
    Frame(5);
    REQUIRE(writer.saves == before + 1);
    host.Files({writer.key, writer.saved});
    Frame(20);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Entry().key == writer.key);
    CHECK_FALSE(reader.inherited.contains(claw));
    CHECK(awayBag.holders.at(claw.alias) == SubjectId{0x1a001});
    CHECK_FALSE(awayBag.bag.contains(claw));
}

TEST_CASE_METHOD(SaveGames, "A damaged save stream never reaches native load",
                 "[join][save][digest][req:features/session:R6]")
{
    REQUIRE(host.Enter(ben, brought));
    Frame();
    PickUp();
    host.UpdateAt(now);
    bool damaged = false;
    for (auto& packet : host.Outgoing())
    {
        Wire::Buffer::Reader in(packet.bytes);
        WorldId stamp{};
        Wire::Read(in, stamp);
        const auto message = NotifyMessageFactory{}.Extract(in);
        REQUIRE(message);
        if (const auto* piece = MessageAs<NotifySaveChunk>(*message))
        {
            auto corrupt = *piece;
            corrupt.Data.at(200) ^= 1;
            Wire::Buffer bytes;
            Wire::Buffer::Writer out(&bytes);
            Wire::Write(out, stamp);
            corrupt.Serialize(out);
            packet.bytes = bytes.ToString(out.Size());
            damaged = true;
        }
        guest.Bind(ana).Receive(std::move(packet.bytes));
    }
    REQUIRE(damaged);
    Frame(10);
    CHECK(guest.Entry().phase == EntryPhase::Failed);
    CHECK(reader.loads == 0);
    CHECK(host.HostItems()->CountStack(ben, goldStack) == 0);
}

TEST_CASE_METHOD(SaveGames, "A timeout behind the last save chunk cancels the load before Skyrim starts",
                 "[join][save][req:features/session:R6]")
{
    REQUIRE(host.Enter(ben, brought));
    Frame(2);
    PickUp();
    // Queue the whole transfer while the receiving game is stalled.
    for (int i = 0; i < 8; ++i)
    {
        host.UpdateAt(now++);
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
    }
    now += 180000;
    host.UpdateAt(now);
    Deliver();
    REQUIRE(guest.Entry().phase == EntryPhase::TimedOut);
    guest.BetweenFrames();
    CHECK(reader.loads == 0);
    CHECK(guest.Loading() == LoadResult::Playing);
}

TEST_CASE_METHOD(SaveGames, "A taken cup in an unloaded cell is removed on appearance without delaying entry",
                 "[join][loose][req:features/session:R2]")
{
    Tap(host);
    Frame(5);
    REQUIRE_FALSE(homeBag.objects.at(cup));
    homeBag.objects.erase(cup);
    Arrive();
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
    CHECK(awayBag.removals == 0);
    awayBag.objects[cup] = true;
    guest.Items().Appeared(world, cup);
    Frame(3);
    CHECK_FALSE(awayBag.objects.at(cup));
    CHECK(awayBag.removals == 1);
    CHECK(awayBag.bag[plainMug] == 0);
}

TEST_CASE_METHOD(SaveGames, "A key variant satisfies both catch-up and a grant during transfer",
                 "[join][rewards][req:party/the-partys:R4]")
{
    StackKey owned{token};
    owned.owner = ItemId{52};
    brought.bag[owned] = 1;
    REQUIRE(host.Grant({token, 1, true}));
    REQUIRE(host.Enter(ben, brought));
    REQUIRE(host.Grant({token, 1, true}));
    Frame(4);
    PickUp();
    Frame(18);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.HostItems()->CountItem(ben, token) == 1);
    CHECK(awayBag.bag.at(owned) == 1);
    CHECK(reader.inherited.at(StackKey{token}) == 1);
    CHECK(awayBag.CountStack(StackKey{token}) == 0);
    CHECK_FALSE(host.HostItems()->Contents(ben).contains(StackKey{token}));
}

TEST_CASE_METHOD(SaveGames, "Equipment without an engine readback cannot spin or admit the guest",
                 "[join][save-sync][req:features/session:R6]")
{
    StackKey ring{ItemId{215}};
    ring.worn = true;
    brought.bag[ring] = 1;
    reader.refuseEquipment = true;
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    PickUp();
    Frame(32);
    CHECK(reader.equipmentCalls == 1);
    CHECK(guest.Entry().phase == EntryPhase::Failed);
    CHECK(guest.Loading() == LoadResult::Failed);
    CHECK(host.Preview(brought));
}

TEST_CASE_METHOD(SaveGames, "An inventory that never becomes readable fails the whole arrival",
                 "[join][save-sync][req:features/session:R6]")
{
    awayBag.reader = true;
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    PickUp();
    Frame(35);
    REQUIRE(guest.Loading() == LoadResult::Loaded);
    now += 180000;
    Frame(2);
    CHECK(guest.Entry().phase == EntryPhase::Failed);
    CHECK(guest.LoadProblem() == "Timed out restoring equipment.");
    CHECK(reader.equipmentCalls == 0);
}

TEST_CASE("New and returning guests land at the host with its player, placed companion and dead guard",
          "[copies][join][join-placement][session][req:general/arriving-later:R1][req:features/travel:R3]")
{
    auto destination = inn;
    auto start = cave;
    SECTION("Another interior")
    {
    }
    SECTION("Four exterior cells outside the host's loaded grid")
    {
        destination = road;
        start = road;
        start.place.cell = SubjectId{0x108};
        start.place.x += 4 * 4096.f;
    }

    TravelingGame home{ana, first, destination, true};
    auto& host = home.game;
    REQUIRE(host.Join(ana, {first}, {}, hostId));
    constexpr ActorLife companion{SubjectId{0x1a696}, LifeId{1}};
    host.Actors().Report(Dressed(first));
    host.Actors().Report(Dressed(companion));
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {companion, {}, 900, destination.place}});
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, destination.place}});
    uint64_t now{1200};
    for (int i = 0; i < 4; ++i)
    {
        home.Frame(now);
        now += 16;
    }
    auto fallen = Dressed(guard);
    fallen.state.dead = true;
    fallen.state.health.current = 0;
    host.Actors().Report(fallen);
    home.Frame(now);

    home.files.onSave = [&] { host.Files({home.files.key, home.files.saved}); };
    for (const auto& [id, body] : {std::pair{ben, second}, std::pair{cy, third}})
    {
        // The same character comes back on a new connection, with another local cell and body.
        TravelingGame visitor{id, body, start, true};
        if (start.space)
            visitor.native.grid = {start.space, {{2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}}};
        Character choice{guestId, body};
        choice.lastWorld = static_cast<StoryId>(world);
        choice.position = start.place;
        REQUIRE(host.Enter(id, choice));
        for (int i = 0; i < 40; ++i)
        {
            for (auto& packet : visitor.game.Outgoing())
                host.Bind(id).Receive(std::move(packet.bytes));
            now += 16;
            home.Frame(now);
            for (auto& packet : host.Outgoing())
            {
                REQUIRE(packet.destination == id);
                visitor.game.Bind(ana).Receive(std::move(packet.bytes));
            }
            visitor.Frame(now);
            home.copies.Render();
            visitor.copies.Render();
        }
        REQUIRE(visitor.game.Entry().phase == EntryPhase::Ready);
        CHECK(visitor.files.loads == 1);
        CHECK(visitor.native.Here() == destination);
        CHECK(visitor.native.nativeMoves == 1);
        CHECK(home.native.Here() == destination);
        CHECK(home.native.nativeMoves == 0);
        REQUIRE(visitor.copies.actors.size() == 3);
        CHECK(visitor.copies.actors.at(first.actor).key.body == first);
        CHECK(visitor.copies.actors.at(companion.actor).key.form == 0x1a696);
        CHECK_FALSE(visitor.copies.actors.at(companion.actor).state.dead);
        CHECK(visitor.playback.positions.at(companion.actor) == destination.place);
        CHECK(visitor.copies.actors.at(guard.actor).key.body == guard);
        CHECK(visitor.copies.actors.at(guard.actor).state.dead);
        host.Leave(id);
        REQUIRE(visitor.game.ReleaseWorld());
        CHECK(visitor.copies.actors.empty());
    }
}

TEST_CASE("A guest that comes back twice in a row is with the party as soon as it stands by the host",
          "[join][travel][session][req:features/travel:R3]")
{
    // The host's file puts the guest where the host stood, so the join's recall can find it already there
    // (dialogue-guest-leaves-mid-line 20261220-122157: still travelling 11 s after the second return, cause open).
    const float off = GENERATE(0.f, 0.5f, 40.f);
    CAPTURE(off);
    TravelingGame home{ana, first, inn, true};
    auto& host = home.game;
    REQUIRE(host.Join(ana, {first}, {}, hostId));
    host.Actors().Report(Dressed(first));
    uint64_t now{1200};
    for (int i = 0; i < 4; ++i)
    {
        home.Frame(now);
        now += 16;
    }
    home.files.onSave = [&] { host.Files({home.files.key, home.files.saved}); };
    for (const auto& [id, body] : {std::pair{ben, second}, std::pair{cy, third}})
    {
        auto start = inn;
        start.place.x += off;
        TravelingGame visitor{id, body, start, true};
        Character choice{guestId, body};
        choice.lastWorld = static_cast<StoryId>(world);
        REQUIRE(host.Enter(id, choice));
        for (int i = 0; i < 40; ++i)
        {
            for (auto& packet : visitor.game.Outgoing())
                host.Bind(id).Receive(std::move(packet.bytes));
            now += 16;
            home.Frame(now);
            for (auto& packet : host.Outgoing())
                visitor.game.Bind(ana).Receive(std::move(packet.bytes));
            visitor.Frame(now);
            home.copies.Render();
            visitor.copies.Render();
        }
        REQUIRE(visitor.game.Entry().phase == EntryPhase::Ready);
        CHECK(visitor.native.Here() == inn);
        const auto& party = host.ScriptInput()->View()->party;
        const auto member = std::ranges::find(party, id, &ScriptMember::player);
        REQUIRE(member != party.end());
        CHECK_FALSE(member->travelling);
        host.Leave(id);
        REQUIRE(visitor.game.ReleaseWorld());
    }
}
