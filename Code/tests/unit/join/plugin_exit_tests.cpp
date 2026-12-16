#include <PluginOwner.h>
#include <ScopedSet.h>
#include <catch2/catch.hpp>

TEST_CASE("Only process termination skips the normal plugin destructor", "[join][exit]")
{
    using Lifetime = std::shared_ptr<int>;
    const auto alive = std::make_shared<int>();
    auto visit = Coop::MakePluginOwner<Lifetime>(alive);
    CHECK(alive.use_count() == 2);
    visit.reset(); // Session disconnect.
    CHECK(alive.use_count() == 1);
    {
        const auto unload = Coop::MakePluginOwner<Lifetime>(alive);
    }
    CHECK(alive.use_count() == 1);

    Lifetime* abandoned{};
    {
        const ScopedSet terminating(Coop::PluginDelete::terminating, true);
        const auto quitting = Coop::MakePluginOwner<Lifetime>(alive);
        abandoned = quitting.get();
    }
    REQUIRE(alive.use_count() == 2);
    // Reclaim the inert test double for the leak checker.
    const std::unique_ptr<Lifetime> reclaim{abandoned};
}
