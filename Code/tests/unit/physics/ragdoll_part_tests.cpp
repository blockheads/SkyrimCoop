#include <catch2/catch.hpp>
#include <physics/rules/Authority.h>
#include <physics/rules/Playback.h>

using namespace Coop;

TEST_CASE("A downed actor's reliable pose carries its life, writer and all eighteen bones",
          "[physics][encoding][req:features/physics:R1]")
{
    const ActorLife actor{SubjectId{42}, LifeId{3}};
    const PlayerId owner{2};
    BodySample sample{{actor.actor, actor.life}, ActionId{17}, 900000000456, BodyPhase::Down, {SubjectId{8}}};
    sample.parts.resize(18);
    sample.parts.front().position = {1.5f, -2, 300};
    sample.parts.back().position = {4, 5, 6};
    sample.parts.back().linear.z = 30;
    const BodyTrack moving{sample, owner};
    const BodyFacts facts{PlayerId{1}, owner, true, false, false, owner};
    const auto quiet = DecideBody(facts, &moving, {BodyChange::Rest, actor, sample});
    REQUIRE(quiet);
    CHECK(quiet->latest.parts.back().linear.z == 0);
    BodyTrack read;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(*quiet), read));
    CHECK(read == *quiet);
    CHECK(read.writer == owner);
    ++sample.tick;
    CHECK_FALSE(AcceptBodySample(&read, owner, sample));
    CHECK_FALSE(DecideBody(facts, &read, {BodyChange::Drag, actor, sample}));
    sample.phase = BodyPhase::Rising;
    CHECK(DecideBody(facts, &read, {BodyChange::Wake, actor, sample}));
    sample.phase = BodyPhase::Standing;
    sample.parts.clear();
    CHECK(DecideBody(facts, &read, {BodyChange::Stand, actor, sample}));
}
