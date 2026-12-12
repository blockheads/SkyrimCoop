// The host's scripts' animations on a guest's object (docs/design/traps.md): in order, each once its graph takes it.
#include <catch2/catch.hpp>

#include <animation/ObjectAnimations.h>

#include <vector>

TEST_CASE("An animation its graph refuses waits for it, and the next stays behind it", "[ObjectAnimations]")
{
    ObjectAnimations<int, std::pair<int, std::string>> animations;
    const std::chrono::steady_clock::time_point cStart{};
    bool busy = false;
    std::vector<std::pair<int, std::string>> played;
    const auto cSend = [&](const std::pair<int, std::string>& acEvent) {
        if (busy && acEvent.first == 1)
            return false;
        played.push_back(acEvent);
        return true;
    };
    animations.Play(1, {1, "180For"}, cStart, cSend);
    busy = true; // its clip still runs here
    animations.Play(1, {1, "180Back"}, cStart, cSend);
    animations.Play(1, {1, "Rearm"}, cStart, cSend);
    animations.Play(2, {2, "Single"}, cStart, cSend); // another object's
    CHECK(played == std::vector<std::pair<int, std::string>>{{1, "180For"}, {2, "Single"}});
    busy = false;
    animations.Update(cStart + std::chrono::milliseconds(200), cSend);
    CHECK(played.size() == 4);
    CHECK(played[2].second == "180Back");
    CHECK(played[3].second == "Rearm");
    CHECK(animations.Empty());
}

TEST_CASE("An animation its graph never takes is given up", "[ObjectAnimations]")
{
    ObjectAnimations<int, std::pair<int, std::string>> animations;
    const std::chrono::steady_clock::time_point cStart{};
    const auto cNever = [](const std::pair<int, std::string>& acEvent) { return acEvent.second == "Reset"; };
    animations.Play(1, {1, "NotHere"}, cStart, cNever);
    animations.Play(1, {1, "Reset"}, cStart + std::chrono::seconds(1), cNever);
    CHECK_FALSE(animations.Empty());
    animations.Update(cStart + std::chrono::seconds(3), cNever);
    CHECK(animations.Empty());
}

TEST_CASE("A change behind a waiting animation of its object waits behind it, in the host's order", "[ObjectAnimations]")
{
    // A tripwire: the host's TRIGGER, then its destroyed flag (warehouse_traps_hurt_both, 2026-11-24).
    ObjectAnimations<int, std::string> animations;
    const std::chrono::steady_clock::time_point cStart{};
    bool busy = true;
    std::vector<std::string> applied;
    const auto cSend = [&](const std::string& acChange) {
        if (acChange == "TRIGGER" && busy)
            return false;
        applied.push_back(acChange);
        return true;
    };
    animations.Play(1, "TRIGGER", cStart, cSend);
    REQUIRE(animations.Waiting(1));
    animations.Play(1, "destroyed", cStart, cSend);
    CHECK(applied.empty());
    busy = false;
    animations.Update(cStart + std::chrono::milliseconds(100), cSend);
    CHECK(applied == std::vector<std::string>{"TRIGGER", "destroyed"});
    CHECK_FALSE(animations.Waiting(1));
}

TEST_CASE("A live change of an object not here yet waits for it, then the next of it goes", "[ObjectAnimations]")
{
    // A /spawn horse: the host's owner row of the new horse came before its spawn (GameTests, dev_command_flows).
    ObjectAnimations<int, std::string> changes;
    const std::chrono::steady_clock::time_point cStart{};
    bool here = false;
    std::vector<std::string> applied;
    const auto cSend = [&](const std::string& acChange) {
        if (!here)
            return false;
        applied.push_back(acChange);
        return true;
    };
    changes.Play(2, "owner", cStart, cSend);
    changes.Play(2, "faction", cStart, cSend);
    CHECK(applied.empty());
    here = true;
    changes.Update(cStart + std::chrono::milliseconds(200), cSend);
    CHECK(applied == std::vector<std::string>{"owner", "faction"});
    CHECK(changes.Empty());
}
