#include <animation/rules/Replay.h>
#include <animation/rules/Variables.h>
#include <catch2/catch.hpp>

using namespace Coop;

TEST_CASE("Registration and clip scheduling observe native process and slot identity", "[animation]")
{
    CHECK(CanRegisterGraph(0, {}));
    CHECK_FALSE(CanRegisterGraph(42, {}));
    CHECK_FALSE(CanRegisterGraph(42, 1));
    CHECK(CanRegisterGraph(42, 0));
    const auto order = QueueClip(ActorKey{.form = 12}, ClipSet{3});
    CHECK(order.form == 12);
    CHECK(order.slot == 3);
    CHECK(order.previous == ClipResult::Superseded);
}

TEST_CASE("Recording needs an anchor and an invalid graph delta interrupts playback", "[animation]")
{
    CHECK(PlanRecording(false, GraphOperation::Event) == RecordInput::AwaitPoint);
    CHECK(PlanRecording(true, GraphOperation::Update) == RecordInput::Compare);
    CHECK(PlanRecording(true, GraphOperation::Generate) == RecordInput::Append);
    GraphInput input{GraphOperation::Event};
    input.variables.words = {4};
    CHECK(DecodeInput(input, {}).step == WordUpdate::Replace);
    input.variables.words.clear();
    input.incremental = true;
    input.changes = {{0, 6}};
    CHECK(DecodeInput(input, {}).step == WordUpdate::Interrupt);
    const auto update = DecodeInput(input, {4});
    CHECK(update.step == WordUpdate::Expand);
    CHECK(update.words == std::vector<uint32_t>{6});
    input.kind = GraphOperation::Generate;
    CHECK(DecodeInput(input, {4}).words == std::vector<uint32_t>{4});
}
