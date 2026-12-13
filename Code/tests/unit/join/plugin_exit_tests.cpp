#include <PluginOwner.h>
#include <ScopedSet.h>
#include <catch2/catch.hpp>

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

TEST_CASE("Only process termination skips the normal plugin destructor", "[join][exit]")
{
    unsigned stops{};
    auto visit = Coop::MakePluginOwner<NativeVisit>(stops);
    visit.reset(); // Session disconnect.
    CHECK(stops == 1);
    {
        const auto unload = Coop::MakePluginOwner<NativeVisit>(stops);
    }
    CHECK(stops == 2);

    NativeVisit* abandoned{};
    {
        const ScopedSet terminating(Coop::PluginDelete::terminating, true);
        const auto quitting = Coop::MakePluginOwner<NativeVisit>(stops);
        abandoned = quitting.get();
    }
    REQUIRE(stops == 2);
    // Reclaim the inert test double for the leak checker.
    const std::unique_ptr<NativeVisit> reclaim{abandoned};
}
