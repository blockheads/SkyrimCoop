#include <catch2/catch.hpp>

#include <FreedWornList.h>
#include <WornStacks.h>

#include <vector>

TEST_CASE("A worn list the unequip freed is not handed on to RemoveItem", "[inventory][freed-worn-list]")
{
    FreedWornList freed;
    int list = 0, twin = 0, other = 0;
    using Lists = std::vector<const int*>;
    struct Entry
    {
        const int* form;
        const Lists* dataList;
    };
    const auto unequip = [&](const int* removed, const Lists& remaining) {
        const int item = 1, unrelated = 2;
        const Lists elsewhere{removed};
        const Entry empty{&item, nullptr}, wrong{&unrelated, &elsewhere}, live{&item, &remaining};
        const std::vector<const Entry*> entries{nullptr, &empty, &wrong, &live};
        freed.Unequipped(removed, WornStacks::Holds(entries, &item, removed));
    };
    freed.Enter(); // the RemoveItem that unequips

    SECTION("merged into its equal twin: every nested RemoveItem sees it as freed, until the outer one returns")
    {
        unequip(&list, Lists{&twin});
        // 16059 calls itself twice with the same list (0x14022f51d, 0x1402305e0).
        for (int nested = 0; nested < 2; ++nested)
        {
            freed.Enter();
            CHECK(freed.IsFreed(&list));
            freed.Leave();
        }
        freed.Leave();
        freed.Enter(); // a later removal: the address may be a new list's
        CHECK_FALSE(freed.IsFreed(&list));
    }
    SECTION("beside an unequal list it is still the entry's: handed on")
    {
        unequip(&list, Lists{&list, &other});
        freed.Enter();
        CHECK_FALSE(freed.IsFreed(&list));
    }
    SECTION("another list, or none, is not the freed one")
    {
        unequip(&list, Lists{});
        freed.Enter();
        CHECK_FALSE(freed.IsFreed(&other));
        CHECK_FALSE(freed.IsFreed(nullptr));
        CHECK(freed.IsFreed(&list));
    }
    SECTION("a nested removal's own unequip between the two calls keeps the outer one's freed list")
    {
        unequip(&list, Lists{&twin});
        freed.Enter(); // the first nested call unequips a second worn stack, which survives
        unequip(&other, Lists{&other});
        freed.Leave();
        freed.Enter(); // the second nested call, handed the first list again
        CHECK(freed.IsFreed(&list));
    }
    SECTION("deeper than tracked: nothing is remembered, nothing breaks")
    {
        for (int depth = 0; depth < 12; ++depth)
            freed.Enter();
        unequip(&list, Lists{});
        CHECK_FALSE(freed.IsFreed(&list));
        for (int depth = 0; depth < 12; ++depth)
            freed.Leave();
        CHECK_FALSE(freed.IsFreed(&list));
    }
}
