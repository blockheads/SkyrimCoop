#include <actorstate/ActorAiState.h>
#include <Messages/CharacterMessages.h>
#include <Wire/Buffer.h>
#include <Wire/RequestMessageFactory.h>

#include <catch2/catch.hpp>

using Wire::Buffer;

TEST_CASE("An actor's AI state carries what it looks at for each reason, as a part of its record", "[encoding.ai_state][encoding.record]")
{
    ActorAiState state;
    state.Combat = 1;
    state.CombatTarget.SessionId = 2;
    state.HeadTrack[4].SessionId = 1;                  // dialogue: a player's character
    state.HeadTrack[5].RefId = GameId(0, 0x31D2E);     // procedure: a marker from the game's data
    RecordRequest sent;
    sent.Id = 7;
    sent.Part = {RecordKind::kAiState, 3, Wire::ToBytes(state)};
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    sent.Serialize(writer);
    Buffer::Reader reader(&buffer);
    const auto decoded = RequestMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    const auto* cpRecord = MessageAs<RecordRequest>(*decoded);
    REQUIRE(cpRecord);
    const auto& cRecord = *cpRecord;
    CHECK(cRecord == sent);
    ActorAiState read;
    REQUIRE(Wire::FromBytes(cRecord.Part.Bytes, read));
    CHECK(read == state);
    CHECK(read.HeadTrack[4].SessionId == 1);
    CHECK(read.HeadTrack[5].RefId == GameId(0, 0x31D2E));
    CHECK(read.HeadTrack[0] == AiTarget{});
    CHECK_FALSE(Wire::FromBytes(std::string{}, read));
}

TEST_CASE("An actor's AI state carries its furniture, combat group and targets, and their absence", "[encoding.ai_state]")
{
    ActorAiState state;
    state.Furniture.RefId = GameId(0, 0x71DFC); // Riverwood's sawmill
    state.Combat = 1;
    state.CombatGroup = (uint64_t{2} << 32) | 7;
    state.GroupTargets = {1, 300};
    state.CommanderId = 42;
    ActorAiState read;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(state), read));
    CHECK(read == state);
    CHECK(read.CommanderId == 42);
    REQUIRE(Wire::FromBytes(Wire::ToBytes(ActorAiState{}), read));
    CHECK(read == ActorAiState{});
}
