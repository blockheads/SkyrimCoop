#include <animation/PoseExchange.h>

#include <array>
#include <catch2/catch.hpp>

#include <cmath>
#include <vector>

using namespace Coop;

namespace
{
void Add(PoseTimeline& aTimeline, uint64_t aTick)
{
    PoseBone bone;
    bone.translation[0] = static_cast<float>(aTick);
    aTimeline.Add(aTick, std::as_bytes(std::span(&bone, 1)));
}
} // namespace

TEST_CASE("A blended bone lerps its place and scale and turns the short way", "[pose-blend]")
{
    std::vector<PoseBone> from(1), to(1), out;
    from[0].translation[0] = 0.f;
    to[0].translation[0] = 10.f;
    to[0].scale[0] = 3.f;
    // 90 degrees about z, given as its negative quaternion: the same rotation, the long way round as written.
    const float cHalf = std::sqrt(0.5f);
    to[0].rotation[2] = -cHalf;
    to[0].rotation[3] = -cHalf;
    PoseTimeline::Blend(from, to, 0.5f, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].translation[0] == Approx(5.f));
    CHECK(out[0].scale[0] == Approx(2.f));
    // Halfway is 45 degrees: w = cos(22.5), z = sin(22.5) with the sign taken to the short way.
    CHECK(std::abs(out[0].rotation[3]) == Approx(std::cos(0.3926991f)).margin(1e-4));
    CHECK(std::abs(out[0].rotation[2]) == Approx(std::sin(0.3926991f)).margin(1e-4));
    CHECK(out[0].rotation[2] * out[0].rotation[3] > 0.f);
}

TEST_CASE("A blend over poses of different LODs takes the newer one's extra bones as they are", "[pose-blend]")
{
    std::vector<PoseBone> from(1), to(2), out;
    to[0].translation[0] = 4.f;
    to[1].translation[0] = 7.f;
    PoseTimeline::Blend(from, to, 0.5f, out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].translation[0] == Approx(2.f));
    CHECK(out[1].translation[0] == Approx(7.f));
}

TEST_CASE("A copy's pose is shown one and a half of its owner's updates behind playback, between the two around it",
          "[pose-blend]")
{
    PoseTimeline poses;
    std::span<const PoseBone> out;
    CHECK(poses.Shown(100).empty());                                 // nothing to blend yet
    for (uint64_t tick = 20; tick <= uint64_t{20} * 200; tick += 20) // its spacing settles on 20 ms
        Add(poses, tick);
    out = poses.Shown(4020);
    REQUIRE_FALSE(out.empty());
    CHECK(out[0].translation[0] == Approx(3990.f).margin(0.1));
    out = poses.Shown(9000);
    REQUIRE_FALSE(out.empty()); // its owner's next is late: the newest held, never past it
    CHECK(out[0].translation[0] == Approx(4000.f));
    out = poses.Shown(0);
    REQUIRE_FALSE(out.empty()); // never before the oldest kept
    CHECK(out[0].translation[0] == Approx(3900.f));
}

TEST_CASE("A copy whose owner's clock goes back shows its new poses, not the old ones until it catches up",
          "[pose-blend]")
{
    PoseTimeline poses;
    std::span<const PoseBone> out;
    for (const uint64_t cTick : {1000, 1016, 700, 716, 732})
        Add(poses, cTick);
    out = poses.Shown(741);
    REQUIRE_FALSE(out.empty());
    CHECK(out[0].translation[0] == Approx(716.f).margin(1.0));
}

TEST_CASE("A copy's shown pose moves on with its frames whether its owner's updates come 0, 1 or 2 a frame",
          "[pose-blend]")
{
    // Skyrim: owners step once a frame; a copy's graph ran 0 or 2 of their updates in 5-23 % of its frames.
    PoseTimeline poses;
    std::span<const PoseBone> out;
    uint64_t owner = 0;
    float last = -1.f;
    const std::array cRan{1, 1, 0, 2, 1, 0, 2, 1, 1, 1, 2, 0};
    for (int frame = 0; frame < 240; ++frame)
    {
        for (int i = 0; i < cRan[frame % 12]; ++i)
        {
            owner += 20;
            Add(poses, owner);
        }
        const uint64_t cPlayback = 20 * static_cast<uint64_t>(frame + 1) + 5;
        out = poses.Shown(cPlayback);
        if (out.empty())
            continue;
        if (frame > 150) // its spacing has settled
            CHECK(out[0].translation[0] - last == Approx(20.f).margin(0.1));
        last = out[0].translation[0];
    }
}

TEST_CASE("A cleared or truncated pose cannot overwrite part of a bone", "[pose-blend]")
{
    PoseTimeline poses;
    Add(poses, 20);
    Add(poses, 40);
    std::array<PoseBone, 2> bones{};
    bones[1].translation[0] = 7.f;
    const auto bytes = std::as_writable_bytes(std::span(bones));
    CHECK_FALSE(poses.Show(100, {}));
    CHECK_FALSE(poses.Show(100, bytes.first(sizeof(PoseBone) - 1)));
    CHECK(bones[0].translation[0] == 0.f);
    REQUIRE(poses.Show(100, bytes));
    CHECK(bones[0].translation[0] == 40.f);
    CHECK(bones[1].translation[0] == 7.f);
}
