#include <catch2/catch.hpp>

#include <combat/KillMoveRules.h>

TEST_CASE("KillMoveRules: players always allowed; NPCs must be able to pair", "[kill-move]")
{
    using KillMoveRules::Judge;
    using KillMoveRules::Participant;

    CHECK(Judge({.IsPlayer = true, .CanPair = false}, {.IsPlayer = true, .CanPair = false}) == Payloads::Busy::kNone);
    CHECK(Judge({.IsPlayer = true, .CanPair = false}, {.IsPlayer = false, .CanPair = true}) == Payloads::Busy::kNone);
    CHECK(Judge({.IsPlayer = true, .CanPair = false}, {.IsPlayer = false, .CanPair = false}) == Payloads::Busy::kCannotPair);
    CHECK(Judge({.IsPlayer = false, .CanPair = false}, {.IsPlayer = true, .CanPair = true}) == Payloads::Busy::kCannotPair);
    CHECK(Judge({.IsPlayer = false, .CanPair = true}, {.IsPlayer = false, .CanPair = true}) == Payloads::Busy::kNone);
}
