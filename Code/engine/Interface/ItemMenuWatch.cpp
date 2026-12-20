#include <Interface/ItemMenuWatch.h>

#include <ItemMenuGate.h>
#include <ItemMenuRebuild.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <GameListUnlink.h>
#include <Memory.h>
#include <TES.h>

#include <atomic>
#include <thread>
#include <Functions/Interface.h>

namespace ItemMenuWatch
{
namespace
{
constexpr std::array<const char*, ItemMenuChanges::kMenus> cNames{"ContainerMenu", "BarterMenu", "InventoryMenu"};
std::array<std::atomic<IMenu*>, ItemMenuChanges::kMenus> s_open{};
// The holder each open menu lists beside the player, read on the UI's thread for the other threads' Note.
std::array<std::atomic<uint32_t>, ItemMenuChanges::kMenus> s_holder{};
std::atomic<uint32_t> s_player{};
ItemMenuChanges s_changes;
// ContainerMenu and BarterMenu refill whole only from a named count of 0 (51144, 50958); InventoryMenu is not read.
PendingRebuilds s_pending;
ItemMenuGate s_gate;
thread_local int t_changeDepth = 0;
thread_local int t_uiDepth = 0;

auto Elapsed() noexcept
{
    return [cStart = std::chrono::steady_clock::now()] {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - cStart).count());
    };
}

void Pause() noexcept
{
    std::this_thread::yield();
}

uint32_t ListedHolder(Kind aKind) noexcept
{
    switch (aKind)
    {
    case Kind::Container: return TESObjectREFR::FormIdByHandle(ContainerMenu::GetTargetRefHandle());
    case Kind::Barter: return TESObjectREFR::FormIdByHandle(BarterMenu::GetTargetRefHandle());
    case Kind::Inventory: return 0;
    }
    return 0;
}

// The menu's list and the count of items its next rebuild would re-read alone.
std::pair<ItemList*, uint32_t*> ListOf(Kind aKind, IMenu* apMenu) noexcept
{
    switch (aKind)
    {
    case Kind::Container: return {static_cast<ContainerMenu*>(apMenu)->pItemList, &static_cast<ContainerMenu*>(apMenu)->ChangedFormCount};
    case Kind::Barter: return {static_cast<BarterMenu*>(apMenu)->pItemList, &static_cast<BarterMenu*>(apMenu)->ChangedFormCount};
    case Kind::Inventory: return {static_cast<InventoryMenu*>(apMenu)->pItemList, &static_cast<InventoryMenu*>(apMenu)->ChangedFormCount};
    }
    return {};
}

// A bit per open menu listing this holder.
uint32_t Note(uint32_t aForm, bool aContainer) noexcept
{
    uint32_t listed = 0;
    if (!aForm)
        return listed;
    for (size_t i = 0; i < s_open.size(); ++i)
        if (s_open[i].load(std::memory_order_acquire))
        {
            const ItemMenuView cView{.Open = true,
                                     .Lists = {s_holder[i].load(std::memory_order_acquire), s_player.load(std::memory_order_acquire)},
                                     .AnyContainer = static_cast<Kind>(i) == Kind::Barter};
            if (MustRebuildFirst(cView, aForm, aContainer))
            {
                s_changes.Note(i);
                listed |= 1u << i;
            }
        }
    return listed;
}

// Barter's stock aliases its holders' lists (13770 merges them, 16136 reads each again at the next fill): the holder's
// lists are unlinked from it before a change that may free one (item-menus.md, "Barter's stock and a copy's reconcile").
void ForgetStockLists(const TESObjectREFR* apHolder) noexcept
{
    const auto* pManager = ModManager::Get();
    const auto* pStock = pManager ? pManager->merchantInventory : nullptr;
    const auto* pChanges = apHolder->GetContainerChanges();
    if (!pStock || !pStock->entries || !pChanges || !pChanges->entries)
        return;
    std::vector<const ExtraDataList*> held;
    for (const auto* pEntry : *pChanges->entries)
        if (pEntry && pEntry->dataList)
            for (const auto* pList : *pEntry->dataList)
                if (pList)
                    held.push_back(pList);
    if (held.empty())
        return;
    size_t taken = 0;
    for (const auto* pEntry : *pStock->entries)
        if (pEntry && pEntry->dataList)
            taken += UnlinkIf(*pEntry->dataList, [&](const ExtraDataList* apList) { return std::ranges::find(held, apList) != held.end(); },
                              [](auto* apNode) { Memory::Free(apNode); });
    if (taken)
        spdlog::debug("ItemMenuWatch: {} of {:X}'s lists taken out of barter's stock before its change", taken, apHolder->formID);
}

// Each noted open menu: its named items' count to 0, so the rebuild is the full one, then Update_Impl (selection hidden
// at once; rebuilt at the next 82082).
void RebuildNoted() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    s_player.store(pPlayer ? pPlayer->formID : 0, std::memory_order_release);
    UI* pUI = UI::Get();
    for (size_t i = 0; i < s_open.size(); ++i)
    {
        const auto cKind = static_cast<Kind>(i);
        IMenu* pMenu = s_open[i].load(std::memory_order_acquire);
        // Still the UI's menu of that name: one gone without a hide message is dropped, never read.
        if (pMenu && (!pUI || pUI->FindMenuByName(cNames[i]) != pMenu))
        {
            Hidden(cKind);
            pMenu = nullptr;
        }
        if (pMenu)
            s_holder[i].store(ListedHolder(cKind), std::memory_order_release);
        if (!s_changes.Take(i, pMenu != nullptr) || !pPlayer)
            continue;
        const auto [pList, pChanged] = ListOf(cKind, pMenu);
        if (!pList)
            continue;
        // No items named: the rebuild reads the whole list, not only those (51144 -> 51146, 50958 -> 50960).
        *pChanged = 0;
        if (cKind != Kind::Inventory)
            s_pending.Queue(i, pMenu);
        // The player as owner: every item menu's kInventoryUpdate takes it (403520; 51126, 50945, 51848).
        ENGINE_FUNCTION(s_update, 51031);
        s_update.Get()(pList, pPlayer);
    }
}
} // namespace

void Shown(Kind aKind, IMenu* apMenu) noexcept
{
    s_pending.Drop(static_cast<size_t>(aKind));
    s_holder[static_cast<size_t>(aKind)].store(ListedHolder(aKind), std::memory_order_release);
    s_open[static_cast<size_t>(aKind)].store(apMenu, std::memory_order_release);
}

void Hidden(Kind aKind) noexcept
{
    s_pending.Drop(static_cast<size_t>(aKind));
    s_open[static_cast<size_t>(aKind)].store(nullptr, std::memory_order_release);
}

void Arriving(Kind aKind, IMenu* apMenu, const UIMessage& acMessage) noexcept
{
    if (aKind == Kind::Inventory || acMessage.eType != UIMessage::kInventoryUpdate || !apMenu)
        return;
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pData = static_cast<const InventoryUpdateData*>(acMessage.data);
    const ItemMenuUpdate cUpdate{.Inventory = pData != nullptr,
                                 .Handle = pData ? pData->inventoryRef : 0,
                                 .Named = pData && pData->updateObj};
    const uint32_t cTarget =
        aKind == Kind::Container ? ContainerMenu::GetTargetRefHandle() : BarterMenu::GetTargetRefHandle();
    if (!pPlayer || !s_pending.Arrive(static_cast<size_t>(aKind), apMenu, cUpdate, pPlayer->GetHandle().handle.iBits, cTarget))
        return;
    // Named forms queued before ours (each write's own 52849) would make this a partial refill. The count is the size of
    // a BSTArray of form pointers the menu does not own: the buffer stays the menu's, freed by 51144 or reused.
    if (const auto [pList, pChanged] = ListOf(aKind, apMenu); pChanged)
        *pChanged = 0;
}

Change::Change(const TESObjectREFR* apHolder) noexcept
    : m_form(apHolder ? apHolder->formID : 0), m_container(apHolder && apHolder->formType != FormType::Character)
{
    const uint32_t cListed = Note(m_form, m_container);
    if (!cListed)
        return;
    m_counted = true;
    // Inside a listed change on this thread (the outer one holds the gate), or the UI's own (a menu's take, 51141):
    // it is the reader itself.
    if (t_changeDepth++ == 0 && t_uiDepth == 0)
    {
        m_gated = true;
        if (!s_gate.RemovalBegin(Elapsed(), Pause))
            spdlog::warn("ItemMenuWatch: a change to {:X} went on while the UI read its menu ({} us)", m_form, ItemMenuGate::kWaitMicros);
    }
    // Ours only: the UI's own purchase (0x1401C2590) walks the stock and holds its next node.
    if (m_gated && cListed & 1u << static_cast<uint32_t>(Kind::Barter) && m_form != s_player.load(std::memory_order_acquire))
        ForgetStockLists(apHolder);
}

Change::~Change()
{
    Note(m_form, m_container);
    if (m_counted)
        --t_changeDepth;
    if (m_gated)
        s_gate.RemovalEnd();
}

UiCall::UiCall() noexcept
{
    if (t_uiDepth++ > 0)
        return;
    // A UI call inside this thread's own listed change waits for nobody: it would wait for itself.
    if (t_changeDepth > 0)
    {
        RebuildNoted();
        return;
    }
    m_gated = true;
    if (!s_gate.UiBegin(Elapsed(), Pause))
        spdlog::warn("ItemMenuWatch: the UI read its menus while a listed change still ran ({} us)", ItemMenuGate::kWaitMicros);
    RebuildNoted();
}

UiCall::~UiCall()
{
    --t_uiDepth;
    if (m_gated)
        s_gate.UiEnd();
}
} // namespace ItemMenuWatch
