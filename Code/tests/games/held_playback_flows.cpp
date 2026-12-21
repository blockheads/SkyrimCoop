#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr float kStep = 3; // The guest's hand moves this far each frame.

// Whole games at 16 ms frames. The host shows the guest's hold through its copy (home).
struct HeldGames : Party
{
    uint64_t now{5000};             // Past the clock's start: presentation runs 60 ms behind.
    size_t grantFrames{};           // Frames the guest's packets wait before reaching the host.
    std::vector<Packet> waiting;
    std::vector<float> shown;       // The host copy's x, each frame.
    std::vector<float> owner;       // The guest's own cup, the same frames.
    std::vector<bool> supported;    // Whether the host copy is held in place, the same frames.
    std::function<bool(const Packet&)> lose = [](const Packet&) { return false; };

    HeldGames()
    {
        home.positions[cup] = away.positions[cup] = {cup};
    }
    void Frame()
    {
        now += 16;
        guest.UpdateAt(now);
        guest.BetweenFrames();
        for (auto& packet : guest.Outgoing())
            if (!lose(packet))
                waiting.push_back(std::move(packet));
        if (grantFrames)
            --grantFrames;
        else
            for (auto& packet : std::exchange(waiting, {}))
                host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(now);
        host.BetweenFrames();
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        shown.push_back(home.positions.at(cup).x);
        owner.push_back(away.positions.at(cup).x);
        supported.push_back(home.supported.contains(cup));
    }
    // The hand lifts the cup for this many frames, then holds still.
    void Lift(int aFrames)
    {
        for (int frame = 0; frame < aFrames; ++frame)
        {
            away.positions[cup].x += kStep;
            Frame();
        }
    }
    void Wait(int aFrames)
    {
        for (int frame = 0; frame < aFrames; ++frame)
            Frame();
    }
    [[nodiscard]] float LargestStep() const
    {
        float largest{};
        for (size_t i = 1; i < shown.size(); ++i)
            largest = std::max(largest, std::abs(shown[i] - shown[i - 1]));
        return largest;
    }
    // The copy never shows a place before the owner's cup was there, and never moves back.
    [[nodiscard]] bool BehindOwner() const
    {
        for (size_t i = 0; i < shown.size(); ++i)
            if (shown[i] > owner[i] || (i && shown[i] < shown[i - 1]))
                return false;
        return true;
    }
    [[nodiscard]] bool Grabbed()
    {
        // The press frame reads the cup where it rests.
        away.TryGrab(cup);
        Frame();
        return away.held == cup;
    }
};

bool IsPose(const Packet& aPacket)
{
    return !aPacket.reliable;
}
} // namespace

TEST_CASE_METHOD(HeldGames, "A guest's grab granted within the copy's delay shows every step of the hand on the host",
                 "[physics][held][req:features/physics:R1]")
{
    // The guest's request waits these frames: none, or a 48 ms round trip (the live one was about 50 ms)
    // against the copy's 60 ms delay.
    grantFrames = GENERATE(0u, 2u);
    REQUIRE(Grabbed());
    Lift(30);
    Wait(40);
    REQUIRE(authority.Object(cup)->grip.value_or(Grip{}).writer == ben);
    // The copy plays the hand's own steps on the guest's clock (85-110%), the first lifted ones included.
    CHECK(LargestStep() <= kStep * 1.5f);
    CHECK(std::ranges::any_of(shown, [](float aX) { return aX > 0 && aX <= kStep * 1.5f; }));
    CHECK(BehindOwner());
    CHECK(shown.back() == 30 * kStep);
}

TEST_CASE_METHOD(HeldGames, "A grant slower than the copy's delay starts it partway by the excess only",
                 "[physics][held][req:features/physics:R1]")
{
    grantFrames = 7; // A 128 ms round trip: the request waits 7 frames, the guest reads the grant a frame later.
    REQUIRE(Grabbed());
    Lift(30);
    Wait(40);
    // The clock never rewinds: one step covers the hand's motion beyond the delay. Each later step is the hand's.
    std::vector<float> steps;
    for (size_t i = 1; i < shown.size(); ++i)
        steps.push_back(shown[i] - shown[i - 1]);
    const auto first = std::ranges::find_if(steps, [](float aStep) { return aStep > 0; });
    REQUIRE(first != steps.end());
    // The hand moved this far in the round trip beyond the delay, plus a frame either side.
    const float excess = (static_cast<float>((7 + 1) * 16) - 60) / 16 * kStep;
    CHECK(*first <= excess + 2 * kStep);
    CHECK(std::all_of(first + 1, steps.end(), [](float aStep) { return aStep <= kStep * 1.5f; }));
    CHECK(BehindOwner());
    CHECK(shown.back() == 30 * kStep);
}

TEST_CASE_METHOD(HeldGames, "A lost pose of a held cup is crossed at the hand's pace", "[physics][held][req:features/physics:R1]")
{
    REQUIRE(Grabbed());
    Lift(5);
    int sent{};
    lose = [&](const Packet& aPacket) { return IsPose(aPacket) && ++sent == 4; };
    Lift(20);
    Wait(40);
    REQUIRE(sent > 4);
    CHECK(LargestStep() <= kStep * 1.5f);
    CHECK(BehindOwner());
    CHECK(shown.back() == 25 * kStep);
}

TEST_CASE_METHOD(HeldGames, "A release ends the copy's played hold once at the reliable rest, held until then",
                 "[physics][held][req:features/physics:R1]")
{
    REQUIRE(Grabbed());
    Lift(20);
    // The hand opens while the copy still plays the last steps.
    away.held.reset();
    const auto released = shown.size();
    Wait(40);
    REQUIRE_FALSE(authority.Object(cup)->grip);
    // Never placed at the rest early and then moved back, never past it.
    CHECK(LargestStep() <= kStep * 1.5f);
    CHECK(BehindOwner());
    CHECK(shown.back() == 20 * kStep);
    CHECK(home.positions.at(cup) == authority.Object(cup)->pose);
    // Held until the last played step, then freed once at the rest.
    const auto freed = std::ranges::find(supported.begin() + static_cast<std::ptrdiff_t>(released), supported.end(), false);
    REQUIRE(freed != supported.end());
    CHECK(shown[static_cast<size_t>(freed - supported.begin())] == 20 * kStep);
    CHECK(std::all_of(freed, supported.end(), [](bool aHeld) { return !aHeld; }));
    const auto placements = home.placements;
    Wait(20);
    CHECK(home.placements == placements);
}

TEST_CASE_METHOD(HeldGames, "A new grip supersedes the played one: the copy ends the first at its rest, then plays the second",
                 "[physics][held][req:features/physics:R1]")
{
    REQUIRE(Grabbed());
    Lift(10);
    const auto first = authority.Object(cup)->grip;
    away.held.reset();
    Wait(2);
    REQUIRE(Grabbed());
    Lift(10);
    Wait(40);
    REQUIRE(first);
    CHECK(authority.Object(cup)->grip.value_or(Grip{}).action != first->action);
    CHECK(LargestStep() <= kStep * 1.5f);
    CHECK(BehindOwner());
    CHECK(shown.back() == 20 * kStep);
}

TEST_CASE_METHOD(HeldGames, "A refused claim or a release before the grant sends none of the hand's early poses",
                 "[physics][held][req:features/physics:R1]")
{
    const bool refused = GENERATE(true, false);
    if (refused)
        host.SetPlayer(ben, {second, true, true});
    grantFrames = 3;
    REQUIRE(Grabbed());
    away.positions[cup].x += kStep;
    Frame();
    away.positions[cup].x += kStep;
    if (!refused)
        away.held.reset();
    int poses{};
    lose = [&](const Packet& aPacket) {
        poses += IsPose(aPacket);
        return false;
    };
    Wait(20);
    CHECK(poses == 0);
    CHECK_FALSE((authority.Object(cup) && authority.Object(cup)->grip));
    if (!refused)
        // The reliable release carries the rest.
        CHECK(shown.back() == 2 * kStep);
}

TEST_CASE_METHOD(HeldGames, "A writer time far ahead cannot keep a released cup held on the copy",
                 "[physics][held][req:features/physics:R1]")
{
    REQUIRE(Grabbed());
    Lift(5);
    const auto action = authority.Object(cup)->grip.value_or(Grip{}).action;
    guest.Items().Moved(world, {cup, action, UINT64_MAX / 2, 15});
    Wait(2);
    away.held.reset();
    Wait(36); // About 580 ms: past the 500 ms release watch.
    REQUIRE_FALSE(authority.Object(cup)->grip);
    CHECK_FALSE(supported.back());
    CHECK(home.positions.at(cup) == authority.Object(cup)->pose);
}

TEST_CASE_METHOD(HeldGames, "A release arriving before the copy shows any held pose still plays the steps, then rests",
                 "[physics][held][req:features/physics:R1]")
{
    REQUIRE(Grabbed());
    // A lifted frame and the release both arrive inside the copy's 60 ms delay.
    Lift(1);
    away.held.reset();
    Frame();
    REQUIRE(std::ranges::all_of(shown, [](float aX) { return aX == 0; }));
    Wait(40);
    REQUIRE_FALSE(authority.Object(cup)->grip);
    // Never at the rest early and then back through the delayed steps.
    CHECK(BehindOwner());
    CHECK(shown.back() == kStep);
    CHECK(home.positions.at(cup) == authority.Object(cup)->pose);
    CHECK_FALSE(supported.back());
}
