#pragma once
#include <algorithm>
#include <fake/FakeInventory.h>
#include <functional>
#include <holders/HolderPort.h>

namespace Coop::Tests
{
// A hovered entry borrows its owner's list until the next UI pass. A rebuild hides the old selection first.
struct FakeHolders final : HolderPort
{
    explicit FakeHolders(const FakeInventory& aInventory) : m_inventory(aInventory)
    {
    }
    std::map<uint32_t, HolderRead> objects;
    // 16059 keeps a chest's leveled list and its entry even at zero.
    std::map<uint32_t, Bag> rolls;
    bool reading{}, refuse{}, pending{};
    int reads{}, writes{}, generation{}, listed{};
    int32_t chunk{INT32_MAX};
    std::function<void()> beforeWrite, duringWrite;

    std::vector<std::string> notices;
    void Notify(std::string_view aMessage) override
    {
        notices.emplace_back(aMessage);
    }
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
        ++reads;
        if (reading)
            return {};
        const auto row = objects.find(aTarget.form);
        if (row == objects.end() || (aTarget.handle && aTarget.handle != row->second.handle))
            return HolderRead{};
        return Inspect(aTarget.form);
    }
    std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) override
    {
        if (beforeWrite)
            beforeWrite();
        auto before = Read(aTarget);
        if (!before || !before->handle || refuse)
            return before;
        auto& row = objects.at(aTarget.form);
        const auto it = before->items.find(aEdit.item);
        const auto count = it == before->items.end() ? 0 : it->second;
        if (count != aEdit.before)
            return before;
        auto delta = std::clamp(aEdit.delta, -chunk, chunk);
        auto& lists = rolls[aTarget.form];
        const auto roll = lists.find(aEdit.item);
        if (delta < 0 && roll != lists.end() && roll->second > 0)
        {
            delta = std::max(delta, -roll->second);
            roll->second += delta;
        }
        else
        {
            auto& held = row.items[aEdit.item];
            held += delta;
            if (!held)
                row.items.erase(aEdit.item);
        }
        ++writes;
        ++generation;
        pending = true;
        if (duringWrite)
            duringWrite();
        auto after = Inspect(aTarget.form);
        after.attempted = delta < 0 ? -delta : delta;
        return after;
    }

  private:
    const FakeInventory& m_inventory;

    [[nodiscard]] HolderRead Inspect(uint32_t aForm) const
    {
        auto result = objects.at(aForm);
        // The alias mover and menu inspect the same physical list.
        for (const auto& [id, source] : m_inventory.holders)
            if (source == SubjectId{aForm})
                if (const auto key = m_inventory.bound.find(id); key != m_inventory.bound.end())
                    result.bindings.push_back({key->second, 1});
        if (const auto row = rolls.find(aForm); row != rolls.end())
            for (const auto& [item, count] : row->second)
                if (const auto n = HolderCounts{0, count, 1, true}.Total())
                    result.items[item] += n;
        return result;
    }
};
} // namespace Coop::Tests
