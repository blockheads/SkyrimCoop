#include <catch2/catch.hpp>
#include <vector>
#include <death/rules/Equipment.h>
#include <death/rules/Life.h>
#include <death/rules/Recovery.h>
#include <death/rules/Spectating.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2}, other{3};
constexpr ActorLife down{SubjectId{12}, LifeId{3}};
constexpr Destination hall{0, {SubjectId{5}, 0, 0, 0}};
constexpr Destination farEnd{0, {SubjectId{5}, 40, 0, 0}};
constexpr Destination byDoor{0, {SubjectId{5}, 0, -3, 0}};
} // namespace

TEST_CASE("Only this life and its owner can report a fall", "[death][req:general/once:R3]")
{
    ActorFacts actor{down, guest, true, true};
    CHECK(AcceptFall(guest, actor, down));
    CHECK_FALSE(AcceptFall(host, actor, down));
    CHECK_FALSE(AcceptFall(guest, actor, {down.actor, LifeId{2}}));
    actor.player = false;
    CHECK_FALSE(AcceptFall(guest, actor, down));
    actor.player = true;
    actor.alive = false;
    CHECK_FALSE(AcceptFall(guest, actor, down));
}

TEST_CASE("Ten played seconds start again when a fight ends", "[death][req:features/respawn:R1]")
{
    RecoveryClock clock;
    clock = AdvanceRecovery(clock, 5000, false, false);
    clock = AdvanceRecovery(clock, 14999, false, false);
    CHECK(clock.remaining == 1);
    clock = AdvanceRecovery(clock, 15000, true, false);
    clock = AdvanceRecovery(clock, 20000, false, false);
    CHECK(clock.remaining == 10000);
    clock = AdvanceRecovery(clock, 24000, false, false);
    clock = AdvanceRecovery(clock, 24001, false, true);
    clock = AdvanceRecovery(clock, 80500, false, false);
    CHECK(clock.remaining == 6000);
    clock = AdvanceRecovery(clock, 86500, false, false);
    CHECK(clock.remaining == 0);
}

TEST_CASE("The closest eligible survivor wins first watch and return, then cycling keeps the choice",
          "[death][req:party/which-player:R2][req:features/spectating:R1]")
{
    const std::vector<Survivor> choices{{host, farEnd}, {other, byDoor}};
    CHECK(ChooseSurvivor(host, hall, choices) == other);
    CHECK(ChooseSurvivor(host, {}, choices) == host);
    CHECK(ChooseSurvivor(host, hall, {}) == PlayerId{});
    CHECK(WatchSurvivor(choices, other, host, 0) == other);
    CHECK(WatchSurvivor(choices, other, other, 1) == host);
    CHECK(WatchSurvivor(choices, host, host, -1) == other);
    CHECK(WatchSurvivor(choices, guest, host, 0) == host);
}

TEST_CASE("A death owns only the controls it took", "[death][cutscene]")
{
    CHECK(ReleaseControls(0b1011, 0b0011) == 0b1000);
    CHECK(ReleaseControls(0b1011, 0) == 0b1011);
}

TEST_CASE("Recovery requires the same body, its landing and a living anchor", "[death][travel]")
{
    const Recovery status{down, RecoveryStage::Returning};
    const std::vector<Survivor> survivors{{host, farEnd}};
    PartyLife member{guest, down, false, false, hall};
    CHECK(DecideRecovery(status, member, survivors, false) == RecoveryStep::Travel);
    member.returning = ReturnTrip{{ActionId{3}, host, 0, TravelOrder::Recall, farEnd}};
    CHECK(DecideRecovery(status, member, survivors, false) == RecoveryStep::Wait);
    CHECK(DecideRecovery(status, member, {}, false) == RecoveryStep::Cancel);
    CHECK(DecideRecovery({down, RecoveryStage::Fighting}, member, survivors, false) == RecoveryStep::Cancel);
    member.returning->landed = true;
    CHECK(DecideRecovery(status, member, survivors, true) == RecoveryStep::Wait);
    CHECK(DecideRecovery(status, member, survivors, false) == RecoveryStep::Stand);
    // A landed return already stands on its owner's game: neither a lost anchor nor a fight takes it back.
    CHECK(DecideRecovery(status, member, {}, false) == RecoveryStep::Stand);
    CHECK(DecideRecovery({down, RecoveryStage::Fighting}, member, survivors, false) == RecoveryStep::Stand);
    member.body = *NextLife(down);
    CHECK(DecideRecovery(status, member, survivors, false) == RecoveryStep::Wait);
}

TEST_CASE("One authorization cannot issue two revives while waiting for native readback", "[death][physics]")
{
    CHECK(DecideBody(LifeStage::Dying, FallStage::None, false) == BodyStep::Report);
    CHECK(DecideBody(LifeStage::Dead, FallStage::Down, false) == BodyStep::None);
    CHECK(DecideBody(LifeStage::Dying, FallStage::Returning, false) == BodyStep::None);
    CHECK(DecideBody(LifeStage::Dead, FallStage::Returning, false) == BodyStep::Revive);
    CHECK(DecideBody(LifeStage::Dead, FallStage::Returning, true) == BodyStep::None);
    CHECK(DecideBody(LifeStage::Alive, FallStage::Returning, true) == BodyStep::RemoveRagdoll);
    CHECK_FALSE(CanWatch(LifeStage::Dead, RecoveryStage::Waiting, false));
    CHECK_FALSE(CanWatch(LifeStage::Dead, RecoveryStage::Wiped, false));
}

TEST_CASE("Only an actor that was dead starts a new life", "[death][req:features/respawn:R2]")
{
    CHECK(StartsLife(true, false));
    CHECK_FALSE(StartsLife(true, true));
    CHECK_FALSE(StartsLife(false, false)); // Up from a knockdown (42880) with its own kill move's killer recorded.
}

TEST_CASE("A return stands up on its own landing, before the host's next life", "[death][travel][physics]")
{
    // 37996 keeps a dead reference on its ragdoll each animation step: the landing's own update revives.
    CHECK(DecideBody(LifeStage::Dead, FallStage::Landed, false) == BodyStep::Revive);
    CHECK(DecideBody(LifeStage::Dead, FallStage::Landed, true) == BodyStep::None);
    CHECK(DecideBody(LifeStage::Alive, FallStage::Landed, true) == BodyStep::None);
    CHECK(DecideBody(LifeStage::Alive, FallStage::Returning, true) == BodyStep::RemoveRagdoll);
    CHECK(DecideBody(LifeStage::Dying, FallStage::Landed, false) == BodyStep::None);
}

TEST_CASE("A landed return ends a wipe the host saw first; otherwise a wipe lasts until the world is replaced",
          "[death][travel][req:features/respawn:R3]")
{
    PartyLife hostDown{host, {SubjectId{1}, LifeId{1}}, false, false, hall};
    PartyLife guestDown{guest, down, false, false, hall};
    CHECK_FALSE(StandsUp(guestDown));
    CHECK(DecideWiped(false, std::vector{hostDown, guestDown}));
    CHECK_FALSE(DecideWiped(false, {}));
    guestDown.returning = ReturnTrip{{ActionId{3}, host, 0, TravelOrder::Recall, farEnd}};
    CHECK_FALSE(StandsUp(guestDown));
    CHECK(DecideWiped(true, std::vector{hostDown, guestDown}));
    guestDown.returning->landed = true;
    CHECK(StandsUp(guestDown));
    CHECK_FALSE(DecideWiped(true, std::vector{hostDown, guestDown}));
    hostDown.alive = true;
    CHECK(DecideWiped(true, std::vector{hostDown}));
    CHECK_FALSE(DecideWiped(false, std::vector{hostDown}));
}

TEST_CASE("Only a session player's weapon stays out of death drops and the corpse's mass", "[death][items]")
{
    CHECK(KeepHands(true, true));
    CHECK_FALSE(KeepHands(false, true));
    CHECK_FALSE(KeepHands(true, false));
    CHECK(ExcludeHeldBodies(true, true));
    CHECK_FALSE(ExcludeHeldBodies(false, true));
    CHECK_FALSE(ExcludeHeldBodies(true, false));
    CHECK(DecidePlayerUse(true, true) == PlayerUse::Drag);
    CHECK(DecidePlayerUse(true, false) == PlayerUse::None);
    CHECK(DecidePlayerUse(false, true) == PlayerUse::Native);
}

TEST_CASE("Only death and the co-op return spare a player's summon", "[death][summon][req:features/magic:R2]")
{
    CHECK(KeepSummon(true, false, false));
    CHECK(KeepSummon(true, true, true));
    CHECK_FALSE(KeepSummon(true, true, false)); // An ordinary DispelAllSpells.
    CHECK_FALSE(KeepSummon(false, false, false));
    CHECK_FALSE(KeepSummon(false, true, true));
}
