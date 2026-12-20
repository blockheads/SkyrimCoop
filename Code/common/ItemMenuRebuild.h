#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// An open item menu (ContainerMenu, BarterMenu, InventoryMenu) lists its holders' stacks by their own extra data lists
// (16106 at 0x14023929d). A change to a listed holder is noted on any thread, before and after it; the UI's message
// pass (82082) rebuilds the menu before its callbacks can read the list (docs/re/systems/item-menus.md).
struct ItemMenuView
{
    bool Open{};
    // ContainerMenu: its target (405962) and the player; BarterMenu: the merchant (405823) and the player;
    // InventoryMenu: the player.
    std::array<uint32_t, 2> Lists{};
    // BarterMenu also lists the vendor chest's and the vendor's owned containers' stacks (merged by 0x14023D080):
    // any container (not an actor) counts.
    bool AnyContainer{};
};

[[nodiscard]] constexpr bool MustRebuildFirst(const ItemMenuView& acMenu, uint32_t aHolder, bool aContainer = false) noexcept
{
    return acMenu.Open && aHolder &&
           (aHolder == acMenu.Lists[0] || aHolder == acMenu.Lists[1] || (acMenu.AnyContainer && aContainer));
}

// Each menu's noted change: any thread notes it, the UI's message pass takes it.
class ItemMenuChanges
{
public:
    static constexpr size_t kMenus = 3;

    void Note(size_t aMenu) noexcept { m_changed[aMenu].store(true, std::memory_order_release); }
    // Once per noted change, for a menu still open; a closed menu's is dropped. A note after a take is a new one.
    [[nodiscard]] bool Take(size_t aMenu, bool aOpen) noexcept
    {
        return m_changed[aMenu].exchange(false, std::memory_order_acq_rel) && aOpen;
    }

private:
    std::array<std::atomic<bool>, kMenus> m_changed{};
};

// A kInventoryUpdate as an item menu's case 8 reads it (ContainerMenu 51126 at 0x14091034a, BarterMenu 50945 at
// 0x14090073c): for the player's or the menu's target's handle; a form names one item, none means the whole list.
struct ItemMenuUpdate
{
    bool Inventory{}; // kInventoryUpdate with its data
    uint32_t Handle{};
    bool Named{};
};

// Case 8's own test: an update the menu answers with RebuildItemList (51144, 50958).
[[nodiscard]] constexpr bool RebuildsWhole(const ItemMenuUpdate& acUpdate, uint32_t aPlayer, uint32_t aTarget) noexcept
{
    return acUpdate.Inventory && !acUpdate.Named && acUpdate.Handle &&
           (acUpdate.Handle == aPlayer || acUpdate.Handle == aTarget);
}

// The whole rebuild our watch queued (51031) for one open menu, until that menu handles an update that rebuilds it
// whole. Form-named updates queued earlier by the change's own writes raise the menu's count again, so the rebuild
// would only re-read those forms: that first whole update must start from a count of 0.
class PendingRebuilds
{
public:
    void Queue(size_t aMenu, const void* apMenu) noexcept { m_menus[aMenu].store(apMenu, std::memory_order_release); }
    // Hidden, or replaced by another menu of that kind.
    void Drop(size_t aMenu) noexcept { m_menus[aMenu].store(nullptr, std::memory_order_release); }
    // True once, for the first update this same menu answers by rebuilding whole: zero its count before it does.
    [[nodiscard]] bool Arrive(size_t aMenu, const void* apMenu, const ItemMenuUpdate& acUpdate, uint32_t aPlayer,
                              uint32_t aTarget) noexcept
    {
        if (aMenu >= m_menus.size() || !apMenu || !RebuildsWhole(acUpdate, aPlayer, aTarget))
            return false;
        const void* expected = apMenu;
        return m_menus[aMenu].compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }

private:
    std::array<std::atomic<const void*>, ItemMenuChanges::kMenus> m_menus{};
};
