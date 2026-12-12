#include <ContainerEvents.h>
#include <Intercepts/Drops.h>
#include <Intercepts/Holders.h>
#include <Intercepts/Pickup.h>
#include <Play/Inputs.h>
#include <PlayerCharacter.h>
#include <adapters/Crime/Justice.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Drops.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Unequip.h>
#include <adapters/Saves/Progress.h>
#include <game/GameInput.h>
#include <inventory/rules/Take.h>
#include <party/rules/Ownership.h>

namespace Coop::Runtime
{
namespace
{
Native::PlacedItems s_inventory(&Hooks::GrantedPickup);
constexpr uint32_t kPlayer = 0x14;

bool Intercept(const TESObjectREFR* apObject, int32_t aCount)
{
    const auto queue = ActionInput();
    if (!queue)
        return false;
    if (!queue->CanControl())
        return true;
    const auto id = Native::PlacedId(apObject);
    if (!id)
        return false;
    if (*id != SubjectId{} && aCount > 0)
        queue->pickups.Post(*id);
    return true;
}

Hooks::Dropped Dropping(const TESObjectREFR* apFrom)
{
    const auto input = ActionInput();
    if (!input || !apFrom || apFrom != PlayerCharacter::Get())
        return {};
    // Keep the original inbox across the engine call. A load can replace it inside a script.
    return [input](uint32_t aHandle) {
        if (input->CanAct())
            if (const auto drop = Native::CaptureDrop(aHandle))
                input->drops.Post(*drop);
    };
}

bool AfterActivate(bool aBefore, bool aAfter, bool aPending)
{
    const auto queue = ActionInput();
    if (!queue || !queue->CanControl() || aBefore == aAfter)
        return false;
    if (aAfter)
        s_inventory.HoldAttempted();
    return ConsumeFailedHold(aBefore, aAfter, aPending, Native::Target().has_value());
}

bool Active()
{
    return ActionInput() != nullptr;
}

void Reader(bool aBegin)
{
    Native::MenuReader(aBegin);
    if (!aBegin && Native::PlayerBagAvailable())
        if (const auto input = ActionInput())
            input->readersFinished = true;
}

void Opened(uint32_t aHandle, bool aShop)
{
    if (const auto input = ActionInput(); input && input->CanControl())
    {
        auto menu = Native::OpenHolderMenu(aHandle);
        if (aShop)
            menu.barter.emplace();
        input->holders.Post(std::move(menu));
    }
}

bool Barter(const FxDelegateArgs& aArgs)
{
    const auto input = ActionInput();
    if (!input)
        return false;
    if (input->CanControl())
        input->holders.Post(Native::SelectBarter(aArgs));
    return true;
}

uintptr_t Payment(TESObjectREFR* apPayer, TESObjectREFR* apTarget, uint32_t aCost, const void* apCaller,
                  Hooks::PayGold aPay)
{
    if (Native::Justice::Payment(apPayer, apTarget, aCost, apCaller))
        return 0;
    const auto input = ActionInput();
    const auto bill = input ? Native::TrainingCharge(apPayer, apTarget, apCaller) : std::nullopt;
    const auto result = aPay(apPayer, apTarget, aCost);
    if (bill && input->CanAct())
        if (const auto paid = Native::PaidGold(*bill, aCost))
            input->tuition.Post({bill->trainer, paid});
    return result;
}

bool Move(const TESObjectREFR* apFrom, const TESObjectREFR* apTo, const TESBoundObject* apBase, ExtraDataList* apList,
          int32_t aCount, ITEM_REMOVE_REASON aReason)
{
    const auto input = ActionInput();
    if (!input)
        return false;
    auto selection = Native::SelectHolderItem(apFrom, apTo, apBase, apList, aCount, aReason);
    if (selection.input && input->CanControl())
        input->holders.Post(std::move(*selection.input));
    return selection.intercepted;
}

void Moved(uint32_t aFrom, uint32_t aTo, uint32_t aBase)
{
    const auto input = ActionInput();
    if (!input)
        return;
    if (aFrom == kPlayer || aTo == kPlayer)
    {
        // The last created potion may have been released by the time this reaches the serial loop.
        input->changed.Post(aBase >= 0xff000000 ? kBrewed : ItemId{aBase});
        Native::SignalProgress();
    }
    if (aFrom && aFrom != kPlayer)
        input->holderChanges.Post(aFrom);
    if (aTo && aTo != kPlayer && aTo != aFrom)
        input->holderChanges.Post(aTo);
}

void Changed(const TESObjectREFR* apActor, uint32_t aBase)
{
    if (apActor->formType == FormType::Character && apActor->formID != kPlayer)
        if (const auto signal = CopySignal(static_cast<const Actor*>(apActor)))
            signal->store(true, std::memory_order_release);
    Moved(0, apActor->formID, aBase);
}
} // namespace

InventoryPort& ItemPort()
{
    return s_inventory;
}

void ConnectItems()
{
    Native::SetBagClosed([] {
        if (const auto input = ActionInput())
            input->reviewBag = true;
    });
    Native::SetAliasSelector(&SelectAlias);
    ContainerEvents::Configure(&Moved, &Changed);
    Hooks::SetHolderCallbacks({&Active, &Reader, &Opened, &Barter, &Payment, &Move, &CopySignal, &Native::UnequipAll});
    Hooks::SetDropCallback(&Dropping);
    Hooks::SetPickupCallbacks(&Intercept, &AfterActivate);
}
} // namespace Coop::Runtime
