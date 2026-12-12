#pragma once
#include <algorithm>
#include <functional>
#include <holders/HolderPort.h>

namespace Coop::Tests
{
// A hovered entry borrows its owner's list until the next UI pass. A rebuild hides the old selection first.
struct FakeHolders final : HolderPort
{
    std::map<uint32_t, HolderRead> objects;
    bool reading{}, refuse{}, pending{};
    int writes{}, generation{}, listed{};
    int32_t chunk{INT32_MAX};
    std::function<void()> beforeWrite, duringWrite;

    bool Hover()
    {
        if (pending)
        {
            listed = generation;
            pending = false;
        }
        return listed == generation;
    }
    std::optional<HolderRead> Read(const HolderTarget& aTarget) override
    {
        if (reading)
            return {};
        const auto row = objects.find(aTarget.form);
        if (row == objects.end() || (aTarget.handle && aTarget.handle != row->second.handle))
            return HolderRead{};
        return row->second;
    }
    std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) override
    {
        if (beforeWrite)
            beforeWrite();
        const auto before = Read(aTarget);
        if (!before || !before->handle || refuse)
            return before;
        auto& row = objects.at(aTarget.form);
        const auto it = row.items.find(aEdit.item);
        const auto count = it == row.items.end() ? 0 : it->second;
        if (count != aEdit.before)
            return row;
        const auto delta = std::clamp(aEdit.delta, -chunk, chunk);
        const auto next = count + delta;
        if (next > 0)
            row.items[aEdit.item] = next;
        else
            row.items.erase(aEdit.item);
        ++writes;
        ++generation;
        pending = true;
        if (duringWrite)
            duringWrite();
        auto after = row;
        after.attempted = delta < 0 ? -delta : delta;
        return after;
    }
};
} // namespace Coop::Tests
