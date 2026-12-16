#include <catch2/catch.hpp>
#include <fake/FakeWorn.h>

using namespace Coop::Tests::Worn;

TEST_CASE("Unequipping everything never follows an inventory node the unequips freed", "[inventory][worn-stacks]")
{
    FakeChanges changes;
    changes.Add(0x13985, 0); // the base container's, worn: its entry goes with the unequip
    changes.Add(0x1397F, 0);
    changes.Add(0x209A5, 1); // added: its entry stays

    SECTION("the engine's walk reads the second node after the first entry's unequip freed it")
    {
        changes.EngineUnequipAll();
        CHECK(changes.FreedReads > 0);
    }
    SECTION("taken first and found again before each unequip: every stack unequipped, nothing freed read")
    {
        const auto cUnequipped = WornStacks::UnequipAll([&] { return changes.Worn(); },
                                                        [&](const Stack& acStack) { changes.Unequip(acStack.pItem, acStack.pList); });
        CHECK(cUnequipped == 3);
        CHECK(changes.Unequips == 3);
        CHECK(changes.Worn().empty());
        CHECK(changes.FreedReads == 0);
    }
}

TEST_CASE("A stack an earlier unequip took is not unequipped again", "[inventory][worn-stacks]")
{
    FakeChanges changes;
    changes.Add(0x13985, 0);
    changes.Add(0x1397F, 0);
    FakeList* pSecond = changes.Entries[1].Lists[0];

    // The first unequip also takes the second stack (its list merged into another and freed, 16067).
    const auto cUnequipped = WornStacks::UnequipAll([&] { return changes.Worn(); },
                                                    [&](const Stack& acStack)
                                                    {
                                                        changes.Unequip(acStack.pItem, acStack.pList);
                                                        if (pSecond->Worn)
                                                            changes.Unequip(&changes.Entries[1], pSecond);
                                                    });
    CHECK(cUnequipped == 1);
    CHECK(changes.Unequips == 2);
    CHECK(changes.FreedReads == 0);
}

TEST_CASE("The engine's UnequipAll runs only once nothing is worn for its walk", "[inventory][worn-stacks]")
{
    FakeChanges changes;
    changes.Add(0x13985, 0); // the console's player.unequipall on a guest after a reload: a base item first
    changes.Add(0x1397F, 0);
    changes.Add(0x209A5, 1);

    SECTION("every stack unequipped first: the engine's walk then visits nothing")
    {
        int engineCalls = 0;
        const bool cAll = WornStacks::UnequipAllThenEngine([&] { return changes.Worn(); },
                                                           [&](const Stack& acStack) { changes.Unequip(acStack.pItem, acStack.pList); },
                                                           [&]
                                                           {
                                                               ++engineCalls;
                                                               changes.EngineUnequipAll();
                                                           });
        CHECK(cAll);
        CHECK(engineCalls == 1);
        CHECK(changes.Unequips == 3);
        CHECK(changes.FreedReads == 0);
    }
    SECTION("a stack that stays worn: the engine's walk is skipped")
    {
        int engineCalls = 0;
        const bool cAll = WornStacks::UnequipAllThenEngine([&] { return changes.Worn(); },
                                                           [&](const Stack& acStack)
                                                           {
                                                               if (acStack.pItem->Item != 0x209A5)
                                                                   changes.Unequip(acStack.pItem, acStack.pList);
                                                           },
                                                           [&] { ++engineCalls; });
        CHECK_FALSE(cAll);
        CHECK(engineCalls == 0);
    }
}
