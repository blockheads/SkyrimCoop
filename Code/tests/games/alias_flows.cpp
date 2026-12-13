#include <fake/ChestGames.h>
#include <party/rules/Ownership.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
StackKey GoldenClaw()
{
    StackKey claw{ItemId{0x39647}};
    claw.alias = AliasId(0x39645, 11);
    claw.quest = true;
    return claw;
}

struct Chest : ChestGames
{
    const StackKey claw = GoldenClaw();

    Chest()
    {
        PutList(claw);
        OpenChest();
    }
    void TakeClaw(Game& aGame)
    {
        aGame.Holders().Use({&aGame == &host ? here : there, HolderMove{HolderActions::Take, {claw, 1}}});
    }
};
} // namespace

TEST_CASE_METHOD(Chest, "One targeted move survives reentry and a partial read without replaying the alias event",
                 "[container-transfer][req:features/items:E4]")
{
    homeHolders.duringWrite = [&] {
        host.UpdateAt(0);
        host.BetweenFrames();
        host.Items().StackChanged(claw.base);
        TakeClaw(host);
        home.reader = true;
        CHECK_FALSE(host.SavingRecords());
    };
    TakeClaw(guest);
    guest.BetweenFrames();
    Receive();
    host.UpdateAt(0);
    REQUIRE(home.aliasEvents == 0);
    host.BetweenFrames();
    REQUIRE(home.aliasEvents == 1);
    CHECK(home.holders.at(claw.alias) == SubjectId{0x14});
    CHECK(home.bag.at(claw) == 1);
    CHECK_FALSE(guest.Items().Status()->lastMove);

    // The other press belongs to the old menu. Neither it nor a blocked read may move the list again.
    const bool replaced = GENERATE(false, true);
    if (replaced)
        ++homeHolders.objects.at(here.form).handle;
    away.reader = true;
    Settle();
    CHECK_FALSE(host.SavingRecords());
    CHECK(away.aliasEvents == 0);
    CHECK(away.holders.at(claw.alias) == SubjectId{there.form});
    home.reader = away.reader = false;
    host.Items().ReadersFinished();
    guest.Items().ReadersFinished();
    Settle();
    CHECK(home.aliasEvents == 1);
    CHECK(away.aliasEvents == 1);
    CHECK(away.holders.at(claw.alias) == SubjectId{0x14});
    CHECK(authority.CountStack(ana, StackKey{claw.base}) == 0);
    CHECK(authority.CountStack(ana, claw) == 1);
    CHECK(authority.CountStack(ben, claw) == 1);
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->lastMove->finder == ben);
    CHECK(guest.Items().Status()->lastMove->stack == claw.alias);
    CHECK(host.Items().Status()->lastMove == guest.Items().Status()->lastMove);
    REQUIRE(host.Items().Status()->refusal);
    CHECK(host.Items().Status()->refusal->reason == (replaced ? Reason::Gone : Reason::Insufficient));
    CHECK_FALSE(guest.Items().Status()->refusal);
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(Chest, "A refused list move wakes the next request while a second stack remains available",
                 "[container-transfer][req:features/items:R1]")
{
    StackKey book{ItemId{0x39654}};
    book.alias = AliasId(0x39645, 16);
    PutList(book);
    int attempts{};
    homeHolders.beforeWrite = [&] { ++attempts; };
    homeHolders.refuseBinding = true;
    TakeClaw(guest);
    guest.Holders().Use({there, HolderMove{HolderActions::Take, {book, 1}}});
    guest.BetweenFrames();
    Receive();
    TakeClaw(host);
    host.UpdateAt(0);
    host.BetweenFrames();
    CHECK(attempts == 2);
    CHECK(home.aliasEvents == 0);
    homeHolders.refuseBinding = false;
    Settle();
    CHECK(attempts == 3);
    CHECK(home.aliasEvents == 1);
    CHECK(away.aliasEvents == 1);
    CHECK(authority.CountStack(ana, StackKey{claw.base}) == 0);
    REQUIRE(guest.Items().Status()->refusal);
    CHECK(guest.Items().Status()->refusal->reason == Reason::TransferFailed);
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->lastMove->finder == ana);
    CHECK(home.holders.at(book.alias) == SubjectId{here.form});
    CHECK(away.holders.at(book.alias) == SubjectId{there.form});
}

TEST_CASE_METHOD(Chest, "A hover reader defers the actual mutation through the next safe point",
                 "[container-transfer][item-menu][req:features/items:E8]")
{
    int attempts{};
    homeHolders.beforeWrite = [&] { ++attempts; };
    home.reader = true;
    TakeClaw(guest);
    Step();
    Step();
    REQUIRE(attempts == 1);
    CHECK(home.aliasEvents == 0);
    home.reader = false;
    host.Items().ReadersFinished();
    Settle();
    CHECK(home.aliasEvents == 1);
    CHECK(away.aliasEvents == 1);
    CHECK(away.bag.at(claw) == 1);
}

TEST_CASE_METHOD(Chest, "Losing eligibility during a reader wait lets the queued finder proceed",
                 "[container-transfer][req:general/once:R4]")
{
    int attempts{};
    homeHolders.beforeWrite = [&] { ++attempts; };
    home.reader = true;
    TakeClaw(guest);
    guest.BetweenFrames();
    Receive();
    TakeClaw(host);
    host.BetweenFrames();
    Step();
    REQUIRE(attempts == 1);
    CHECK(home.aliasEvents == 0);
    host.SetPlayer(ben, {second, false});
    home.reader = false;
    Settle();
    REQUIRE(host.Items().Status()->lastMove);
    CHECK(host.Items().Status()->lastMove->finder == ana);
    CHECK(home.aliasEvents == 1);
}

TEST_CASE_METHOD(Chest, "A quest transfer can also trigger a separate personal change",
                 "[container-transfer][req:general/once:R1]")
{
    homeHolders.duringWrite = [&] {
        host.Items().StackChanged(claw.base);
        home.bag[goldStack] += 5;
        host.Items().StackChanged(kGold);
    };
    TakeClaw(guest);
    Settle();
    CHECK(authority.CountStack(ana, StackKey{claw.base}) == 0);
    CHECK(authority.CountStack(ana, claw) == 1);
    CHECK(authority.CountStack(ana, goldStack) == 5);
    CHECK(host.Items().Status()->CountStack(goldStack) == 5);
    authority.Charge(ana, kGold, 1, {Operation::Personal});
    Settle();
    CHECK(home.bag[goldStack] == 4);
}

TEST_CASE_METHOD(Party, "A quest stack can disappear during the native call and surface later on its recipient",
                 "[container-transfer][req:features/items:E4]")
{
    const auto claw = GoldenClaw();
    home.objects[plate] = away.objects[plate] = true;
    home.stacks[plate] = away.stacks[plate] = {claw, 1};
    home.reenter = [&] {
        home.bag.erase(claw);
        host.Items().Applied({StackKey{claw.base}, 1});
    };
    REQUIRE(guest.Items().PickUp(plate));
    Step();
    REQUIRE(home.pickupAttempts == 1);
    CHECK_FALSE(home.objects.at(plate));
    CHECK(away.pickups.empty());
    CHECK_FALSE(host.SavingRecords());

    SECTION("The first inspection sees the recipient")
    {
        home.bag[claw] = 1;
    }
    SECTION("A later inventory event wakes the waiting inspection")
    {
        Settle();
        home.bag[claw] = 1;
        Settle();
        CHECK(away.pickups.empty());
        CHECK_FALSE(host.SavingRecords());
        host.Items().StackChanged(claw.base);
    }
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(away.pickupAttempts == 1);
    CHECK_FALSE(guest.Items().Status()->objects.at(plate).present);
    CHECK(authority.CountStack(ana, StackKey{claw.base}) == 0);
    CHECK(authority.CountStack(ana, claw) == 1);
    CHECK(authority.CountStack(ben, claw) == 1);
    CHECK(host.SavingRecords());
}
