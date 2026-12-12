#include <Forms/TESFaction.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/World/Loaded.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
std::optional<int32_t> MenuNumber(const GFxValue& aValue)
{
    if ((aValue.type & GFxValue::kTypeMask) != GFxValue::kNumber || !std::isfinite(aValue.value.number) ||
        aValue.value.number < 0 || aValue.value.number > INT32_MAX)
        return {};
    return static_cast<int32_t>(aValue.value.number);
}

bool Restock(TESObjectREFR* apRef, uint32_t aForm)
{
    if (!apRef || apRef->formID != aForm || apRef->formType != FormType::Character || apRef->IsDeleted() ||
        apRef->IsDisabled() || !apRef->baseForm || apRef == PlayerCharacter::Get())
        return false;
    auto* actor = static_cast<Actor*>(apRef);
    ENGINE_FUNCTION(vendor, 37383);
    vendor(actor);
    auto* faction = actor->currentVendorFaction;
    auto* chest = faction ? faction->merchantContainer : nullptr;
    if (!chest)
        return true;
    if (chest->IsTemporary() || chest->IsDeleted() || !chest->baseForm ||
        chest->baseForm->formType != FormType::Container)
        return false;
    const ItemMenuWatch::Change listed(chest);
    if (ReadingMenu())
        return false;
    ENGINE_FUNCTION(restock, 24495);
    restock(faction);
    return chest->GetContainerChanges() != nullptr;
}
} // namespace

std::optional<HolderRead> Containers::OpenShop(const HolderTarget& aMerchant)
{
    if (!InWorld() || ReadingMenu())
        return {};
    if (aMerchant.copy || !aMerchant.handle)
        return HolderRead{};
    // The host may never have opened this merchant's menu. Run the same 13770 restock step,
    // without rebuilding TESDataHandler's shared (possibly another shopper's) list.
    ENGINE_FUNCTION(resolve, 17201);
    TESObjectREFR* ref{};
    auto handle = aMerchant.handle;
    resolve(handle, ref);
    const bool ready = Restock(ref, aMerchant.form);
    if (ref)
        ref->handleRefObject.DecRefHandle();
    if (ReadingMenu())
        return {};
    return ready ? Read(aMerchant) : HolderRead{};
}

HolderInput SelectBarter(const FxDelegateArgs& aArgs)
{
    const HolderInput invalid{.unreadable = true};
    auto* menu = static_cast<BarterMenu*>(aArgs.menu);
    if (!menu || !menu->pItemList || !aArgs.args || aArgs.numArgs < 3 || menu->merchantGold < 0)
        return invalid;
    const auto count = MenuNumber(aArgs.args[0]);
    const auto price = MenuNumber(aArgs.args[1]);
    if (!count || !*count || !price || (aArgs.args[2].type & GFxValue::kTypeMask) != GFxValue::kBoolean)
        return invalid;

    ENGINE_FUNCTION(selected, 51017);
    const auto* row = selected(menu->pItemList);
    auto* entry = row ? row->item : nullptr;
    if (!entry || !entry->form)
        return invalid;
    // This menu entry borrows its first list. Never run the sale's unequip while asking for the price.
    auto stack = Stack(*entry->form, entry->dataList ? entry->dataList->entry.data : nullptr);
    if (!stack)
        return invalid;
    stack->count = *count;
    ENGINE_FUNCTION(experience, 15994);
    const auto speech = experience(entry);
    if (!std::isfinite(speech))
        return invalid;
    auto press = OpenHolderMenu(BarterMenu::GetTargetRefHandle());
    press.move = HolderMove{aArgs.args[2].value.boolean ? HolderActions::Take : HolderActions::Store, std::move(*stack)};
    press.barter = BarterPrice{{}, *price, menu->merchantGold};
    press.speech = speech;
    return press;
}

void Containers::OpenTrade(const HolderTarget& aMerchant)
{
    if (!InWorld())
        return;
    const auto ref = aMerchant.copy ? m_actors.Resolve(*aMerchant.copy) : Reference(aMerchant.handle);
    auto* actor = ref.Get();
    if (!actor || actor->formID != aMerchant.form || actor->IsDead() || actor->IsDisabled() || !actor->currentProcess)
        return;
    ENGINE_FUNCTION(vendor, 37383);
    ENGINE_FUNCTION(open, 50955);
    vendor(actor);
    open(actor);
}

void Containers::CloseTrade()
{
    if (auto* queue = UIMessageQueue::Get())
        queue->AddMessage("BarterMenu", UIMessage::kForceHide, nullptr);
}

void Containers::EarnSpeech(float aExperience)
{
    if (auto* player = PlayerCharacter::Get(); player && InWorld())
    {
        ENGINE_FUNCTION(award, 40488);
        award(player, 17, aExperience, nullptr, 0);
    }
}
} // namespace Coop::Native
