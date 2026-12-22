#include <Actor.h>
#include <CallSites.h>
#include <EquipManager.h>
#include <FreedWornList.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Drops.h>
#include <Intercepts/Holders.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
HolderCallbacks s_callbacks{};
thread_local FreedWornList s_freed;
thread_local bool s_removing;
using Handle = BSPointerHandle<TESObjectREFR>;
using ItemMenuWatch::Kind;

bool Active()
{
    return s_callbacks.active && s_callbacks.active();
}

bool Proposed(TESObjectREFR* apFrom, TESObjectREFR* apTo, TESBoundObject* apItem, ExtraDataList* apList, int32_t aCount,
              ITEM_REMOVE_REASON aReason)
{
    return !s_removing && apTo && s_callbacks.move && s_callbacks.move(apFrom, apTo, apItem, apList, aCount, aReason);
}

Dropped ObserveDrop(TESObjectREFR* apFrom, TESObjectREFR* apTo, ITEM_REMOVE_REASON aReason)
{
    return aReason == ITEM_REMOVE_REASON::kDropping && !apTo ? BeginDrop(apFrom) : Dropped{};
}

struct RemoveItem : Detour<19689>
{
    static Handle* Hook(TESObjectREFR* apFrom, Handle* apResult, TESBoundObject* apItem, int32_t aCount,
                        ITEM_REMOVE_REASON aReason, ExtraDataList* apList, TESObjectREFR* apTo, const NiPoint3* apDrop,
                        const NiPoint3* apRotate)
    {
        if (apResult && Proposed(apFrom, apTo, apItem, apList, aCount, aReason))
        {
            *apResult = {};
            return apResult;
        }
        const ScopedSet removing(s_removing, true);
        const auto report = ObserveDrop(apFrom, apTo, aReason);
        auto* result = Real(apFrom, apResult, apItem, aCount, aReason, apList, apTo, apDrop, apRotate);
        if (report && result)
            report(result->handle.iBits);
        return result;
    }
};

// During a reset 19694 can free an actor's worn list before its process exists. Input may already
// be disconnected. Preserve the result: one caller in 16059 needs it to continue removing by count.
struct UnequipForRemove : Detour<19694>
{
    static bool Hook(TESObjectREFR* apOwner, TESBoundObject* apItem, uint32_t aCount, ExtraDataList* apList)
    {
        const bool result = Real(apOwner, apItem, aCount, apList);
        s_freed.Unequipped(apList, [&] {
            return apOwner && apItem && s_callbacks.holds && apOwner->formType == FormType::Character &&
                   !s_callbacks.holds(*apOwner, apItem, apList);
        });
        return result;
    }
};

TESObjectREFR* Observed(TESObjectREFR* apRef)
{
    return Active() ? apRef : nullptr;
}

// Items removed with nobody taking them. SendRemovedToNowhereEvents (16065) skips a base container's untouched items.
struct Vanished
{
    uint32_t owner{};
    uint32_t item{};

    void Report() const
    {
        if (owner && item && s_callbacks.removed)
            s_callbacks.removed(owner, item);
    }
};

// Read before the removal, which can free a temporary form.
Vanished ObserveVanished(const TESObjectREFR* apFrom, const TESObjectREFR* apTo, const TESBoundObject* apItem,
                         int32_t aCount)
{
    return !apTo && apFrom && apItem && aCount > 0 ? Vanished{apFrom->formID, apItem->formID} : Vanished{};
}

struct RemoveFromChanges : Detour<16059>
{
    static Handle* Hook(ExtraContainerChanges::Data* apChanges, Handle* apResult, TESObjectREFR* apRef,
                        TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apList,
                        TESObjectREFR* apTo, const NiPoint3* apDrop, TESObjectREFR* apDropped)
    {
        const FreedWornList::Removal removal(s_freed);
        apList = removal.Forward(apList);
        auto* owner = apRef ? apRef : (apChanges ? apChanges->parent : nullptr);
        // A direct inventory removal has no outer 19689.
        if (apResult && Proposed(owner, apTo, apItem, apList, aCount, aReason))
        {
            *apResult = {};
            return apResult;
        }
        const ScopedSet removing(s_removing, true);
        const ItemMenuWatch::Change change(Observed(owner));
        const auto vanished = ObserveVanished(owner, apTo, apItem, aCount);
        auto* result = Real(apChanges, apResult, apRef, apItem, aCount, aReason, apList, apTo, apDrop, apDropped);
        vanished.Report();
        return result;
    }
};

// Every worker reaches 38557 even if its queued actor has disappeared.
template <uint32_t Id, class Data> struct EquipmentTask : Detour<Id>
{
    static void* Hook(EquipManager* apManager, Actor* apActor, TESForm* apItem, Data* apData)
    {
        if (!apActor)
            return nullptr;
        if constexpr (Id == 38934)
        {
            const ItemMenuWatch::Change change(Observed(apActor));
            return Detour<Id>::Real(apManager, apActor, apItem, apData);
        }
        return Detour<Id>::Real(apManager, apActor, apItem, apData);
    }
};

struct UnequipAll : Detour<38899>
{
    static void Hook(EquipManager* apManager, Actor* apActor)
    {
        if (apManager && apActor && s_callbacks.unequipAll)
            return s_callbacks.unequipAll(*apManager, *apActor, &Real);
        Real(apManager, apActor);
    }
};

struct InitLeveledItems : Detour<16129>
{
    static constexpr bool kRecorded = false;
    static void* Hook(ExtraContainerChanges::Data* apChanges)
    {
        const auto call = apChanges && s_callbacks.initialize ? s_callbacks.initialize(apChanges->parent) : LootCall{};
        if (call.skip)
            return nullptr;
        auto* result = Real(apChanges);
        if (call.form && s_callbacks.rolled)
            s_callbacks.rolled(call);
        return result;
    }
};

struct AddLeveledEntries : Detour<16128>
{
    static constexpr bool kRecorded = false;
    static void Hook(ExtraContainerChanges::Data* apChanges, void* apResults, uint32_t aIndex, BGSOutfit* apOutfit)
    {
        if (!apChanges || !s_callbacks.leveled || s_callbacks.leveled(apChanges->parent))
            Real(apChanges, apResults, aIndex, apOutfit);
    }
};

struct AddDeathItems : Detour<37198>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor)
    {
        const auto call = s_callbacks.death ? s_callbacks.death(apActor) : LootCall{};
        if (call.skip)
            return;
        Real(apActor);
        if (call.form && s_callbacks.rolled)
            s_callbacks.rolled(call);
    }
};

struct ResetInventory : Detour<37322>
{
    static void Hook(Actor* apActor, bool aLeveledOnly)
    {
        const ItemMenuWatch::Change change(Observed(apActor));
        Real(apActor, aLeveledOnly);
    }
};

struct ResetOutfit : Detour<418622>
{
    static void Hook(TESNPC* apBase, Actor* apActor, bool aFirst, bool aSecond, bool aThird, bool aFourth)
    {
        const ItemMenuWatch::Change change(Observed(apActor));
        // 16100 clears worn lists directly. Pin this registration before any nested calls.
        const auto changed = s_callbacks.outfit ? s_callbacks.outfit(apActor) : nullptr;
        Real(apBase, apActor, aFirst, aSecond, aThird, aFourth);
        if (changed)
            changed->store(true, std::memory_order_release);
    }
};

void ReportMenu(Kind aKind, bool aShowing)
{
    if (!s_callbacks.opened || aKind == Kind::Inventory)
        return;
    if (!aShowing)
        return s_callbacks.opened(0, false);
    const auto target = aKind == Kind::Container ? ContainerMenu::GetTargetRefHandle() : BarterMenu::GetTargetRefHandle();
    s_callbacks.opened(target, aKind == Kind::Barter);
}

void Watch(Kind aKind, IMenu* apMenu, const UIMessage& aMessage)
{
    ItemMenuWatch::Arriving(aKind, apMenu, aMessage);
    if (aMessage.eType == UIMessage::kShow)
    {
        ItemMenuWatch::Shown(aKind, apMenu);
        ReportMenu(aKind, true);
    }
    else if (aMessage.eType == UIMessage::kHide || aMessage.eType == UIMessage::kForceHide)
    {
        ItemMenuWatch::Hidden(aKind);
        ReportMenu(aKind, false);
    }
}

struct ContainerMessages : Detour<51126>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        Watch(Kind::Container, apMenu, aMessage);
        return Real(apMenu, aMessage);
    }
};

struct TransferItem : Detour<51141>
{
    static bool Hook(void* apMenu, ExtraContainerChanges::Entry* apEntry, uint32_t aCount, bool aTaking)
    {
        if (s_callbacks.transfer && !s_callbacks.transfer(ContainerMenu::GetTargetRefHandle()))
            return false;
        return Real(apMenu, apEntry, aCount, aTaking);
    }
};

const void* s_fine{};
const void* s_training{};

struct PayToContainer : Detour<37511>
{
    static uintptr_t Hook(TESObjectREFR* apFrom, TESObjectREFR* apTo, uint32_t aGold)
    {
        // Unrelated payments can nest inside PayFine. Forward only verified callers.
        const auto* caller = _ReturnAddress();
        if (!s_callbacks.payment || !caller)
            return Real(apFrom, apTo, aGold);
        if (caller == s_fine)
            return s_callbacks.payment(apFrom, apTo, aGold, PaymentCaller::Fine, &Real);
        if (caller == s_training)
            return s_callbacks.payment(apFrom, apTo, aGold, PaymentCaller::Training, &Real);
        return Real(apFrom, apTo, aGold);
    }
};

struct BarterSelect : Detour<50951>
{
    static void Hook(const FxDelegateArgs& aArgs)
    {
        if (!s_callbacks.barter || !s_callbacks.barter(aArgs))
            Real(aArgs);
    }
};

struct BarterMessages : Detour<50945>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        Watch(Kind::Barter, apMenu, aMessage);
        return Real(apMenu, aMessage);
    }
};

struct InventoryMessages : Detour<51848>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        Watch(Kind::Inventory, apMenu, aMessage);
        return Real(apMenu, aMessage);
    }
};

// Job_UI (39042) calls both passes. The loading thread can call 82082 on its own (item-menus.md).
// Flush notes even after disconnect. The menu can outlive the session that freed a list.
struct Reading
{
    Reading()
    {
        if (s_callbacks.reader)
            s_callbacks.reader(true);
    }
    ~Reading()
    {
        if (s_callbacks.reader)
            s_callbacks.reader(false);
    }
    NO_COPY_MOVE(Reading);
};

struct UiMessages : Detour<82082>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(UI* apUI)
    {
        const Reading reading;
        const ItemMenuWatch::UiCall pass;
        return Real(apUI);
    }
};

struct UiMovies : Detour<82083>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(UI* apUI)
    {
        const Reading reading;
        const ItemMenuWatch::UiCall pass;
        return Real(apUI);
    }
};

Initializer s_holders([] {
    Install<RemoveItem>();
    Install<RemoveFromChanges>();
    Install<UnequipForRemove>();
    Install<EquipmentTask<38928, MagicEquipData>>();
    Install<EquipmentTask<38929, EquipData>>();
    Install<EquipmentTask<38930, ShoutEquipData>>();
    Install<EquipmentTask<38933, MagicEquipData>>();
    Install<EquipmentTask<38934, EquipData>>();
    Install<EquipmentTask<38935, ShoutEquipData>>();
    Install<UnequipAll>();
    Install<InitLeveledItems>();
    Install<AddLeveledEntries>();
    Install<AddDeathItems>();
    Install<ResetInventory>();
    Install<ResetOutfit>();
    Install<ContainerMessages>();
    Install<TransferItem>();
    Install<BarterMessages>();
    Install<BarterSelect>();
    s_fine = Engine::CallReturn(40659, SkyrimRuntime::FinePaymentReturn, 37511);
    s_training = Engine::CallReturn(52667, SkyrimRuntime::TrainingPaymentReturn, 37511);
    if (!s_fine)
        spdlog::warn("Unverified fine payment. Skyrim will charge the fine without party splitting.");
    if (!s_training)
        spdlog::warn("Unverified training payment. Skyrim will charge tuition without reporting it to the host.");
    if (s_fine || s_training)
        Install<PayToContainer>();
    Install<InventoryMessages>();
    Install<UiMessages>();
    Install<UiMovies>();
});
} // namespace

void SetHolderCallbacks(HolderCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
