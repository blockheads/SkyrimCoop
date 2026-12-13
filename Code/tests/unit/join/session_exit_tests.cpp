#include <catch2/catch.hpp>
#include <plugin/Play/SessionExit.h>

namespace
{
struct NativeVisit
{
    unsigned& stops;
    ~NativeVisit()
    {
        ++stops;
    }
};
} // namespace

TEST_CASE("An explicit disconnect calls native cleanup while process exit leaves the adapters alone", "[join][exit]")
{
    unsigned stops{};
    std::unique_ptr<NativeVisit> visit;
    NativeVisit* abandoned{};
    {
        const Coop::Runtime::SessionExit<NativeVisit> exit{visit};
        visit = std::make_unique<NativeVisit>(stops);
        visit.reset();
        CHECK(stops == 1);
        // A second session can still be running when Skyrim exits directly to the desktop.
        visit = std::make_unique<NativeVisit>(stops);
        abandoned = visit.get();
    }
    REQUIRE_FALSE(visit);
    CHECK(stops == 1);
    // Stand in for OS reclamation under the leak checker.
    const std::unique_ptr<NativeVisit> reclaim{abandoned};
}
