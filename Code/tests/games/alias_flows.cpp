#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr AliasStack claw{SubjectId{0x123456789}, SubjectId{0x999555000}, ItemId{0x39647}, false};
struct Chest : Party
{
    Chest()
    {
        home.holders[claw.stack] = claw.source;
        authority.RegisterAlias(claw);
        Settle();
    }
    void TakeClaw(Game& aGame)
    {
        InventoryOrders::TakeAlias(aGame.Items(), claw.source, claw.stack);
    }
};
} // namespace

TEST_CASE_METHOD(Chest, "One targeted move survives reentry and a partial read without replaying the alias event",
                 "[container-transfer][req:features/items:E4]")
{
    home.uncertain = true;
    home.reenter = [&] {
        host.UpdateAt(0);
        host.BetweenFrames();
        host.Items().Applied({StackKey{claw.item}, 1});
        TakeClaw(host);
    };
    TakeClaw(guest);
    Receive();
    host.UpdateAt(0);
    REQUIRE(home.operations.empty());
    host.BetweenFrames();
    REQUIRE(home.operations.size() == 1);
    CHECK(home.operations.front().move.target == first);
    CHECK(home.operations.front().move.list == claw);
    CHECK(home.holders.at(claw.stack) == first.actor);
    CHECK(home.aliasEvents == 1);
    Settle();
    REQUIRE(home.operations.size() == 2);
    CHECK(home.operations.back().operation == AliasOperation::Inspect);
    CHECK_FALSE(guest.Items().Status()->lastMove);
    CHECK_FALSE(host.Items().Status()->aliases.at(claw.stack).inParty);
    home.uncertain = false;
    host.Items().StackChanged(claw.item);
    Settle();
    CHECK(home.operations.size() == 3);
    CHECK(home.aliasEvents == 1);
    CHECK(authority.CountStack(ana, StackKey{claw.item}) == 0);
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->lastMove.value_or(AliasMoved{}).finder == ben);
    CHECK(host.Items().Status()->lastMove == guest.Items().Status()->lastMove);
    CHECK(host.Items().Status()->aliases.at(claw.stack).inParty);
    CHECK(guest.Items().Status()->aliases.at(claw.stack).inParty);
    REQUIRE(host.Items().Status()->refusal);
    CHECK(host.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::Gone);
    CHECK_FALSE(guest.Items().Status()->refusal);
}

TEST_CASE_METHOD(Chest, "A refused list move wakes the next request while a second stack remains available",
                 "[container-transfer][req:features/items:R1]")
{
    const AliasStack book{plate, claw.source, ItemId{77}};
    authority.RegisterAlias(book);
    home.holders[plate] = book.source;
    home.refuse = true;
    TakeClaw(guest);
    Receive();
    TakeClaw(host);
    InventoryOrders::TakeAlias(host.Items(), book.source, book.stack);
    host.UpdateAt(0);
    host.BetweenFrames();
    CHECK(home.operations.size() == 2);
    CHECK(home.aliasEvents == 0);
    home.refuse = false;
    Settle();
    CHECK(home.operations.size() == 3);
    CHECK(home.aliasEvents == 1);
    CHECK(authority.CountStack(ana, StackKey{claw.item}) == 0);
    REQUIRE(guest.Items().Status()->refusal);
    CHECK(guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::TransferFailed);
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->lastMove.value_or(AliasMoved{}).finder == ana);
    CHECK_FALSE(guest.Items().Status()->aliases.at(plate).inParty);
}

TEST_CASE_METHOD(Chest, "A hover reader defers the actual mutation through the next safe point",
                 "[container-transfer][item-menu][req:features/items:E8]")
{
    home.reader = true;
    TakeClaw(guest);
    Step();
    REQUIRE(home.operations.size() == 1);
    CHECK(home.aliasEvents == 0);
    home.reader = false;
    host.Items().ReadersFinished();
    Settle();
    CHECK(home.aliasEvents == 1);
    CHECK(guest.Items().Status()->aliases.at(claw.stack).inParty);
}

TEST_CASE_METHOD(Chest, "Losing eligibility during a reader wait lets the queued finder proceed",
                 "[container-transfer][req:general/once:R4]")
{
    home.reader = true;
    TakeClaw(guest);
    Receive();
    TakeClaw(host);
    Step();
    Step();
    REQUIRE(home.operations.size() == 1);
    host.SetPlayer(ben, {second, false});
    home.reader = false;
    Settle();
    REQUIRE(host.Items().Status()->lastMove);
    CHECK(host.Items().Status()->lastMove.value_or(AliasMoved{}).finder == ana);
    CHECK(home.aliasEvents == 1);
}

TEST_CASE_METHOD(Chest, "A quest transfer can also trigger a separate personal change",
                 "[container-transfer][req:general/once:R1]")
{
    home.reenter = [&] {
        host.Items().Applied({StackKey{claw.item}, 1});
        home.bag[goldStack] += 5;
        host.Items().Applied({goldStack, 5});
    };
    TakeClaw(guest);
    Settle();
    home.reenter = {};
    CHECK(authority.CountStack(ana, StackKey{claw.item}) == 0);
    CHECK(authority.CountStack(ana, goldStack) == 5);
    CHECK(host.Items().Status()->CountStack(goldStack) == 5);
    authority.Charge(ana, kGold, 1, {Operation::Personal});
    Settle();
    CHECK(home.bag[goldStack] == 4);
}

TEST_CASE_METHOD(Chest, "A quest stack can disappear during the native call and surface later on its recipient",
                 "[container-transfer][req:features/items:E4]")
{
    home.reenter = [&] { home.holders.erase(claw.stack); };
    TakeClaw(guest);
    Settle();
    REQUIRE(home.operations.size() == 2);
    CHECK(home.operations.back().operation == AliasOperation::Inspect);
    CHECK_FALSE(guest.Items().Status()->lastMove);

    home.holders[claw.stack] = first.actor;
    host.Items().StackChanged(claw.item);
    Settle();
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->aliases.at(claw.stack).inParty);
    CHECK(home.aliasEvents == 1);
}
