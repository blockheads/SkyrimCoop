// AliasArrayWalks: an alias array emptied under the engine's stale-alias walk (12728) is removed after it.
#include <catch2/catch.hpp>

#include <ExtraData/AliasArrayWalks.h>

namespace
{
struct List
{
};
} // namespace

TEST_CASE("An alias array emptied outside a walk is removed at once", "[alias-walks]")
{
    AliasArrayWalks<List> walks;
    List list;
    CHECK_FALSE(walks.Defers(&list));
    CHECK(walks.End().empty());
}

TEST_CASE("An alias array emptied under the walk waits for its end", "[alias-walks]")
{
    AliasArrayWalks<List> walks;
    List reference, stack;

    walks.Begin();
    CHECK(walks.Defers(&reference));
    CHECK(walks.Defers(&stack));
    CHECK(walks.Defers(&reference)); // once each
    const auto cAfter = walks.End();
    REQUIRE(cAfter.size() == 2);
    CHECK(cAfter[0] == &reference);
    CHECK(cAfter[1] == &stack);

    // The walk over: removals are immediate again.
    CHECK_FALSE(walks.Defers(&reference));
}

TEST_CASE("A walk inside a walk hands its lists to the outer one's end", "[alias-walks]")
{
    AliasArrayWalks<List> walks;
    List list;

    walks.Begin();
    walks.Begin();
    CHECK(walks.Defers(&list));
    CHECK(walks.End().empty());
    CHECK(walks.Defers(&list));
    CHECK(walks.End().size() == 1);
}
