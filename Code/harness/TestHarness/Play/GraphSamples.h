#pragma once
#include <animation/ReplayTypes.h>
#include <span>
#include <string>
#include <vector>

namespace TestHarness::Graphs
{
// 63587 can skip 58329 or enter it recursively. Take the first matching outer return exactly once.
struct ReplaySample
{
    void Enter(bool aMatches)
    {
        if (depth || (aMatches && !taken))
            ++depth;
    }

    [[nodiscard]] bool Leave()
    {
        if (!depth)
            return false;
        if (--depth)
            return false;
        taken = true;
        return true;
    }

    unsigned depth{};
    bool taken{};
};

struct Sample
{
    uint64_t tick{};
    std::vector<std::string> states;
    uint64_t update{};
};

struct Matching
{
    Coop::GraphCursor last{};
    bool exact{};
};

// Compare only complete drains. Capture can start partway through a run, or the recorder
// can drop pending operations before a fresh point. Neither should shift a later hash.
[[nodiscard]] inline Matching MatchSamples(std::span<const Coop::GraphRecording> aRecords, std::span<Sample> aSamples)
{
    Matching result;
    bool exact = true;
    size_t index{};
    for (const auto& record : aRecords)
    {
        const auto* run = std::get_if<Coop::GraphRun>(&record.data);
        if (!run)
            continue;
        auto cursor = run->first;
        for (const auto& input : run->inputs)
        {
            ++cursor.operation;
            if (input.kind != Coop::GraphOperation::Update)
                continue;
            ++cursor.update;
            result.last = cursor;
            if (index >= aSamples.size() || aSamples[index].tick != input.tick)
                exact = false;
            else
                aSamples[index].update = cursor.update;
            ++index;
        }
    }
    result.exact = exact && index == aSamples.size() && index != 0;
    return result;
}
} // namespace TestHarness::Graphs
