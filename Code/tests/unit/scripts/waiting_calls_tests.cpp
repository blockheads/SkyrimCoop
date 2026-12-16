#include <catch2/catch.hpp>
#include <scripts/rules/Placement.h>
#include <scripts/rules/Waits.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife second{SubjectId{20}, LifeId{2}};
} // namespace

TEST_CASE("Only outstanding gifts can be interrupted for a script save", "[scripts]")
{
    ScriptAction action;
    ScriptWaits waits;
    waits.gifts = true;
    waits.actions = std::span(&action, 1);
    CHECK(SaveScripts(waits, false, true, 9).closeThrough == 9);
    CHECK_FALSE(SaveScripts(waits, false, false, 9).closeThrough);
    CHECK_FALSE(SaveScripts(waits, true, true, 9).requestClose);
    action.count = 1;
    CHECK_FALSE(SaveScripts(waits, false, true, 9).requestClose);
    waits.gifts = false;
    CHECK_FALSE(SaveScripts(waits, false, true, 9).publish);
    action.count = 0;
    CHECK(SaveScripts(waits, false, true, 9).publish);
}

TEST_CASE("An interrupted offer still counts the last ordered transfer once", "[scripts]")
{
    GiftWait gift{{}, {4}};
    CHECK(CloseGift(gift, 4) == ScriptGiftStep::Closed);
    gift.step = ScriptGiftStep::Showing;
    CHECK(CloseGift(gift, 3) == ScriptGiftStep::Showing);
    gift.step = CloseGift(gift, 4);
    REQUIRE(gift.step == ScriptGiftStep::Interrupted);
    CHECK_FALSE(ShowingGift(&gift));
    CHECK_FALSE(CreditGift(&gift, {5, 10, true}));
    const auto credited = CreditGift(&gift, {4, 10, true});
    REQUIRE(credited);
    CHECK(credited->value == 10);
    CHECK_FALSE(CreditGift(&*credited, {4, 10, true}));
    CHECK_FALSE(DeliverGift({}, nullptr, ScriptPost::Replaced, guest, *credited).resume);
    gift.step = ScriptGiftStep::Abandoned;
    CHECK(DeliverGift({}, nullptr, {}, guest, gift).cancel);
    CHECK_FALSE(DeliverGift({}, nullptr, {}, guest, gift).resume);
}

TEST_CASE("A query times out to zero and never resumes in a replacement world", "[scripts]")
{
    ScriptView view{WorldId{1}, host, host, {{guest, second}}};
    StatWait stat{{}, guest, {StatKind::Query, "Books Read", 0, second, 8}};
    CHECK(DeliverStat(view, stat, 42, {}).send);
    stat.sent = 42;
    CHECK(DeliverStat(view, stat, 5041, {}).wait);
    const auto timed = DeliverStat(view, stat, 5042, {});
    CHECK(timed.expired);
    CHECK(timed.value == 0);
    CHECK_FALSE(DeliverStat(view, stat, 5042, ScriptPost::Replaced).resume);
    stat.answer = 7;
    CHECK(DeliverStat(view, stat, 5042, {}).value == 7);
    view.party.clear();
    CHECK(DeliverStat(view, stat, 5042, {}).value == 0);
    stat.call.kind = StatKind::Increment;
    CHECK_FALSE(DeliverStat(view, stat, 5042, {}).value);
    CHECK(RunStatCall(stat.call, second, true, true, false, 42, 5041, true) == StatStep::Wait);
    CHECK(RunStatCall(stat.call, second, true, true, true, 42, 5041, true) == StatStep::Checkpoint);
    CHECK(RunStatCall(stat.call, {}, true, true, true, 42, 5041, true) == StatStep::Ignore);
}

TEST_CASE("A guest may keep only a placement previously offered to the same life", "[scripts]")
{
    HostPlacement entry{guest, {second, 6, {0x1234}}, 1};
    auto keep = entry.call;
    keep.action = PlacementAction::Keep;
    CHECK_FALSE(ResolveCreation(guest, keep, entry));
    entry.offered = ScriptPlaced{second, 6, {}, {}, true};
    CHECK_FALSE(ResolveCreation(host, keep, entry));
    REQUIRE(ResolveCreation(guest, keep, entry) == PlacementAction::Keep);
    entry.call.action = PlacementAction::Keep;
    CHECK(CompletePlacement(entry, {}).step == ScriptCreationStep::Marker);
    const ScriptView view{WorldId{1}, host, host, {{guest, second}}};
    const auto expired = DecideScriptPlacement(entry, view, {}, {}, true, 5001);
    REQUIRE(expired.step == PlaceStep::Empty);
    CHECK(CompletePlacement(entry, expired.reply).step == ScriptCreationStep::Release);
    const GuestPlacement waiting{second, 1};
    CHECK(AwaitPlacement(waiting, second, 5000) == LocalPlaceStep::Wait);
    CHECK(AwaitPlacement(waiting, {}, 5000) == LocalPlaceStep::Empty);
    CHECK(PlacementAcknowledgement(true, false) == PlacementAction::Abandon);
}
