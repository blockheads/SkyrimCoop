#pragma once
#include <Values/Identity.h>

namespace Coop
{
// A placed reference's owners as 20194 resolves them: its own ExtraOwnership, else its cell's owner.
struct FakePlacedItem
{
    ItemId own{}, cell{};
    [[nodiscard]] const ItemId* GetOwner() const { return own != ItemId{} ? &own : nullptr; }
    [[nodiscard]] const ItemId* ResolvedOwner() const
    {
        if (const auto* owner = GetOwner())
            return owner;
        return cell != ItemId{} ? &cell : nullptr;
    }
    // 20210 with faction permission: the taker's faction (an ItemId here) is the resolved owner.
    [[nodiscard]] bool IsAnOwner(const ItemId* apFaction, bool aUseFaction, bool) const
    {
        const auto* owner = ResolvedOwner();
        return aUseFaction && owner && apFaction && *apFaction == *owner;
    }
};
} // namespace Coop
