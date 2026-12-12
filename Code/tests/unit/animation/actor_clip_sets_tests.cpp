#include <animation/ClipExchange.h>
#include <catch2/catch.hpp>

using namespace Coop;

TEST_CASE("A graph manager keeps the last load per slot until its destructor", "[animation][clip-sets]")
{
    ActorClipSets sets;
    const int manager{}, other{};
    sets.Record(&manager, {3, "IdleCounter"});
    sets.Record(&manager, {3, "IdleLook"});
    sets.Record(&manager, {47, "TurnToWalk"});
    sets.Record(&other, {3, "Other"});
    sets.Record(&manager, {4, "IdleChair"});
    const std::vector<ClipSet> held{{3, "IdleLook"}, {4, "IdleChair"}, {47, "TurnToWalk"}};
    CHECK(sets.Held(&manager) == held);
    CHECK(sets.Held(&manager) == held);
    sets.Forget(&manager);
    CHECK(sets.Held(&manager).empty());
    CHECK(sets.Held(&other) == std::vector<ClipSet>{{3, "Other"}});
}
