#include <animation/rules/Variables.h>
#include <utility>

namespace Coop
{
std::optional<std::vector<WordChange>> ChangedWords(std::span<const uint32_t> aLast, std::span<const uint32_t> aCurrent)
{
    if (aLast.empty() || aLast.size() != aCurrent.size() || aCurrent.size() > 65536)
        return {};
    std::vector<WordChange> edits;
    for (size_t i = 0; i < aCurrent.size(); ++i)
    {
        if (aCurrent[i] == aLast[i])
            continue;
        edits.push_back({static_cast<uint16_t>(i), aCurrent[i]});
        if (edits.size() * 2 >= aCurrent.size())
            return {};
    }
    return edits;
}

bool ValidChanges(const GraphInput& aInput)
{
    if (!aInput.incremental)
        return aInput.changes.empty();
    if (!aInput.variables.words.empty())
        return false;
    for (size_t i = 1; i < aInput.changes.size(); ++i)
        if (aInput.changes[i - 1].index >= aInput.changes[i].index)
            return false;
    return true;
}

std::optional<std::vector<uint32_t>> ApplyChanges(std::vector<uint32_t> aLast, std::span<const WordChange> aChanges)
{
    if (aLast.empty())
        return {};
    for (const auto& [index, value] : aChanges)
    {
        if (index >= aLast.size())
            return {};
        aLast[index] = value;
    }
    return aLast;
}

RecordInput PlanRecording(bool aStarted, GraphOperation aOperation)
{
    // The first restore already contains inputs observed before the recording acquired an anchor.
    if (!aStarted)
        return RecordInput::AwaitPoint;
    if (aOperation == GraphOperation::Update || aOperation == GraphOperation::Event)
        return RecordInput::Compare;
    return RecordInput::Append;
}

PlaybackWords DecodeInput(const GraphInput& aInput, std::vector<uint32_t> aPrevious)
{
    if (aInput.kind != GraphOperation::Update && aInput.kind != GraphOperation::Event)
        return {WordUpdate::Keep, std::move(aPrevious)};
    if (!aInput.incremental)
        return {WordUpdate::Replace, aInput.variables.words};
    auto expanded = ApplyChanges(std::move(aPrevious), aInput.changes);
    if (!expanded)
        return {WordUpdate::Interrupt};
    return {WordUpdate::Expand, std::move(*expanded)};
}
} // namespace Coop
