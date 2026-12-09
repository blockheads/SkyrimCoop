#include <Structs/RagdollPart.h>

#include <catch2/catch.hpp>

TEST_CASE("A ragdoll part carries every body's rest and its time", "[encoding][record-parts]")
{
    RagdollPart sent;
    sent.Tick = 900000000456;
    sent.Rests = {{.Key = {.Actor = 0x2A, .Index = 0}, .Position = {1.5f, -2.f, 300.f}, .Rotation = {0.f, 0.f, 0.f, 1.f}},
                  {.Key = {.Actor = 0x2A, .Index = 17}, .Position = {4.f, 5.f, 6.f}, .Knocked = true}};
    RagdollPart read;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(sent), read));
    CHECK(read.Tick == sent.Tick);
    REQUIRE(read.Rests.size() == 2);
    CHECK(read.Rests[1].Key.Index == 17);
    CHECK(read.Rests[1].Knocked);
    CHECK(glm::distance(read.Rests[0].Position, sent.Rests[0].Position) < 0.1f);
}
