#include <Diagnostics/ActorIndex.h>
#include <catch2/catch.hpp>

using namespace Coop;

TEST_CASE("Report pairing follows the current life across unrelated temporary forms", "[diagnostics][actors]")
{
    const ActorLife owner{SubjectId{0x100000001}, LifeId{7}};
    const ActorLife visitor{SubjectId{0x100000002}, LifeId{5}};
    constexpr uint32_t horse = 0xff000007, copy = 0xff001234;
    const ActorLife mount{NpcSubject(horse), LifeId{2}};
    CopyView view{WorldId{22}, PlayerId{1}, PlayerId{1}, owner};
    view.actors[mount.actor].record = {view.host, false, ActorReport{mount}};
    auto& host = view.actors[owner.actor];
    host.record = {view.host, true, ActorReport{owner}};
    const auto source = Diagnostics::IndexActors(&view);
    CHECK(source.at(0x14).body == owner);
    CHECK(source.at(horse).body == mount);
    CHECK_FALSE(source.at(horse).copy);

    view.local = visitor;
    view.here = PlayerId{2};
    host.binding = ActorKey{view.world, owner, horse, 3};
    auto& row = view.actors.at(mount.actor);
    row.binding = ActorKey{view.world, mount, copy, 4};
    const auto seen = Diagnostics::IndexActors(&view);
    CHECK(seen.at(0x14).body == visitor);
    CHECK(seen.at(horse).player);
    CHECK(seen.at(horse).body == owner);
    CHECK(seen.at(copy).copy);
    CHECK(seen.at(copy).body == source.at(horse).body);

    row.binding->body.life = LifeId{1};
    host.binding->world = WorldId{21};
    CHECK(Diagnostics::IndexActors(&view).size() == 1);
    CHECK(Diagnostics::IndexActors(nullptr).empty());
}
