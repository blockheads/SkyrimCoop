#include <Structs/RidePart.h>

#include <catch2/catch.hpp>

TEST_CASE("A passenger's ride part names its horse", "[encoding][record-parts]")
{
    RidePart read{7, 7};
    REQUIRE(Wire::FromBytes(Wire::ToBytes(RidePart{900000000123, 0x1234}), read));
    CHECK(read == RidePart{900000000123, 0x1234});
    REQUIRE(Wire::FromBytes(Wire::ToBytes(RidePart{}), read));
    CHECK(read == RidePart{});
}
