#include <catch2/catch.hpp>
#include <common/AliasArrayWalks.h>

namespace
{
struct Array {};
struct List {};
using Walks = Coop::AliasArrayWalks<Array, List>;
} // namespace

TEST_CASE("An alias array emptied outside its own walk is released immediately", "[alias-walks]")
{
    Walks walks;
    Array target, other;
    List list;
    CHECK_FALSE(walks.Defer(&target, &list));
    const auto* deferred = walks.Visit(&other, [&] {
        CHECK(walks.Active());
        CHECK_FALSE(walks.Defer(&target, &list));
    });
    CHECK_FALSE(deferred);
    CHECK_FALSE(walks.Active());
}

TEST_CASE("An alias array removed twice under a nested reader is handed back once", "[alias-walks]")
{
    Walks walks;
    Array target;
    List list;
    const auto* last = walks.Visit(&target, [&] {
        CHECK(walks.Defer(&target, &list));
        const auto* inner = walks.Visit(&target, [&] { CHECK(walks.Defer(&target, &list)); });
        CHECK_FALSE(inner);
        CHECK(walks.Active());
    });
    CHECK(last == &list);
    CHECK_FALSE(walks.Defer(&target, &list));
}

TEST_CASE("Nested loads return each emptied list to the reader that owns it", "[alias-walks]")
{
    Walks walks;
    Array first, second;
    List reference, stack;
    const auto* outer = walks.Visit(&first, [&] {
        const auto* inner = walks.Visit(&second, [&] {
            CHECK(walks.Defer(&first, &reference));
            CHECK(walks.Defer(&second, &stack));
        });
        CHECK(inner == &stack);
    });
    CHECK(outer == &reference);
}
