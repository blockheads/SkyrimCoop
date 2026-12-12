#include <Wire/NotifyMessageFactory.h>
#include <fake/SaveGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(SaveGames, "A friend loads the captured cup, catches up quietly and enters the current loop",
                 "[join][save-sync][records][rewards][animation][req:features/session:R2]")
{
    host.Actors().Report(Dressed(guard));
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {hall}}});
    auto loop = Loop();
    host.Graphs().Point(source, loop);
    Frame(4);
    REQUIRE(host.Movement().Current(guard.actor));
    auto sample = host.Movement().Current(guard.actor)->latest;

    REQUIRE(host.Enter(ben, brought));
    REQUIRE_FALSE(host.Enter(cy, brought));
    REQUIRE_FALSE(guest.Save());
    REQUIRE(host.Grant({token, 2}));
    // An already-applied effect travelled through the host inbox after its serial update.
    homeBag.bag[kGold] += 7;
    host.Items().Applied({kGold, 7});
    host.BetweenFrames();
    REQUIRE(writer.saves == 0);
    Frame(4);
    REQUIRE(writer.saves == 1);
    const auto captured = ReadRecords(writer.saved.records);
    REQUIRE(captured);
    REQUIRE(captured->characters.size() == 1);
    CHECK(captured->characters[0].bag.at(kGold) == 19);
    CHECK(captured->characters[0].receivedThrough == 1);
    CHECK(captured->inventory.objects.front().present);
    REQUIRE(captured->graphs == std::vector{loop});
    REQUIRE(captured->motion.front().latest == sample);

    // Between save and file pickup, already past the immutable view.
    REQUIRE(host.Grant({token, 3}));
    host.HostItems()->Place({plate, mug, true});
    homeBag.objects[plate] = true;
    auto changed = Dressed(guard);
    changed.state.health = 85;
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
    CHECK(host.HostItems()->Count(ben, mug) == 0);
    Tap(host);
    homeBag.bag[keepsake] += 2;
    host.Items().Applied({keepsake, 2});
    sample.tick = 1080;
    sample.place.x = 125;
    host.Movement().Sample(world, sample);
    host.Graphs().Inputs(source, {loop.next, {Event(32), StepAt(1090)}});
    loop.next.operation += 2;
    ++loop.next.update;
    loop.tick = 1090;
    loop.state = "ForgeLoop@0.84";
    home.captured = loop;
    awayBag.reader = true;
    Frame(7);
    REQUIRE(reader.loads == 1);
    REQUIRE(reader.loaded.game == writer.saved.game);
    REQUIRE(reader.inherited.at(keepsake) == 8);
    REQUIRE(reader.inherited.at(kGold) == 19);
    const auto guestRecords = ReadRecords(reader.loaded.records);
    REQUIRE(guestRecords);
    REQUIRE(guestRecords->characters.size() == 1);
    const auto& privateRow = guestRecords->characters.front();
    CHECK(privateRow.id == guestId);
    CHECK(privateRow.bag.at(token) == 2);
    CHECK(privateRow.receivedThrough == 0);
    CHECK_FALSE(privateRow.bag.contains(keepsake));
    CHECK(guestRecords->rewards.empty());
    REQUIRE(guestRecords->inventory.objects.size() == 1);
    CHECK(guestRecords->inventory.objects.front().present);
    CHECK(guestRecords->graphs.empty());
    CHECK(host.HostItems()->Count(ben, kGold) == 0);
    CHECK(host.HostItems()->QuantityFor(ana, kGold, script) == 13);

    awayBag.reader = false;
    guest.Items().ReadersFinished();
    Frame(19);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag[keepsake] == 0);
    CHECK(awayBag.bag[kGold] == 41);
    CHECK(awayBag.bag[boots] == 2);
    CHECK(awayBag.bag[token] == 5);
    CHECK(awayBag.bag[mug] == 0);
    CHECK(homeBag.bag[keepsake] == 10);
    CHECK(homeBag.bag[mug] == 1);
    CHECK(homeBag.bag[token] == 5);
    CHECK(host.HostItems()->Count(ben, token) == 5);
    CHECK(host.HostItems()->QuantityFor(ana, kGold, script) == 54);
    CHECK(guest.Items().Status()->objects.at(plate).present);
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
    CHECK_FALSE(awayBag.objects.at(cup));
    CHECK(awayBag.removals == 1);
    CHECK(awayActors.actors.at(guard.actor).state.health == 85);
    REQUIRE(guest.Movement().Current(guard.actor));
    CHECK(guest.Movement().Current(guard.actor)->latest == sample);
    CHECK(away.positions.at(guard.actor).x == 125);
    CHECK(away.restores == std::vector{loop});
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    host.Graphs().Inputs(source, {loop.next, {Event(47), StepAt(1100)}});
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
    host.Graphs().Point(source, point);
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
        actor.state.health += static_cast<float>(i);
        host.Actors().Report(actor);
        ++sample.tick;
        ++sample.place.x;
        host.Movement().Sample(world, sample);
        host.Graphs().Inputs(source, {point.next, {StepAt(sample.tick)}});
        ++point.next.operation;
        ++point.next.update;
        Frame();
    }
    REQUIRE(writer.saves == 1);
    PickUp();
    Frame(15);
    CHECK(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag[token] == 4);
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
        CHECK(host.Saving() == SaveResult::Busy);
        now += 180001;
        Frame(2);
        CHECK(host.Saving() == SaveResult::TimedOut);
        CHECK(guest.Entry().phase == EntryPhase::TimedOut);
        CHECK(writer.saves == 0);
    }
    SECTION("The native call refuses")
    {
        writer.refuse = true;
        Frame(3);
        CHECK(host.Saving() == SaveResult::Refused);
        CHECK(guest.Entry().phase == EntryPhase::Refused);
    }
    SECTION("The native file callback reports failure")
    {
        Frame();
        host.Files({writer.key, {}});
        Frame(2);
        CHECK(host.Saving() == SaveResult::Failed);
        CHECK(guest.Entry().phase == EntryPhase::Failed);
    }
    SECTION("Leaving cuts off delayed success")
    {
        Frame();
        host.Leave(ben);
        host.Files({writer.key, writer.saved});
        Frame(5);
        CHECK(host.Saving() == SaveResult::Failed);
    }
    CHECK(host.HostItems()->Count(ben, kGold) == 0);
    CHECK(reader.loads == 0);
    CHECK(host.Save());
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
    Frame(5);
    CHECK(host.Saving() == SaveResult::Writing);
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
    const AliasStack claw{SubjectId{142}, plate, boots, false};
    host.HostItems()->RegisterAlias(claw);
    homeBag.holders[claw.stack] = claw.source;
    homeBag.uncertain = true;
    host.Items().TakeAlias(claw.source, claw.stack);
    REQUIRE(host.Enter(ben, brought));
    Frame(5);
    CHECK(homeBag.aliasEvents == 1);
    CHECK(writer.saves == 0);
    homeBag.uncertain = false;
    host.HostItems()->AliasChanged(claw.stack);
    Frame(3);
    PickUp();
    Frame(15);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Items().Status()->aliases.at(claw.stack).inParty);
    CHECK_FALSE(guest.Items().Status()->lastMove);
    CHECK(homeBag.aliasEvents == 1);
}

TEST_CASE_METHOD(SaveGames, "A damaged save stream never reaches native load",
                 "[join][save][digest][req:features/session:R6]")
{
    REQUIRE(host.Enter(ben, brought));
    Frame();
    PickUp();
    host.Update();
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
    CHECK(host.HostItems()->Count(ben, kGold) == 0);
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
    CHECK(awayBag.bag[mug] == 0);
}
