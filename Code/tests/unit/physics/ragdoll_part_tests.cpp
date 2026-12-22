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
    CHECK_FALSE(AcceptBodySample(&read, owner, sample, false));
    CHECK_FALSE(DecideBody(facts, &read, {BodyChange::Drag, actor, sample}));
    sample.phase = BodyPhase::Rising;
    CHECK(DecideBody(facts, &read, {BodyChange::Wake, actor, sample}));
    sample.phase = BodyPhase::Standing;
    sample.parts.clear();
    CHECK(DecideBody(facts, &read, {BodyChange::Stand, actor, sample}));
}

TEST_CASE("A living fall follows its owner and a corpse follows its holder across independent clocks",
          "[physics][authority][req:features/physics:R1][req:general/own-game-first:R4]")
{
    const PlayerId owner{1}, visitor{2};
    const ActorLife hand{SubjectId{9}, LifeId{7}};
    BodySample sample{{SubjectId{22}, LifeId{1}}, {}, 4400, BodyPhase::Down, {SubjectId{2}}, {{{8, 9, 10}}}};
    BodyFacts facts{owner, visitor, true, false, false, owner};
    CHECK_FALSE(DecideBody(facts, nullptr, {BodyChange::Wake, hand, sample}));
    CHECK_FALSE(DecideBody(facts, nullptr, {BodyChange::Drag, hand, sample}));
    facts.sender = owner;
    const auto fall = DecideBody(facts, nullptr, {BodyChange::Wake, hand, sample});
    REQUIRE(fall);
    sample.phase = BodyPhase::Dead;
    CHECK_FALSE(DecideBody(facts, &*fall, {BodyChange::Wake, hand, sample}));
    facts.dead = true;
    const auto dead = DecideBody(facts, &*fall, {BodyChange::Wake, hand, sample});
    REQUIRE(dead);
    facts.sender = visitor;
    sample.tick = 15;
    sample.parts.front().position.z = 500;
    const auto held = DecideBody(facts, &*dead, {BodyChange::Drag, hand, sample});
    REQUIRE(held);
    CHECK(held->latest.parts == dead->latest.parts);
    CHECK(held->latest.tick == 15);
    ++sample.tick;
    CHECK_FALSE(AcceptBodySample(&*held, owner, sample, false));
    CHECK(AcceptBodySample(&*held, visitor, sample, false));
    CHECK_FALSE(DecideBody(facts, &*held, {BodyChange::Release, {hand.actor, LifeId{8}}, sample}));
    const auto flight = DecideBody(facts, &*held, {BodyChange::Release, hand, sample});
    REQUIRE(flight);
    sample.tick = 900000000456;
    const auto rest = DecideBody(facts, &*flight, {BodyChange::Rest, hand, sample});
    REQUIRE(rest);
    CHECK(rest->writer == owner);
    CHECK(rest->latest.parts.front().position.z == 500);
    CHECK_FALSE(AcceptBodySample(&*rest, visitor, sample, false));
}
