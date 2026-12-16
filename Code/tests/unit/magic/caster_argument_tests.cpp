#include <catch2/catch.hpp>
#include <magic/MagicTypes.h>

using namespace Coop;

TEST_CASE("Only a direct player-base comparison needs the local singleton", "[magic]")
{
    const CasterArguments base{72};
    CHECK(base.SubstitutePlayer());
    CHECK(base.UseSingleton(true));
    CHECK_FALSE(base.UseSingleton(false));
    CHECK_FALSE(CasterArguments{72, true, false}.SubstitutePlayer());
    CHECK_FALSE(CasterArguments{72, false, true}.SubstitutePlayer());
    CHECK_FALSE(CasterArguments{71}.UseSingleton(true));
}

TEST_CASE("Immediate casts only finish on an outstanding location spell", "[magic]")
{
    const ImmediateCast current{false, true};
    CHECK(current.ReadDelivery());
    CHECK(current.Finish(true));
    CHECK_FALSE(current.Finish(false));
    CHECK_FALSE(ImmediateCast{true, true}.Finish(true));
    CHECK_FALSE(ImmediateCast{false, false}.ReadDelivery());
}
