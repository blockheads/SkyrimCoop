#include <catch2/catch.hpp>
#include <copy/rules/Representation.h>
#include <head_tracking/rules/Looks.h>
#include <limits>
using namespace Coop;

namespace
{
constexpr ActorLife kAna{SubjectId{5}, LifeId{1}}, kBen{SubjectId{6}, LifeId{2}};
}

TEST_CASE("The nearest eligible player wins a glance and the current choice breaks a tie", "[headtrack]")
{
    std::vector<GlanceCandidate> near{{kAna, 80, true}, {kBen, 40, true}};
    CHECK(ChooseGlance(near, kAna) == kBen);
    near.front().distance = 40;
    CHECK(ChooseGlance(near, kAna) == kAna);
    CHECK(ChooseGlance(near, kBen) == kBen);
    near.front().eligible = false;
    CHECK(ChooseGlance(near, kAna) == kBen);
    near.back().distance = std::numeric_limits<float>::quiet_NaN();
    CHECK(ChooseGlance(near, kBen) == ActorLife{});
}

TEST_CASE("A hidden default loses to dialogue and a scene turn follows the writer", "[headtrack][DetectionRules]")
{
    HeadObservation read;
    read.slots[0] = Gaze{kAna};
    read.hidden = true;
    CHECK(SelectLook(read, {}) == Gaze{});
    read.slots[4] = Gaze{kBen};
    CHECK(SelectLook(read, {}).target == kBen);
    read.slots[4].reset();
    read.slots[2] = Gaze{kBen};
    read.hidden = false;
    CHECK(SelectLook(read, {}).target == kBen);
    read.choseDefault = true;
    CHECK(SelectLook(read, {}).target == kAna);
    read.dead = true;
    CHECK(SelectLook(read, {}) == Gaze{});
}

TEST_CASE("A placed marker and an actor are different target kinds", "[headtrack]")
{
    CHECK(ValidLook(kAna, Gaze{kBen}));
    CHECK(ValidLook(kAna, Gaze{.marker = 0x45, .slot = 2}));
    CHECK_FALSE(ValidLook(kAna, Gaze{kAna}));
    CHECK_FALSE(ValidLook(kAna, Gaze{.marker = 0xff000015}));
    CHECK_FALSE(ValidLook(kAna, Gaze{.target = kBen, .marker = 45}));
    CHECK_FALSE(ValidLook(kAna, Gaze{.target = kBen, .slot = 6}));
}

TEST_CASE("Only the owner checks detection and only an idle default can be dropped", "[detection-rules][headtrack]")
{
    CHECK(AskLookDetection(false));
    CHECK_FALSE(AskLookDetection(true));
    CHECK(LoseDefault(true, false, false, false, false));
    CHECK_FALSE(LoseDefault(false, false, false, false, false));
    CHECK_FALSE(LoseDefault(true, true, false, false, false));
    CHECK_FALSE(LoseDefault(true, false, true, false, false));
    CHECK_FALSE(LoseDefault(true, false, false, true, false));
    CHECK_FALSE(LoseDefault(true, false, false, false, true));
    ActorCondition next;
    next.gaze.target = kBen;
    CHECK(SameCondition({}, next));
}
