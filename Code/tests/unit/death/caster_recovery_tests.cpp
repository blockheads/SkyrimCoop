#include <catch2/catch.hpp>
#include <death/rules/Casters.h>
#include <death/rules/CriticalStage.h>

using namespace Coop;

TEST_CASE("A returning caster must stand before its graph is restored", "[death]")
{
    CHECK(RecoverCaster(false, false) == CasterRecovery::Stop);
    CHECK(RecoverCaster(true, false) == CasterRecovery::Renew);
    CHECK(RecoverCaster(true, true) == CasterRecovery::Stand);
    CHECK(RecoverCaster(true, true, true) == CasterRecovery::Stop);
    CHECK(RecoverCaster(true, true, false) == CasterRecovery::RestoreGraph);
    CHECK_FALSE(CriticalStage::HidesMarkedBody({}));
    CHECK_FALSE(CriticalStage::HidesMarkedBody(false));
    CHECK(CriticalStage::HidesMarkedBody(true));
}
