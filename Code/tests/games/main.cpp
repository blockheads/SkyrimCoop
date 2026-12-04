#define CATCH_CONFIG_RUNNER
#include <catch2/catch.hpp>
#include <rpmalloc.h>
#include <spdlog/spdlog.h>

#include <cstdlib>

#include "MemoryLine.h"

__attribute__((constructor(101))) static void EarlyRpmallocInit()
{
    rpmalloc_initialize();
}

void RegisterSpecs();

int main(int argc, char* argv[])
{
    // Every leave logs a warning; GAMETESTS_LOG=debug (or info) shows the services' logs, for a failing flow.
    const char* cpLevel = std::getenv("GAMETESTS_LOG");
    spdlog::set_level(cpLevel ? spdlog::level::from_str(cpLevel) : spdlog::level::err);
    // COOP_NET (scripts/net_check.sh): enet through UdpRelay on the wall clock, the real stack over a bad line.
    if (!std::getenv("COOP_NET"))
        GameTest::TestTime::Install();
    RegisterSpecs();
    return Catch::Session().run(argc, argv);
}
