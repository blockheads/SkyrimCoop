#include <array>
#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/GraphSamples.h>

using namespace Coop;
using namespace TestHarness::Graphs;

TEST_CASE("Graph comparison follows published updates across a point, events and split runs", "[harness][graph]")
{
    const GraphStreamId stream{{SubjectId{0x100000011}, LifeId{4}}, 7};
    const GraphInput step{GraphOperation::Update, 8200};
    const GraphInput event{GraphOperation::Event};
    const std::array records{GraphRecording{{}, GraphPoint{{stream, 15, 8}}},
                             GraphRecording{{}, GraphRun{{stream, 15, 8}, {step, event}}},
                             GraphRecording{{}, GraphRun{{stream, 17, 9}, {event, step}}}};
    std::array samples{Sample{8200}, Sample{8200}};
    const auto match = MatchSamples(records, samples);
    REQUIRE(match.exact);
    CHECK(match.last.stream == stream);
    CHECK(match.last.operation == 19);
    CHECK(samples[0].update == 9);
    CHECK(samples[1].update == 10);
}

TEST_CASE("A partial graph window cannot attribute a neighbor's state to the missing step", "[harness][graph]")
{
    const std::array records{
        GraphRecording{{}, GraphRun{{{}, 12, 6}, {{GraphOperation::Update, 10}, {GraphOperation::Update, 20}}}}};
    std::array samples{Sample{10}, Sample{21}};
    const auto mismatch = MatchSamples(records, samples);
    CHECK_FALSE(mismatch.exact);
    CHECK(mismatch.last.update == 8);
    CHECK_FALSE(MatchSamples(records, std::span(samples).first(1)).exact);
    CHECK_FALSE(MatchSamples(records, {}).exact);
}

TEST_CASE("A copy samples the outer behaviour once before native update continues", "[harness][graph]")
{
    ReplaySample step;
    step.Enter(false);
    CHECK_FALSE(step.Leave());
    CHECK_FALSE(step.taken);

    step.Enter(true);
    step.Enter(false);
    step.Enter(true);
    CHECK_FALSE(step.Leave());
    CHECK_FALSE(step.Leave());
    CHECK(step.Leave());
    CHECK(step.taken);
    step.Enter(true);
    CHECK_FALSE(step.Leave());
    CHECK_FALSE(ReplaySample{}.taken);
}
