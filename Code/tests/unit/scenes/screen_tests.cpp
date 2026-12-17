#include <catch2/catch.hpp>
#include <join/rules/SaveRequests.h>
#include <limits>
#include <scenes/rules/Playback.h>
#include <scenes/rules/Screen.h>
#include <scripts/rules/Invocation.h>

using namespace Coop;

namespace
{
constexpr WorldId world{3};
constexpr PlayerId host{2}, guest{4};
constexpr ActorLife actor{SubjectId{5}, LifeId{1}};
const ScriptView view{world, host, host, {{guest, actor}}};
} // namespace

TEST_CASE("A story stage keeps the doer and shares its screen across subsequent calls",
          "[screen][scripts][req:party/the-partys:R10]")
{
    const SceneSource pull{{world, {.player = guest, .character = actor}}, 7};
    CHECK(ScreenAudience(pull.cause, host) == guest);
    const ScriptInvocation line{std::make_shared<const ScriptView>(view), pull.cause};
    const auto stage = line.Plan({{"Quest", "SetStage"}});
    CHECK(stage.cause.line.player == guest);
    CHECK(ScreenAudience(stage.cause, host) == PlayerId{});
    const auto setup = DeliverScript(view, {123, "OnInit"}, {}, {});
    REQUIRE(setup);
    CHECK(ScreenAudience(*setup, host) == host);
    const auto load = DeliverScript(view, {123, "OnPlayerLoadGame"}, {}, {});
    REQUIRE(load);
    CHECK(ScreenAudience(*load, host) == host);
}

TEST_CASE("A second absorb can reapply the same image without duplicating a hold or replaying an old change",
          "[screen][dragonborn][req:party/the-partys:R10][req:general/once:R2]")
{
    const ScreenEffect image{.op = ScreenOp::Image, .form = 0x280be, .strength = 1.f};
    const ScreenChange first{ActionId{1}, ActionId{1}, image};
    const ScreenChange again{ActionId{2}, first.holder, image};
    const auto held = ChangeScreen({}, first);
    const auto repeated = ChangeScreen(held, again);
    REQUIRE(repeated == ScreenLayers{again});
    CHECK(ScreenStep(held, repeated, image, {}) == image);
    CHECK_FALSE(ScreenStep(repeated, ChangeScreen(repeated, again), image, {}));

    const ScreenChange other{ActionId{3}, ActionId{3}, image};
    const auto both = ChangeScreen(repeated, other);
    CHECK_FALSE(ScreenStep(repeated, both, image, {}));
    auto stop = image;
    stop.release = true;
    const auto remaining = ChangeScreen(both, {ActionId{4}, first.holder, stop});
    CHECK_FALSE(ScreenStep(both, remaining, stop, {}));
    CHECK(ScreenStep(remaining, ChangeScreen(remaining, {ActionId{5}, other.holder, stop}), stop, {}) == stop);
}

TEST_CASE("Image removal by form consumes one shared instance and preserves private holds", "[screen]")
{
    const ScreenEffect image{.op = ScreenOp::Image, .form = 0xef961};
    const ScreenEffect stop{.op = ScreenOp::Image, .release = true, .form = image.form};
    const SceneSource direct{{world}, image.form, true};
    const ScreenHolders held{{{guest, 10}, {{ActionId{1}, ActionId{1}, image}}},
                             {{{}, 30}, {{ActionId{2}, ActionId{2}, image}}},
                             {{{}, 20}, {{ActionId{3}, ActionId{3}, image}}}};
    CHECK(ScreenOwner(held, {}, direct, stop) == 30);
    CHECK(ScreenOwner(held, guest, direct, stop) == 10);
    CHECK(ScreenOwner(held, host, direct, stop) == direct.owner);
    CHECK(ScreenOwner(held, {}, direct, image) == direct.owner);
    CHECK(ScreenOwner(held, {}, {{world}, 20}, stop) == 20);
    CHECK(ScreenOwner(held, {}, {{world}, 40}, stop) == 40);
}

TEST_CASE("An image is still live at its last key and a held fade has no playback time",
          "[screen][join][req:general/arriving-later:R2][req:general/arriving-later:R3]")
{
    CHECK(ImageElapsed(ImageTime{.elapsed = 15.f}) == 0.f);
    CHECK(ImageElapsed(ImageTime{.elapsed = 1.25f, .duration = 1.25f}) == 1.25f);
    CHECK_FALSE(ImageElapsed(ImageTime{.elapsed = 1.26f, .duration = 1.25f}));
    CHECK_FALSE(ImageElapsed(ImageTime{.elapsed = std::numeric_limits<float>::infinity(), .duration = 1.f}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Image, .form = 123, .resume = -1.f}));
    CHECK_FALSE(
        ValidScreenEffect({.op = ScreenOp::Image, .form = 123, .resume = std::numeric_limits<float>::quiet_NaN()}));

    const ScreenEffect partial{.op = ScreenOp::Image, .form = 123, .strength = .6f, .resume = .7f};
    const ScreenChange joined{ActionId{1}, ActionId{1}, partial};
    const auto held = ChangeScreen({}, joined);
    CHECK(ScreenStep({}, held, partial, {}) == partial);
    auto fresh = partial;
    fresh.resume.reset();
    const auto both = ChangeScreen(held, {ActionId{2}, ActionId{2}, fresh});
    CHECK_FALSE(ScreenStep(held, both, fresh, {}));

    auto remove = fresh;
    remove.release = true;
    CHECK_FALSE(ScreenStep({}, {}, remove, {}));
    CHECK(ScreenStep({}, {}, remove, {{123, {}}}) == remove);
    CHECK_FALSE(ScreenStep(held, held, remove, {{123, {}}}));
    remove.resume = 0;
    CHECK_FALSE(ValidScreenEffect(remove));
}

TEST_CASE("Only images in the transferred save can need a late release",
          "[screen][join][save-sync][req:general/arriving-later:R5]")
{
    const ScreenImages saved{{10, {}}, {11, {.excluded = true}}, {12, {.duration = 2.f}}, {13, {}}, {14, {}},
                             {0, {}},  {0xff000001, {}}};
    const auto captured = CapturedImages(saved);
    CHECK(captured == std::vector<uint32_t>{10, 12, 13, 14});
    const ScreenImages now{{11, {}}, {12, {.elapsed = 2.1f, .duration = 2.f}}, {13, {}}};
    const ScreenChange pending{ActionId{4}, ActionId{4}, {.op = ScreenOp::Image, .form = 14}};
    const ScreenChange personal{ActionId{3}, ActionId{3}, {.op = ScreenOp::Image, .form = 13}};
    CHECK(ImagesToClear(captured, now, {pending}, {}) == std::vector<uint32_t>{10, 12});
    CHECK(ImagesToClear(captured, now, {pending}, {personal}) == std::vector<uint32_t>{10, 12, 13});
    CHECK(ImagesToClear(captured, now, {pending, personal}, {personal}) == std::vector<uint32_t>{10, 12});
    CHECK(RefreshImages({pending}, now, ActionId{3}) == ScreenLayers{pending});
    CHECK(RefreshImages({pending}, now, ActionId{4}).empty());
}

TEST_CASE("A box keeps Skyrim's button numbers, including holes left by failed conditions",
          "[messages][req:party/who-the-player-is:R7]")
{
    const ScreenQuestion question{ActionId{5}, host, {"Test", {{"Yes"}, {" "}, {"No"}}}};
    CHECK_FALSE(AcceptAnswer(question, guest, {question.id, 2}));
    CHECK_FALSE(AcceptAnswer(question, host, {ActionId{3}, 2}));
    CHECK_FALSE(AcceptAnswer(question, host, {question.id, 1}));
    CHECK_FALSE(AcceptAnswer(question, host, {question.id, 3}));
    CHECK(AcceptAnswer(question, host, {question.id, 2}));
    CHECK_FALSE(AcceptAnswer(question, host, {question.id, kNoButton}));
}

TEST_CASE("Only the participants' earlier questions wait behind a forced conversation",
          "[messages][force-greet][req:features/dialogue:R8]")
{
    const ScreenQuestion question{ActionId{4}, host, {"Test", {{"OK"}}}};
    Conversation talk{.turn = {ActionId{5}}, .forced = true, .participants = {host}};
    CHECK(Interrupted(question, talk, host));
    CHECK_FALSE(Interrupted(question, talk, guest));
    talk.forced = false;
    CHECK_FALSE(Interrupted(question, talk, host));
    talk.forced = true;
    talk.turn.conversation = ActionId{3};
    CHECK_FALSE(Interrupted(question, talk, host));
}

TEST_CASE("A save refusal identifies the chooser once per autosave series", "[save][screen][req:features/tools:R2]")
{
    const auto first = ExplainRefusal(SaveRequest::Autosave, SaveFailure::Question, false, "Brina");
    CHECK(first.notice.find("Brina") != std::string::npos);
    CHECK(ExplainRefusal(SaveRequest::Autosave, SaveFailure::Question, true, "Brina").notice.empty());
    CHECK(ExplainRefusal(SaveRequest::Quicksave, SaveFailure::Question, true, "Brina").notice == first.notice);
}

TEST_CASE("A scripted camera follows an exact life on each game", "[screen][copies][req:party/the-partys:R10]")
{
    ScriptView actors = view;
    actors.targets.emplace(321, actor);
    const SceneSource quest{{world}, 11};
    REQUIRE(quest.Follow(actors, 321));
    CHECK(quest.Follow(actors, 321)->target == actor);
    CHECK(quest.Follow(actors, 0x14)->release);
    CHECK_FALSE(quest.Follow(actors, 999));
    CopyView copies{world};
    auto& row = copies.actors[actor.actor];
    row.binding = ActorKey{world, actor, 123, 1, 1};
    CHECK_FALSE(CameraTarget(actor, copies, {}));
    row.ready = true;
    REQUIRE(CameraTarget(actor, copies, {}));
    CHECK(CameraTarget(actor, copies, {})->copy == row.binding);
    row.binding->body.life = LifeId{2};
    CHECK_FALSE(CameraTarget(actor, copies, {}));
    row.binding->body = actor;
    row.binding->world = WorldId{999};
    CHECK_FALSE(CameraTarget(actor, copies, {}));
}

TEST_CASE("Untrusted screen effects cannot index a third POV slot or play an arbitrary file",
          "[screen][req:party/the-partys:R10]")
{
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Controls, .flags = UINT32_MAX}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Film, .text = "../skyrim.ini"}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Film, .text = "C:\\movie.bik"}));
    CHECK(ValidScreenEffect({.op = ScreenOp::Film, .text = "BGS_Logo.bik"}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Music, .form = 0xff003333}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::Shake, .strength = std::numeric_limits<float>::infinity()}));
}

TEST_CASE("Only a world timer's screen effects follow the wall, its question keeps its chooser",
          "[questions][screen][req:party/who-the-player-is:R7][req:party/the-partys:R10]")
{
    ScriptCause tick{world, {.player = guest, .character = actor}};
    tick.timer = true;
    CHECK(EffectAudience(tick, host, ScreenOp::Shake) == PlayerId{});
    CHECK(BoxChooser(tick, host) == guest);
    tick.personal = true;
    CHECK(EffectAudience(tick, host, ScreenOp::Shake) == guest);
    tick.personal = false;
    tick.setup = true;
    CHECK(EffectAudience(tick, host, ScreenOp::Shake) == host);
    CHECK(LocalRestriction({world}, {.op = ScreenOp::Controls, .flags = Control::sneak | Control::menus}));
    CHECK_FALSE(LocalRestriction({world}, {.op = ScreenOp::Controls, .flags = Control::move}));
    CHECK_FALSE(LocalRestriction({.world = world, .story = true}, {.op = ScreenOp::Controls, .flags = Control::fight}));
}

TEST_CASE("A scene walk must belong to the host body that sent the place",
          "[screen][scene][req:party/who-the-player-is:R6]")
{
    CopyView copies{world, guest, host};
    auto& leader = copies.actors[actor.actor].record;
    leader.owner = host;
    leader.player = true;
    leader.actor.body = actor;
    leader.actor.state.scene = 42;
    leader.actor.state.package = 71;
    MotionState place{{actor, {}, 100, {SubjectId{3}}}, host};
    CHECK(PlayerScenePackage(copies, &place) == 71);
    place.latest.body.life = LifeId{2};
    CHECK(PlayerScenePackage(copies, &place) == 0);
    place.latest.body = actor;
    leader.owner = guest;
    CHECK(PlayerScenePackage(copies, &place) == 0);
    leader.owner = host;
    leader.actor.state.dead = true;
    CHECK(PlayerScenePackage(copies, &place) == 0);
}

TEST_CASE("A busy menu reader can preserve only the same native walk",
          "[scene][req:party/who-the-player-is:R6][req:party/each-players-own:R8]")
{
    const PackageSlot slot{71, 10, 20, 30};
    ScenePlayer player{.cell = SubjectId{3}, .running = slot, .driven = true, .menu = MenuInput::Unavailable};
    CHECK(CanWalk(player, player.cell, slot.form, true, slot));
    CHECK_FALSE(CanWalk(player, player.cell, slot.form + 1, true, slot));
    ++player.running.started;
    CHECK_FALSE(CanWalk(player, player.cell, slot.form, true, slot));
    player.running = slot;
    player.menu = MenuInput::Taken;
    CHECK_FALSE(CanWalk(player, player.cell, slot.form, true, slot));
}

TEST_CASE("Saved controls respect overlapping holds and the guest's current input", "[screen][join]")
{
    constexpr auto saved = Control::move | Control::fight | Control::menus;
    CHECK(ValidScreenEffect({.op = ScreenOp::SavedControls, .flags = saved}));
    CHECK_FALSE(ValidScreenEffect({.op = ScreenOp::SavedControls, .flags = saved | Control::activate}));

    // Movement belongs to a local hold now. The guest already regained menus during load.
    const ScreenLayers layers{{{}, ActionId{1}, {.op = ScreenOp::Controls, .flags = Control::move}}};
    const auto plan = RestoreControls({.controls = Control::activate}, {.enabled = Control::menus}, saved, layers);
    REQUIRE(plan.play);
    CHECK(plan.play->op == ScreenOp::Controls);
    CHECK(plan.play->release);
    CHECK(plan.play->flags == Control::fight);
    CHECK(plan.taken.controls == (Control::move | Control::activate));
}
