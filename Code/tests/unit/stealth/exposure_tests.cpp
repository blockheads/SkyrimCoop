#include <catch2/catch.hpp>
#include <stealth/rules/Detection.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife sneak{SubjectId{0x20}, LifeId{3}};
constexpr Exposure quiet{sneak, 0, 40, 1.f};
} // namespace

TEST_CASE("The newest light stands whichever message brings it", "[stealth][exposure]")
{
    const Exposure report{sneak, 5, 10, 1.f};
    auto merged = MergeExposure(&quiet, 200, report, 100);
    CHECK(merged.exposure == Exposure{sneak, 5, 40, 1.f});
    CHECK(merged.lightTick == 200);
    merged = MergeExposure(&quiet, 100, report, 200);
    CHECK(merged.exposure == report);
    CHECK(merged.lightTick == 200);
    auto earlier = quiet;
    earlier.body.life = LifeId{2};
    CHECK(MergeExposure(&earlier, 200, report, 100).exposure == report);

    const ActorFacts player{sneak, guest, true, true};
    CHECK(TakesLight(guest, sneak, &quiet, player, 100, 101));
    CHECK_FALSE(TakesLight(guest, sneak, &quiet, player, 100, 100));
    CHECK_FALSE(TakesLight(guest, sneak, nullptr, player, 100, 101));
    CHECK_FALSE(TakesLight(guest, sneak, &earlier, player, 100, 101));
    CHECK_FALSE(TakesLight(host, sneak, &quiet, player, 100, 101));
}

TEST_CASE("Noise is sent at once and a light change within its second", "[stealth][exposure]")
{
    CHECK(NextExposure(100, 100) == uint64_t{200});
    CHECK_FALSE(NextExposure(99, 100));
    auto sample = SampleExposure({}, quiet, {}, 100);
    CHECK(sample.send);
    CHECK(sample.repair == 1100);
    auto dim = quiet;
    dim.light = 10;
    sample = SampleExposure(quiet, dim, sample, 200);
    CHECK_FALSE(sample.send);
    CHECK(sample.lightChanged);
    CHECK_FALSE(SampleExposure(dim, dim, sample, 1099).send);
    sample = SampleExposure(dim, dim, sample, 1100);
    CHECK(sample.send);
    CHECK_FALSE(sample.lightChanged);
    auto loud = dim;
    loud.noise = 50;
    CHECK(SampleExposure(dim, loud, sample, 1101).send);
}

TEST_CASE("The host watches living guests and clears a fallen one's eye once", "[stealth][eye]")
{
    ActorRecord record;
    record.owner = guest;
    record.player = true;
    record.actor.body = sneak;
    CHECK(DecideEye(record, host) == EyeStep::Watch);
    CHECK(DecideEye(record, guest) == EyeStep::Skip);
    record.actor.state.dead = true;
    CHECK(DecideEye(record, host) == EyeStep::Clear);
    record.player = false;
    CHECK(DecideEye(record, host) == EyeStep::Skip);

    CHECK_FALSE(EyeNotice(sneak, {}, nullptr));
    Detection seen;
    seen.witnesses.push_back({.body = {SubjectId{0x30}, LifeId{1}}, .level = 20, .seeing = true});
    const auto eye = EyeNotice(sneak, seen, nullptr);
    REQUIRE(eye);
    CHECK_FALSE(EyeNotice(sneak, seen, &*eye));
    const auto cleared = EyeNotice(sneak, {}, &*eye);
    REQUIRE(cleared);
    CHECK(cleared->Level == EyeReading::kUnseen);
    CHECK_FALSE(EyeNotice(sneak, {}, &*cleared));
    CHECK(NextRefresh(500, 500) == uint64_t{1000});
    CHECK_FALSE(NextRefresh(499, 500));
}

TEST_CASE("A guest's meter reads the host's eye and starts unseen", "[stealth][eye]")
{
    const EyeReading eye{.Level = 30, .Seeing = 2, .Stealth = 5.f, .body = sneak};
    const auto meter = ReadMeter(true, true, eye);
    REQUIRE(meter);
    CHECK(meter->level == 30);
    CHECK(meter->seeing == 2);
    CHECK(meter->stealth == 5.f);
    const auto first = ReadMeter(true, true, {});
    REQUIRE(first);
    CHECK(first->level == EyeReading::kUnseen);
    CHECK(first->stealth == 100.f);
    CHECK_FALSE(ReadMeter(false, true, eye));
    CHECK_FALSE(ReadMeter(true, false, eye));
}

TEST_CASE("Witnesses must be awake and a guest's body uses its owner's senses", "[stealth][eye]")
{
    CHECK(AsksWitness({.processed = true}));
    CHECK_FALSE(AsksWitness({}));
    CHECK_FALSE(AsksWitness({.dead = true, .processed = true}));
    CHECK_FALSE(AsksWitness({.processed = true, .skipsMeter = true}));
    CHECK_FALSE(AsksWitness({.target = true, .processed = true}));
    CHECK(AppliesExposure(sneak, {}, &quiet));
    CHECK_FALSE(AppliesExposure(sneak, sneak, &quiet));
    CHECK_FALSE(AppliesExposure({sneak.actor, LifeId{4}}, {}, &quiet));
    CHECK(PlayerSneak({15.f, .5f}, 40.f) == 35.f);
}
