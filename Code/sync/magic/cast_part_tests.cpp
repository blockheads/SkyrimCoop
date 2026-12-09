#include <Structs/CastPart.h>

#include <catch2/catch.hpp>

TEST_CASE("A cast part carries each source's held cast, and a cleared one", "[encoding][record-parts]")
{
    CastPart sent;
    sent.Sources[1] = HeldCast{GameId(0, 0x12FCD), true, 0x2A}; // Flames in the right hand, dual, at an actor
    sent.Sources[2] = HeldCast{GameId(1, 0x803)};
    CastPart read;
    read.Sources[0] = HeldCast{GameId(0, 1)}; // a slot not held any more reads cleared
    REQUIRE(Wire::FromBytes(Wire::ToBytes(sent), read));
    CHECK(read == sent);
    REQUIRE(Wire::FromBytes(Wire::ToBytes(CastPart{}), read));
    CHECK(read == CastPart{});
}
