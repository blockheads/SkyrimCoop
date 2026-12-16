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
    near.front().detected = false;
    CHECK(ChooseGlance(near, kAna) == kBen);
    for (const auto hidden : {&GlanceCandidate::dead, &GlanceCandidate::disabled, &GlanceCandidate::blocked})
    {
        auto players = near;
        players.back().*hidden = true;
        CHECK(ChooseGlance(players, kAna) == ActorLife{});
    }
    near.back().distance = std::numeric_limits<float>::quiet_NaN();
    CHECK(ChooseGlance(near, kBen) == ActorLife{});
}

TEST_CASE("A higher slot wins over first-person aim and a scene turn follows the writer", "[headtrack][DetectionRules]")
{
    HeadObservation read;
    read.slots[0] = Gaze{kAna};
    read.firstPerson = true;
    read.canPick = true;
    CHECK(SelectLook(read, {}).aiming);
    read.slots[4] = Gaze{kBen};
    CHECK(SelectLook(read, {}).target == kBen);
    read.slots[4].reset();
    read.slots[2] = Gaze{kBen};
    read.firstPerson = false;
    CHECK(SelectLook(read, {}).target == kBen);
    read.choseDefault = true;
    CHECK(SelectLook(read, {}).target == kAna);
    read.dead = true;
    CHECK(SelectLook(read, {}) == Gaze{});
}

TEST_CASE("A projected glance is held until it times out, loses its target or changes body", "[headtrack]")
{
    HeadObservation seen{.distant = true, .canPick = true};
    const ProjectedLook last{kAna, Gaze{kBen}, NextGlance(1000)};
    CHECK(DecideProjection(seen, nullptr, kAna, 1000) == GlanceStep::AskParty);
    CHECK(DecideProjection(seen, &last, kAna, 2249) == GlanceStep::Hold);
    CHECK(DecideProjection(seen, &last, kAna, 2250) == GlanceStep::AskParty);
    CHECK(DecideProjection(seen, &last, kBen, 1000) == GlanceStep::AskParty);
    seen.lostTarget = true;
    CHECK(DecideProjection(seen, &last, kAna, 1000) == GlanceStep::AskParty);
    seen.firstPerson = true;
    CHECK(DecideProjection(seen, &last, kAna, 1000) == GlanceStep::AskNative);
    seen.slots[3] = Gaze{kBen};
    CHECK(DecideProjection(seen, &last, kAna, 1000) == GlanceStep::Drop);

    CHECK(HeldGlance(&last, kAna) == kBen);
    CHECK(HeldGlance(&last, kBen) == ActorLife{});
    CHECK(HeldGlance(nullptr, kAna) == ActorLife{});

    CHECK(CanSampleLooks(true, NextLookSample(50), 150));
    CHECK_FALSE(CanSampleLooks(true, 149, NextLookSample(50)));
    CHECK_FALSE(CanSampleLooks(false, 500, 150));
}

TEST_CASE("A body that is dead, down or disabled looks at nothing", "[headtrack]")
{
    CHECK(CanLook({}));
    CHECK_FALSE(CanLook({.dead = true}));
    CHECK_FALSE(CanLook({.down = true}));
    CHECK_FALSE(CanLook({.disabled = true}));
}

TEST_CASE("A copy never glances by itself and an NPC glances at the party before Skyrim's own pick", "[headtrack]")
{
    CHECK(DecideAmbient(true, true) == AmbientStep::None);
    CHECK(DecideAmbient(true, false) == AmbientStep::None);
    CHECK(DecideAmbient(false, true) == AmbientStep::Party);
    CHECK(DecideAmbient(false, false) == AmbientStep::Native);
    CHECK(KeepAmbient(false));
    CHECK_FALSE(KeepAmbient(true)); // The party glance found nobody this NPC can see.

    const ActorLook look{kAna, Gaze{kBen}};
    CHECK(ShownGaze(&look, kAna).target == kBen);
    CHECK(ShownGaze(&look, {kAna.actor, LifeId{9}}) == Gaze{});
    CHECK(ShownGaze(nullptr, kAna) == Gaze{});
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

TEST_CASE("Only the owner checks detection and gaze changes never rebuild a body", "[detection-rules][headtrack]")
{
    CHECK(AskLookDetection(false));
    CHECK_FALSE(AskLookDetection(true));
    ActorCondition next;
    next.gaze.target = kBen;
    CHECK(SameCondition({}, next));
}
