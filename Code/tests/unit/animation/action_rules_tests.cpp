// HookPerformAction's rule (animation/ActionRules.h): an owner's accepted action is recorded and sent; a copy takes
// only what we force or its half of a pair, and that is never sent.
#include <catch2/catch.hpp>

#include <animation/ActionRules.h>

using namespace ActionRules;

TEST_CASE("An owner's action is taken; a copy's own is refused", "[ActionRules]")
{
    CHECK(Before({}) == Taking{.Take = true});
    CHECK(Before({.Copy = true}) == Taking{});
    CHECK(Before({.Copy = true, .Forced = true}) == Taking{.Take = true});
    // An owner inside the player's or a replayed action is still an owner.
    CHECK(Before({.PlayerActing = true, .TargetIsThisPlayer = true, .Replaying = true}) == Taking{.Take = true});
}

TEST_CASE("A copy takes its half of this player's pair and of a replayed pair", "[ActionRules]")
{
    CHECK(Before({.Copy = true, .PlayerActing = true, .TargetIsThisPlayer = true}) == Taking{.Take = true, .PairHalf = true});
    // The player acting on someone else, or a copy targeting the player with no action of the player's under way.
    CHECK(Before({.Copy = true, .PlayerActing = true}) == Taking{});
    CHECK(Before({.Copy = true, .TargetIsThisPlayer = true}) == Taking{});
    CHECK(Before({.Copy = true, .Replaying = true}) == Taking{.Take = true, .PairHalf = true});
}

TEST_CASE("An owner's accepted action is recorded and sent", "[ActionRules]")
{
    CHECK(After({.Captured = true, .Accepted = true}) == Outcome{.Record = true, .Send = true});
}

TEST_CASE("A refused action and a resolved query leave nothing", "[ActionRules]")
{
    CHECK(After({.Captured = true, .Accepted = false}) == Outcome{});
    CHECK(After({.Captured = false, .Accepted = true}) == Outcome{});
}

TEST_CASE("A forced action and a pair's half are recorded, never sent", "[ActionRules]")
{
    CHECK(After({.Captured = true, .Accepted = true, .Forced = true}) == Outcome{.Record = true});
    CHECK(After({.Captured = true, .Accepted = true, .PairHalf = true}) == Outcome{.Record = true});
}
