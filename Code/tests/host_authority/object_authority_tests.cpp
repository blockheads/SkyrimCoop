#include <catch2/catch.hpp>
#include <world/rules/Activation.h>
#include <world/rules/Traps.h>

using namespace Coop;

TEST_CASE("A player use names its current life, its object and the activation it saw", "[objects][world]")
{
    constexpr PlayerId guest{44};
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    ActorFacts player{body, guest, true, true};
    ObjectUse use{body, {0x1200}, ObjectVerb::Activate, ActionId{5}, 0x800};
    ObjectFacts here{{0x1200}, 0x800, ObjectKind::Door};
    CHECK(MayUse(guest, player, use));
    CHECK_FALSE(MayUse(PlayerId{77}, player, use));
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Activate);
    CHECK(DecideUse(use, here, ActionId{6}, false, false) == UseStep::Reject);
    here.kind = ObjectKind::Passage;
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Reject);
    here.kind = ObjectKind::Chest;
    here.state.lock = {true, 25};
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Reject);
    use.verb = ObjectVerb::Unlock;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Reject);
    use.level = 25;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Unlock);
    use.open = true;
    here.kind = ObjectKind::Passage;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Unlock);
    here.kind = ObjectKind::Door;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::UnlockOpen);
    ++here.base;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Reject);
    use.player.life = LifeId{1};
    CHECK_FALSE(MayUse(guest, player, use));
    use.player = body;
    use.id = {0xff000001};
    CHECK_FALSE(MayUse(guest, player, use));
    use.id.birth = ActionId{22};
    CHECK(MayUse(guest, player, use));
    player.alive = false;
    CHECK_FALSE(MayUse(guest, player, use));
}

TEST_CASE("Only the player offered this plant can commit the harvest", "[objects][world]")
{
    constexpr PlayerId guest{44};
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    HarvestGrant grant{{700}, 12, body, ActionId{20}};
    ObjectOrder result{guest, {body, {700}, ObjectVerb::Harvested, grant.action}};
    CHECK(CompletesPick(result, grant, guest));
    CHECK_FALSE(CompletesPick(result, grant, PlayerId{22}));
    result.use.seen = ActionId{19};
    CHECK_FALSE(CompletesPick(result, grant, guest));
}

TEST_CASE("A stale or foreign contact cannot set off the host's trap", "[traps][world]")
{
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    const ActorFacts player{body, PlayerId{44}, true, true};
    TrapTouch touch{{93}, body};
    CHECK(AcceptTouch(player.owner, player, touch));
    CHECK_FALSE(AcceptTouch(PlayerId{22}, player, touch));
    touch.target.life = LifeId{1};
    CHECK_FALSE(AcceptTouch(player.owner, player, touch));
}
