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
#include <holders/rules/Transfer.h>
#include <inventory/rules/Hand.h>
#include <party/rules/Ownership.h>
#include <utility>

namespace Coop::Runtime
{
namespace
{
Native::PlacedItems s_inventory(&Hooks::GrantedPickup);
constexpr uint32_t kPlayer = 0x14;
const Native::ActorCopies* s_lootActors{};
Native::Containers* s_lootHolders{};
std::shared_ptr<GameInput> (*s_itemInput)(){};

// A cell can initialize during a solo or host load, before actions reopen or any session exists.
// Record placed container rolls made then on the holder port so joiners still receive them.
Hooks::LootCall Loot(const TESObjectREFR* apOwner, LootStep aStep)
{
    if (!apOwner)
        return {};
    auto input = s_itemInput();
    const auto source = Native::LootSource(apOwner, *s_lootActors);
    if (!source)
        return {};
    const auto world = input ? input->loot.load() : LootWorld::Home;
    if (!AllowLoot(world, *source, aStep))
        return {.skip = true};
    if (aStep == LootStep::Leveled || *source == LootOwner::Player)
        return {};
    const bool publish = PublishRoll(world, *source, aStep);
    if (!input || !input->CanAct())
    {
        if (publish && s_lootHolders)
            s_lootHolders->RecordLoadRoll(apOwner->formID);
        return {};
    }
    return {.form = apOwner->formID, .publish = publish, .scope = std::move(input)};
}

void Rolled(const Hooks::LootCall& aCall)
{
    // A nested load may already have installed a different inbox for the same form.
    if (const auto input = ActionInput(); input && input == aCall.scope)
    {
        input->holderChanges.Post(aCall.form);
        if (aCall.publish)
            input->holderRolls.Post(aCall.form);
    }
}

bool Transfer(uint32_t aHandle)
{
    const auto input = s_itemInput();
    return !input || input->CanTransfer(aHandle);
}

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

void Grabbed(const TESObjectREFR* apObject)
{
    if (const auto queue = ActionInput(); queue && queue->CanControl())
        if (const auto id = Native::PlacedId(apObject); id && *id != SubjectId{})
            queue->grabs.Post(*id);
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
        input->OpenHolder(std::move(menu));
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

uintptr_t Payment(TESObjectREFR* apPayer, TESObjectREFR* apTarget, uint32_t aCost, Hooks::PaymentCaller aCaller,
                  Hooks::PayGold aPay)
{
    if (aCaller == Hooks::PaymentCaller::Fine)
        return Native::Justice::Payment(apPayer, apTarget, aCost) ? 0 : aPay(apPayer, apTarget, aCost);
    const auto input = ActionInput();
    const auto bill = input ? Native::TrainingCharge(apPayer, apTarget) : std::nullopt;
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
    auto selection = Native::SelectHolderItem(apFrom, apTo, apBase, apList, aCount, aReason, input != nullptr);
    if (input && selection.input && input->CanControl())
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

void Removed(uint32_t aOwner, uint32_t aBase)
{
    Moved(aOwner, 0, aBase);
}

void Transferred(uint32_t aFrom, uint32_t aTo, uint32_t aBase)
{
    // Re-equipping the saved outfit also calls Changed, but never moves a list between containers.
    if (aFrom == kPlayer || aTo == kPlayer)
        LoadingPlayerTransfer();
    Moved(aFrom, aTo, aBase);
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

void ConnectItems(const Native::ActorCopies& aActors, Native::Containers& aHolders,
                  std::shared_ptr<GameInput> (*apInput)())
{
    s_lootActors = &aActors;
    s_lootHolders = &aHolders;
    s_itemInput = apInput;
    Native::SetBagClosed([] {
        if (const auto input = ActionInput())
            input->reviewBag = true;
    });
    Native::SetAliasSelector(&SelectAlias);
    ContainerEvents::Configure(&Transferred, &Changed);
    Hooks::SetHolderCallbacks({
        .active = &Active,
        .reader = &Reader,
        .opened = &Opened,
        .barter = &Barter,
        .payment = &Payment,
        .move = &Move,
        .removed = &Removed,
        .outfit = &CopySignal,
        .holds = &Native::HoldsList,
        .unequipAll = &Native::UnequipAll,
        .initialize = [](const TESObjectREFR* owner) { return Loot(owner, LootStep::Initialize); },
        .leveled = [](const TESObjectREFR* owner) { return !Loot(owner, LootStep::Leveled).skip; },
        .death = [](const Actor* actor) { return Loot(actor, LootStep::Death); },
        .rolled = &Rolled,
        .transfer = &Transfer,
    });
    Hooks::SetDropCallback(&Dropping);
    Hooks::SetPickupCallbacks(&Intercept, &AfterActivate, &Grabbed);
}
} // namespace Coop::Runtime
