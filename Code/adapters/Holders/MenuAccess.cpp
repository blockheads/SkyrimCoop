#include <Forms/TESBoundObject.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Stacks.h>
#include <atomic>

namespace Coop::Native
{
namespace
{
std::atomic<unsigned> s_readers;
std::atomic<bool> s_waiting;
std::atomic<uint32_t> s_watched;

// The character bag cannot distinguish a non-quest-object alias from an otherwise identical stack.
// A repeated store must never spend that protected balance as an ordinary copy.
bool SharesAliasKey(const TESObjectREFR& aPlayer, const TESBoundObject& aBase, const StackKey& aKey)
{
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return false;
    for (const auto* row : *changes->entries)
    {
        if (!row || row->form != &aBase || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
            if (list && list->Contains(ExtraDataType::AliasInstanceArray))
                if (const auto bound = Stack(aBase, list); bound && bound->item == aKey)
                    return true;
    }
    return false;
}
} // namespace

void MenuReader(bool aBegin)
{
    if (aBegin)
        ++s_readers;
    else
        --s_readers;
}

void ForgetHolderMenu()
{
    // An in-flight UI pass still owes its matching end, even across a native load.
    s_watched = 0;
    s_waiting = false;
}

bool ReadingMenu()
{
    return s_readers.load() != 0;
}

bool CanEditPlayerBag()
{
    if (ReadingMenu())
    {
        s_waiting = true;
        return false;
    }
    if (!ReadingItems())
        return true;
    const auto* ui = UI::Get();
    const auto handle = s_watched.load();
    return handle && ui && ui->numItemMenus == 1 && ui->GetMenuOpen("ContainerMenu") &&
           handle == ContainerMenu::GetTargetRefHandle();
}

bool PlayerBagAvailable()
{
    return s_waiting && !ReadingMenu() && CanEditPlayerBag() && s_waiting.exchange(false);
}

HolderInput OpenHolderMenu(uint32_t aHandle)
{
    const auto form = aHandle ? TESObjectREFR::FormIdByHandle(aHandle) : 0;
    s_watched = form ? aHandle : 0;
    if (!form)
        return {}; // A failed resolution closes the previous target too.
    return {{form, aHandle, TESObjectREFR::ActorIdByHandle(aHandle) == form}};
}

HolderSelection SelectHolderItem(const TESObjectREFR* apFrom, const TESObjectREFR* apTo, const TESBoundObject* apBase,
                                 ExtraDataList* apList, int32_t aCount, ITEM_REMOVE_REASON aReason)
{
    const auto* player = PlayerCharacter::Get();
    const auto* ui = UI::Get();
    if (!player || !apFrom || !apTo || !apBase || (apFrom == player) == (apTo == player) ||
        aReason == ITEM_REMOVE_REASON::kDropping || aReason == ITEM_REMOVE_REASON::kSelling || !ui ||
        !ui->GetMenuOpen("ContainerMenu"))
        return {};
    const bool store = apFrom == player;
    const auto* holder = store ? apTo : apFrom;
    const auto handle = ContainerMenu::GetTargetRefHandle();
    if (!handle || holder->GetHandle().handle.iBits != handle)
        return {};

    if (aCount <= 0 || (apList && apList->Contains(ExtraDataType::AliasInstanceArray)))
        return {true};
    auto stack = Stack(*apBase, apList);
    if (!stack || (store && SharesAliasKey(*player, *apBase, stack->item)))
        return {true};
    stack->count = aCount;
    const auto action = store                                   ? HolderAction::Store
                        : aReason == ITEM_REMOVE_REASON::kSteal ? HolderAction::Steal
                                                                : HolderAction::Take;
    return {true, HolderInput{{holder->formID, handle, holder->formType == FormType::Character},
                              HolderMove{action, std::move(*stack)}}};
}
} // namespace Coop::Native
