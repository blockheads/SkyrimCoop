#include <actorstate/ActorStatePart.h>

#include <catch2/catch.hpp>

TEST_CASE("An actor state part round-trips with its noise and alpha", "[encoding][record-parts]")
{
    ActorStatePart part;
    part.Tick = 900000000123;
    part.Flags1 = 1u << 9;
    part.Flags2 = 0x100;
    part.InKillMove = true;
    part.Killer = 3;
    part.HandsUp = true;
    part.Noise = 100;
    part.Alpha = 2.25f;
    ActorStatePart read;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(part), read));
    CHECK(read == part);
}
