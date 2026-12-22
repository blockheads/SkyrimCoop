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
    Walks::Frame walk;
    walks.Begin(walk, &other);
    CHECK(walks.Active());
    CHECK_FALSE(walks.Defer(&target, &list));
    CHECK_FALSE(walks.End(walk));
    CHECK_FALSE(walks.Active());
}

TEST_CASE("Nested walks hand each emptied list once to the outermost reader of its array", "[alias-walks]")
{
    Walks walks;
    Array first, second;
    List reference, stack;
    Walks::Frame outer, inner, nested;
    walks.Begin(outer, &first);
    CHECK(walks.Active());
    CHECK(walks.Defer(&first, &reference));
    walks.Begin(inner, &first);
    CHECK(walks.Defer(&first, &reference));
    walks.Begin(nested, &second);
    CHECK(walks.Defer(&first, &reference));
    CHECK(walks.Defer(&second, &stack));
    CHECK(walks.End(nested) == &stack);
    CHECK(walks.End(inner) == nullptr);
    CHECK(walks.Active());
    CHECK(walks.End(outer) == &reference);
    CHECK_FALSE(walks.Active());
    CHECK_FALSE(walks.Defer(&first, &reference));
}
