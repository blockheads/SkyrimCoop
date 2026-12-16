#include <catch2/catch.hpp>
#include <scenes/MoveTypes.h>
#include <scenes/rules/Playback.h>
#include <scenes/rules/Screen.h>

using namespace Coop;
namespace
{
constexpr PlayerId host{2}, guest{4};
constexpr ActorLife actor{SubjectId{5}, LifeId{1}};
} // namespace
TEST_CASE("A shared control release lifts the same script's matching restriction on the host", "[screen]")
{
    ScreenCall call;
    call.effect = {.op = ScreenOp::Controls, .release = true, .flags = Control::fight};
    const ScreenChange held{{}, {}, {.op = ScreenOp::Controls, .flags = Control::fight | Control::sneak}};
    CHECK(DeliverScreen(call, host, &held).restriction == Control::sneak);
    CHECK_FALSE(DeliverScreen(call, host, nullptr).restriction);
    call.effect = {.op = ScreenOp::Idle};
    CHECK(DeliverScreen(call, host, nullptr).stage == ScreenStageRoute::Guests);
    call.source.cause.line = {.player = guest, .character = actor};
    const auto plan = DeliverScreen(call, host, nullptr);
    CHECK(plan.stage == ScreenStageRoute::Player);
    CHECK(plan.target == actor);
    call.effect.target = plan.target;
    CHECK_FALSE(PresentEffect(call.effect, {}));
    CHECK(PresentEffect(call.effect, actor));
}

TEST_CASE("Joining a scene replays only shared holds in action order", "[screen]")
{
    SceneHolders held;
    held[{{}, 1}] = {{ActionId{8}}, {ActionId{5}}};
    held[{host, 3}] = {{ActionId{6}}};
    const auto plan = JoiningScene(held, host, {}, {});
    REQUIRE(plan.changes.size() == 2);
    CHECK(plan.changes.front().id == ActionId{5});
    CHECK(EndQuestion(guest, host, 8) == PendingQuestion::Retain);
    CHECK(EndQuestion(guest, guest, 8) == PendingQuestion::Resume);
    CHECK(EndQuestion({}, {}, 0) == PendingQuestion::Discard);
    CHECK(EndScene(true, true) == SceneExit::Replaced);
    CHECK(EndScene(true, false) == SceneExit::Resume);
    CHECK(EndScene(false, false) == SceneExit::Leave);
}

TEST_CASE("An interrupted question can reopen but a missed answer includes the original prompt", "[screen]")
{
    ScreenPrompt prompt{{ActionId{7}, guest, {"Go?", {{"Yes"}}}}};
    Conversation talk;
    talk.turn.conversation = ActionId{8};
    talk.forced = true;
    talk.participants = {host, guest};
    CHECK(ShowPrompt(prompt, {}, guest, true).step == PromptStep::Open);
    prompt.opened = true;
    CHECK(ShowPrompt(prompt, talk, host, true).close);
    CHECK(ShowPrompt(prompt, {}, host, true).step == PromptStep::Wait);
    CHECK(ShowPrompt(prompt, {}, guest, true).step == PromptStep::Poll);
    CHECK(PollPrompt(prompt.question, guest, ScreenAnswer{ActionId{8}, 0}) == PromptStep::Wait);
    CHECK(PollPrompt(prompt.question, guest, ScreenAnswer{ActionId{7}, 1}) == PromptStep::Reopen);
    prompt.opened = false;
    prompt.result = ScreenAnswer{ActionId{7}, 0};
    CHECK(ReadyPrompt(prompt, talk, guest));
    CHECK(ShowPrompt(prompt, talk, host, true).notice->text == "Go? Yes");
    CHECK_FALSE(ShowPrompt(prompt, talk, guest, true).notice);
}

TEST_CASE("Restoring the camera can fall back to the player and never steals a changed target", "[screen]")
{
    const SceneTarget saved{.restore = 19};
    CHECK(saved.Subject(false, false) == CameraSubject::Player);
    CHECK(SceneTarget{.copy = ActorKey{}}.Subject(true, false) == CameraSubject::Unavailable);
    CHECK_FALSE(RestoreCamera(12, 19));
    CHECK(RestoreCamera(19, 19));
    CHECK(DirectingScreen(false, {0, false, false}));
    CHECK(ChangeCamera({}, saved, {}, {}).restore);
    CHECK(ScreenPlayed(ScreenOp::Driven, {}) == PlayResult::Applied);
    CHECK(ScreenPlayed(ScreenOp::Driven, false) == PlayResult::Retry);
    CHECK(ScreenPlayed(ScreenOp::Controls, false) == PlayResult::Failed);
    CHECK(ChangePackage(true, 8, true, PackageSlot{9}).end);
    CHECK(ChangePackage(true, 8, true, PackageSlot{9}).start);
    CHECK(FailedPackage({})->release);
    CHECK(ImageStart::Decide(2, true, 1, 5, -1, true).write == ImageWrite::Reject);
    CHECK(ImageStart::Decide(1, true, 2, 5, -1, true).write == ImageWrite::Existing);
    CHECK(ImageStart::Decide(1, true, 2, 5, -1, false).time == 4.f);
}

TEST_CASE("Scripted guest moves require a bound mover and a relative marker", "[screen][scripts]")
{
    constexpr WorldId world{12};
    constexpr ActorKey copy{world, actor, 0xff010001};
    const ScriptView view{world, host, host, {{guest, actor, copy}}};
    const ScriptCause cause{world, {{}, {}, guest, actor}};
    const auto guestPlan = ScriptMovePlan::Route(view, cause, true);
    REQUIRE(guestPlan.part == PlayerPart::Guest);
    CHECK(guestPlan.Guest({}, true) == GuestDestination::MissingMover);
    CHECK(guestPlan.Guest(copy, true) == GuestDestination::Absolute);
    CHECK(guestPlan.Guest(copy, false) == GuestDestination::Marker);
    Destination marker;
    marker.place.yaw = 3.f;
    const auto target = guestPlan.ToMarker(marker, {1.f, 2.f, 3.f, 4.f, 5.f, true}, 6.f, 7.f);
    CHECK(target.player == guest);
    CHECK(target.target.place.yaw == 8.f);
    const auto other = guestPlan.ToMarker(marker, {1.f, 2.f, 3.f, 4.f, 5.f, false}, 6.f, 7.f);
    CHECK(other.target.place.yaw == 12.f);
    const auto party = ScriptMovePlan::Route(view, ScriptCause{world}, true);
    QueuedMove moved;
    CHECK(party.Publish({}, moved) == true);
    CHECK_FALSE(party.Publish(moved, moved));
    moved.door = true;
    CHECK_FALSE(party.Publish({}, moved));
    CHECK_FALSE(SceneSource::Announce(PlayerPart::Party, true, true, true, false));
    CHECK(SceneSource::Announce(PlayerPart::Party, true, true, true, true));
    CHECK_FALSE(SceneSource::Announce(PlayerPart::Party, false, true, false, {}));
}
