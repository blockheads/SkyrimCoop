#include <catch2/catch.hpp>

#include <FreedWornList.h>
#include <WornStacks.h>

#include <array>
#include <optional>
#include <vector>

TEST_CASE("A worn list the unequip freed is not handed on to RemoveItem", "[inventory][freed-worn-list]")
{
    using Removal = FreedWornList::Removal;
    FreedWornList freed;
    const int list = 0, twin = 0, other = 0;
    using Lists = std::vector<const int*>;
    struct Entry
    {
        const int* form;
        const Lists* dataList;
    };
    int reads = 0;
    const auto unequip = [&](const int* removed, const Lists& remaining) {
        freed.Unequipped(removed, [&] {
            ++reads;
            const int item = 1, unrelated = 2;
            const Lists elsewhere{removed};
            const Entry empty{&item, nullptr}, wrong{&unrelated, &elsewhere}, live{&item, &remaining};
            const std::vector<const Entry*> entries{nullptr, &empty, &wrong, &live};
            return !WornStacks::Holds(entries, &item, removed);
        });
    };
    const auto forwarded = [&](const int* requested) {
        const Removal call(freed);
        return call.Forward(requested);
    };

    SECTION("a reset without a session removes by count and the worn list merges into its twin")
    {
        {
            const Removal outer(freed);
            const int* byCount = nullptr;
            CHECK(outer.Forward(byCount) == nullptr);
            unequip(&list, Lists{&twin});
            // Both recursive calls in 16059 (0x14022f51d, 0x1402305e0) pass the old address.
            CHECK(forwarded(&list) == nullptr);
            CHECK(forwarded(&other) == &other);
            CHECK(forwarded(nullptr) == nullptr);
            CHECK(forwarded(&list) == nullptr);
        }
        CHECK(reads == 1);
        CHECK(forwarded(&list) == &list); // the next removal may reuse that address
    }
    SECTION("beside an unequal list the worn list survives")
    {
        const Removal outer(freed);
        unequip(&list, Lists{&list, &other});
        CHECK(forwarded(&list) == &list);
        CHECK(reads == 1);
    }
    SECTION("reentrant removals forget only their own lists")
    {
        const Removal outer(freed);
        unequip(&list, Lists{&twin});
        {
            const Removal inner(freed);
            unequip(&other, Lists{});
            CHECK(forwarded(&other) == nullptr);
            CHECK(forwarded(&list) == nullptr);
        }
        CHECK(forwarded(&other) == &other);
        {
            const Removal inner(freed);
            unequip(&other, Lists{&other});
        }
        CHECK(forwarded(&list) == nullptr);
    }
    SECTION("ordinary removals, unrelated unequips and null lists never walk the inventory")
    {
        CHECK(forwarded(&list) == &list);
        unequip(&list, Lists{});
        const Removal outer(freed);
        unequip(nullptr, Lists{});
        CHECK(reads == 0);
        CHECK(forwarded(&list) == &list);
    }
    SECTION("a removal beyond eight nested calls still protects its list until it returns")
    {
        {
            std::array<std::optional<Removal>, 12> calls{};
            for (auto& call : calls)
                call.emplace(freed);
            unequip(&list, Lists{});
            CHECK(forwarded(&list) == nullptr);
        }
        CHECK(forwarded(&list) == &list);
    }
}
