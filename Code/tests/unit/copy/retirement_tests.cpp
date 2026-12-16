#include <DeferredRelease.h>
#include <DeleteSignal.h>
#include <catch2/catch.hpp>

TEST_CASE("A failed actor deletion cannot block another actor or retry forever", "[copies][load]")
{
    Coop::DeferredRelease<int> pending;
    pending.Defer(1);
    pending.Defer(2);
    int tries[4]{};
    const auto remove = [&](int aId) {
        ++tries[aId];
        return aId == 2 && tries[aId] == 2;
    };
    std::vector<int> warned;
    uint64_t now{};
    const auto drain = [&] { return pending.Drain(now, remove, [&](int aId) { warned.push_back(aId); }); };
    REQUIRE_FALSE(drain());
    for (++now; now < 500; ++now)
        CHECK_FALSE(drain());
    CHECK(tries[1] == 1);
    REQUIRE_FALSE(drain());
    CHECK(warned.empty());
    pending.Defer(3);
    for (int i = 0; i < 6; ++i)
    {
        now += 500;
        CHECK_FALSE(drain());
    }
    CHECK(warned == std::vector<int>{1});
    now += 500;
    CHECK_FALSE(drain());
    now += 500;
    CHECK(drain());
    CHECK(drain());
    CHECK(tries[1] == 8);
    CHECK(tries[2] == 2);
    CHECK(tries[3] == 8);
    CHECK(warned == std::vector<int>{1, 3});
}

TEST_CASE("A skipped or rejected copy deletion leaves no VM work in the save", "[copies][load]")
{
    Coop::Native::DeleteSignal signal;
    int job{};
    SECTION("persistent actors skip the queue")
    {
        signal.Returned(true, true);
    }
    SECTION("the VM refused the attempted submission")
    {
        signal.Submitted(&job);
        signal.Returned(false, false);
    }
    CHECK(signal.Finished());
}

TEST_CASE("A copy deletion stays guarded through the observed job", "[copies][load]")
{
    Coop::Native::DeleteSignal signal;
    int job{}, other{};
    SECTION("unobserved submissions still require handle expiry")
    {
        signal.Returned(true, false);
        signal.Ran(&other);
        CHECK_FALSE(signal.Finished());
    }
    SECTION("The worker receives this job")
    {
        signal.Submitted(&job);
        SECTION("the actor becomes persistent while the worker has the job")
        {
            signal.Returned(true, true);
            signal.Ran(&other);
            CHECK_FALSE(signal.Finished());
            signal.Ran(&job);
        }
        SECTION("the worker already ran when the native returns")
        {
            signal.Ran(&job);
            signal.Returned(true, false);
        }
        CHECK(signal.Finished());
    }
}
