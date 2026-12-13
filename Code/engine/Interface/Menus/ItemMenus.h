#pragma once

#include <Interface/IMenu.h>
#include <ExtraData/ExtraContainerChanges.h>

// 51583 / 51584 pass this visitor to 51834 once per ordinary filter-list entry.
struct GiftFilterMatch
{
    TESForm* item{};
    void* keywords{};
    bool matched{};
};
static_assert(offsetof(GiftFilterMatch, matched) == 0x10);

struct SelectedEntry
{
    void* data;
    ExtraContainerChanges::Entry* item;
};
static_assert(offsetof(SelectedEntry, item) == 0x08); // ItemList::GetSelectedItem 51017 -> 50951

// CommonLibSSE-NG ItemList: an item menu's native list. Its items' entries hold the listed stacks' own lists (16106 at
// 0x14023929d); UpdatePending, set by Update_Impl (51031), hides the selection until the menu rebuilds it.
struct ItemList
{
    uint8_t pad0[0x50];
    bool UpdatePending;
};

static_assert(offsetof(ItemList, UpdatePending) == 0x50); // read in IDA: ItemList__GetSelectedItem, 51144 at 0x140912e74

// The item menus' lists and the items an item update named (a BSTArray: its size), as their ProcessMessage and rebuild
// read them (IDA 1.7.104). A rebuild with named items re-reads only those (51146, 50960); none: the whole list.
struct ContainerMenu : IMenu
{
    uint8_t pad30[0x18];
    ItemList* pItemList; // 51126, 51130, 51132
    uint8_t pad50[0x20];
    uint32_t ChangedFormCount; // 51126 case 8, 51144, 51146

    // ContainerMenu::GetTargetRefHandle (405962): the open menu's container.
    [[nodiscard]] static uint32_t GetTargetRefHandle() noexcept;
};

struct BarterMenu : IMenu
{
    ItemList* pItemList; // 50945, 50958
    uint8_t pad38[0x58];
    uint32_t ChangedFormCount; // 50945 case 8, 50958
    uint32_t pad94;
    int32_t playerGold;
    int32_t merchantGold; // 50951, sale cap

    // BarterMenu::GetTargetRefHandle (405823): the open menu's merchant.
    [[nodiscard]] static uint32_t GetTargetRefHandle() noexcept;
};

struct InventoryMenu : IMenu
{
    uint8_t pad30[0x18];
    ItemList* pItemList; // 51848, RefreshItemList 51866
    uint8_t pad50[0x20];
    uint32_t ChangedFormCount; // 51848 case 8
};

static_assert(offsetof(ContainerMenu, pItemList) == 0x48);
static_assert(offsetof(ContainerMenu, ChangedFormCount) == 0x70);
static_assert(offsetof(BarterMenu, pItemList) == 0x30);
static_assert(offsetof(BarterMenu, ChangedFormCount) == 0x90);
static_assert(offsetof(BarterMenu, playerGold) == 0x98);
static_assert(offsetof(BarterMenu, merchantGold) == 0x9C);
static_assert(offsetof(InventoryMenu, pItemList) == 0x48);
static_assert(offsetof(InventoryMenu, ChangedFormCount) == 0x70);
