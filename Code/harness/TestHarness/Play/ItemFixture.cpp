#include <party/rules/Stacks.h>
#include <EquipManager.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/IngredientItem.h>
#include <Forms/TESBoundObject.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Interface/ItemMenuWatch.h>
#include <Play/Inputs.h>
#include <Play/Online.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/ItemFixture.h>
#include <TestHarness/Play/ItemStacks.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Knowledge.h>
#include <adapters/Saves/Progress.h>
#include <cmath>
#include <game/GameInput.h>
#include <memory>
#include <world/WorldInput.h>

namespace TestHarness
{
namespace
{
using Items::Failure;
using Items::Json;
namespace Native = Coop::Native;

bool ValidFields(const Json& aRequest)
{
    if (!aRequest.is_object() || (aRequest.contains("plain") && !aRequest["plain"].is_boolean()) ||
        (aRequest.contains("name") && !aRequest["name"].is_string()))
        return false;
    for (const auto* field : {"health", "charge"})
        if (const auto it = aRequest.find(field); it != aRequest.end() && !it->is_number())
            return false;
    for (const auto* field : {"object", "item", "form", "index", "actor", "set", "holder", "container", "count",
                              "enchantment", "enchant_charge"})
        if (const auto it = aRequest.find(field); it != aRequest.end() &&
            (!it->is_number_integer() || it->get<uint64_t>() > UINT32_MAX))
            return false;
    return true;
}

Json Knowledge(uint32_t aForm)
{
    const auto* form = aForm ? TESForm::GetById(aForm) : nullptr;
    if (!form || form->IsDeleted() || form->IsStillLoading())
        return Failure("knowledge form unavailable");
    if (const auto* ingredient = Cast<IngredientItem>(form))
    {
        const auto* name = ingredient->GetName();
        return {{"ok", true}, {"name", name ? name : ""},
                {"effects", ingredient->knownEffectFlags & 0xfu}, {"uses", ingredient->playerUses}};
    }
    const auto* enchantment = Cast<EnchantmentItem>(form);
    if (!enchantment)
        return Failure("form is not an ingredient or enchantment");
    // Disenchanting a variant teaches its base enchantment.
    const auto* base = enchantment->pBaseEnchantment ? enchantment->pBaseEnchantment : enchantment;
    if (!base->formID || base->IsDeleted() || base->IsStillLoading())
        return Failure("base enchantment unavailable");
    return {{"ok", true}, {"form", base->formID}, {"known", (base->formFlags & Native::kPlayerKnows) != 0}};
}

Json Skill(const Json& aRequest)
{
    const auto index = aRequest.value("index", UINT32_MAX);
    if (index >= ActorValueInfo::kActorValueCount)
        return Failure("invalid actor value index");
    if (aRequest.contains("actor"))
    {
        const auto* actor = Cast<Actor>(TESForm::GetById(aRequest.value("actor", 0u)));
        if (!actor || actor->IsDeleted())
            return Failure("no such actor");
        return {{"ok", true}, {"level", actor->GetActorValue(index)}};
    }
    const auto* player = PlayerCharacter::Get();
    if (!player || !player->pSkills || !*player->pSkills)
        return Failure("player skills unavailable");
    const auto skill = Skills::GetSkillFromActorValue(static_cast<int32_t>(index));
    return {{"ok", true}, {"level", player->GetActorValue(index)}, {"experience", player->GetSkillExperience(skill)}};
}

bool CanChange(const std::shared_ptr<Coop::GameInput>& aInput)
{
    return aInput ? aInput->CanControl() : !Coop::LocalPlay::Active() && !Coop::Runtime::OnlineBusy();
}

Json Trainings(const Json& aRequest)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return Failure("player unavailable");
    if (aRequest.contains("set"))
    {
        if (!CanChange(Coop::Runtime::ActionInput()))
            return Failure("player cannot act");
        player->skillTrainingsThisLevel = aRequest.value("set", 0u);
        Native::SignalProgress();
    }
    return {{"ok", true}, {"count", player->skillTrainingsThisLevel}};
}

Json Strip(uint32_t aActor)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aActor));
    auto* manager = EquipManager::Get();
    if (!actor || actor->IsDeleted() || !actor->currentProcess || !manager)
        return Failure("actor or equipment unavailable");
    // The normal 38899 intercept rechecks each worn list after unequip.
    ENGINE_FUNCTION(unequip, 38899);
    unequip(manager, actor);
    return {{"ok", true}, {"requested", true}};
}

bool Prepare(TESObjectREFR& aHolder)
{
    // Roll an untouched chest (16038) before creating its changes (16040).
    if (aHolder.formType == FormType::Reference && !aHolder.FindContainerChanges())
        aHolder.InitInventoryIfRequired();
    return !aHolder.IsDeleted() && !Native::ReadingMenu() && aHolder.GetContainerChanges();
}

Json Give(const Json& aRequest, TESBoundObject& aBase, int32_t aCount, const Coop::GameInput* apInput)
{
    const auto id = aRequest.value("holder", 0u);
    auto* holder = id ? Cast<TESObjectREFR>(TESForm::GetById(id)) : PlayerCharacter::Get();
    if (!holder || holder->IsDeleted() || !holder->GetContainer() || aBase.IsTemporary())
        return Failure("expected a holder and a plugin item");
    if (apInput && holder != PlayerCharacter::Get())
    {
        const auto world = apInput->objects.load();
        if (!world || !world->Hosting() || Coop::Runtime::CopySignal(Cast<Actor>(holder)))
            return Failure("stage other inventories on the host's original holder");
    }

    Coop::StackKey item{Coop::ItemId{aBase.formID}};
    item.name = aRequest.value("name", std::string{});
    item.health = aRequest.value("health", 0.f);
    item.enchantment = Coop::ItemId{aRequest.value("enchantment", 0u)};
    const auto maximum = aRequest.value("enchant_charge", 0u);
    if (maximum > UINT16_MAX || (maximum && item.enchantment == Coop::ItemId{}))
        return Failure("expected an enchantment and a valid maximum charge");
    item.enchantCharge = static_cast<uint16_t>(maximum);
    if (aRequest.contains("charge"))
        item.charge = aRequest.value("charge", 0.f);
    if (!item.WellFormed())
        return Failure("invalid item extras");

    const GamePtr<TESObjectREFR> held(holder);
    const ItemMenuWatch::Change writing(holder);
    if (!Prepare(*holder) || (apInput && !apInput->CanControl()))
        return Failure("holder no longer available");
    const auto before = Items::Count(*holder, aBase, item);
    const bool plain = Native::PlainStack(item);
    if (before < 0 || aCount > (plain ? INT32_MAX : INT16_MAX) - before)
        return Failure("unreadable or overflowing stack");
    auto* list = plain ? nullptr : Native::MakeStackList(item, aCount);
    if (!plain && !list)
        return Failure("could not make the requested stack");
    holder->AddObjectToContainer(&aBase, list, aCount, nullptr);
    if (holder->IsDeleted() || Items::Count(*holder, aBase, item) != before + aCount)
        return Failure("the holder did not receive the requested stack");
    return {{"ok", true}};
}

Json Drop(PlayerCharacter& aPlayer, TESBoundObject& aBase, const Items::Selection& aPick)
{
    auto& inventory = Coop::Runtime::ItemPort();
    const auto before = inventory.CountStack(aPick.stack.item);
    if (!ValidDrop(aPick.stack) || !before || *before < aPick.stack.count)
        return Failure("this stack cannot be dropped");
    ENGINE_FUNCTION(drop, 40454);
    uint32_t handle{};
    const auto* result = drop(&aPlayer, &handle, &aBase, aPick.list, aPick.stack.count, nullptr, nullptr);
    const auto form = result && *result ? TESObjectREFR::FormIdByHandle(*result) : 0u;
    if (!form || inventory.CountStack(aPick.stack.item) != *before - aPick.stack.count)
        return Failure("the drop did not produce a loose item and matching bag loss");
    return {{"ok", true}, {"object", form}};
}

Json Store(PlayerCharacter& aPlayer, TESBoundObject& aBase, const Items::Selection& aPick, uint32_t aContainer,
           Coop::GameInput* apInput)
{
    auto* destination = aContainer ? Cast<TESObjectREFR>(TESForm::GetById(aContainer)) : nullptr;
    if (aContainer && (!destination || destination == &aPlayer || destination->IsDeleted() ||
                       destination->IsDisabled() || !destination->GetContainer()))
        return Failure("no such container");
    if (!destination && aPick.stack.item.HasBinding())
        return Failure("cannot discard a bound reference");
    if (destination && apInput)
    {
        // Outside ContainerMenu a direct RemoveItem would miss the host's order.
        const auto handle = destination->GetHandle().handle.iBits;
        if (!handle || handle == *TESObjectREFR::GetNullHandle() || !apInput->CanControl())
            return Failure("container or player unavailable");
        const Coop::HolderMenu menu{aContainer, handle, destination->formType == FormType::Character};
        apInput->holders.Post({menu});
        apInput->holders.Post({menu, Coop::HolderMove{Coop::HolderActions::Store, aPick.stack}});
        apInput->holders.Post({});
        return {{"ok", true}, {"queued", true}};
    }
    const auto& item = aPick.stack.item;
    const GamePtr<TESObjectREFR> held(destination);
    const ItemMenuWatch::Change writing(destination);
    const auto form = aBase.formID;
    auto* list = aPick.list;
    int32_t received{};
    if (destination)
    {
        if (item.quest || !Prepare(*destination) || TESForm::GetById(form) != &aBase)
            return Failure("cannot store this stack");
        received = Items::Count(*destination, aBase, item);
        const bool plain = Native::PlainStack(item);
        if (received < 0 || aPick.stack.count > (plain ? INT32_MAX : INT16_MAX) - received)
            return Failure("unreadable or overflowing destination");
        // Preparing the destination can run scripts. Resolve the player's list again.
        const auto current = Items::Select(aPlayer, aBase, aPick.stack.count, plain);
        if (!current || current->stack != aPick.stack)
            return Failure("selection changed");
        list = current->list;
    }
    auto& inventory = Coop::Runtime::ItemPort();
    const auto before = inventory.CountStack(item);
    if (!before || *before < aPick.stack.count)
        return Failure("stack no longer available");
    const auto reason = destination ? ITEM_REMOVE_REASON::kStoreInContainer : ITEM_REMOVE_REASON::kRemove;
    aPlayer.RemoveItem(&aBase, aPick.stack.count, reason, list, destination);
    if (inventory.CountStack(item) != *before - aPick.stack.count)
        return Failure("the player did not release the requested stack");
    if (destination && (destination->IsDeleted() || TESForm::GetById(form) != &aBase ||
                        Items::Count(*destination, aBase, item) != received + aPick.stack.count))
        return Failure("the destination did not receive the requested stack");
    return {{"ok", true}, {"queued", false}};
}

Json Temper(const PlayerCharacter& aPlayer, TESBoundObject& aBase, const Json& aRequest, Coop::GameInput* apInput)
{
    const auto health = aRequest.value("health", 0.f);
    if ((aBase.formType != FormType::Weapon && aBase.formType != FormType::Armor) || !std::isfinite(health) ||
        health <= 1.f || aRequest.value("count", 1u) != 1)
        return Failure("expected one weapon or armor piece and health above one");
    auto* changes = aPlayer.GetContainerChanges();
    auto pick = Items::Select(aPlayer, aBase, 1, aRequest.value("plain", false));
    if (!pick && !aRequest.contains("plain"))
        pick = Items::Select(aPlayer, aBase, 1, true);
    if (!changes || !pick || pick->stack.item.health >= health)
        return Failure("no matching stack to improve");
    auto improved = pick->stack.item;
    improved.health = health;
    auto& inventory = Coop::Runtime::ItemPort();
    const auto original = inventory.CountStack(pick->stack.item);
    const auto before = inventory.CountStack(improved);
    if (!original || *original < 1 || !before || *before >= INT16_MAX)
        return Failure("cannot verify the original and improved stacks");
    // 16145 splits a single item in place. Signal the same review as a crafting menu close.
    ENGINE_FUNCTION(temper, 16145);
    temper(changes, &aBase, pick->list, health);
    if (apInput && apInput->CanAct())
        apInput->reviewBag = true;
    Native::SignalProgress();
    if (inventory.CountStack(pick->stack.item) != *original - 1 || inventory.CountStack(improved) != *before + 1)
        return Failure("the improved stack was not observed");
    return {{"ok", true}, {"health", health}};
}

Json Change(std::string_view aCommand, const Json& aRequest)
{
    const auto input = Coop::Runtime::ActionInput();
    if (!CanChange(input) || Native::ReadingItems())
        return Failure("player cannot act or an item menu is open");
    if (aCommand == "strip")
        return Strip(aRequest.value("actor", 0x14u));
    auto* player = PlayerCharacter::Get();
    auto* base = Cast<TESBoundObject>(TESForm::GetById(aRequest.value("item", 0u)));
    const auto count = aRequest.value("count", 1u);
    if (!player || !Native::ItemBase(base) || base->IsDeleted() || base->IsStillLoading() || !count || count > INT32_MAX)
        return Failure("expected a carried item type and a positive count");
    if (aCommand == "give_item")
        return Give(aRequest, *base, static_cast<int32_t>(count), input.get());
    if (aCommand == "temper")
        return Temper(*player, *base, aRequest, input.get());
    const auto pick = Items::Select(*player, *base, static_cast<int32_t>(count), aRequest.value("plain", false));
    if (!pick)
        return Failure("no matching unworn stack with that quantity");
    if (aCommand == "drop")
        return Drop(*player, *base, *pick);
    return Store(*player, *base, *pick, aRequest.value("container", 0u), input.get());
}
} // namespace

std::optional<nlohmann::json> ItemFixture(std::string_view aCommand, const Json& aRequest)
{
    const bool inspect = aCommand == "item_count" || aCommand == "item_stacks" || aCommand == "stack_extras" ||
                         aCommand == "container_items";
    const bool change = aCommand == "store" || aCommand == "drop" || aCommand == "give_item" ||
                        aCommand == "temper" || aCommand == "strip";
    if (!inspect && !change && aCommand != "recipe" && aCommand != "skill" && aCommand != "trainings" &&
        aCommand != "knowledge")
        return {};
    if (!ValidFields(aRequest))
        return Failure("invalid item fields or unsigned numbers");
    if (aCommand == "skill")
        return Skill(aRequest);
    if (aCommand == "trainings")
        return Trainings(aRequest);
    if (aCommand == "recipe")
        return Items::Recipe(aRequest.value("form", 0u));
    // Inventory and Crafting can still be open. This reads only the form, never a borrowed stack.
    if (aCommand == "knowledge")
        return Knowledge(aRequest.value("form", 0u));
    if (Native::ReadingMenu())
        return Failure("inventory reader busy");
    return inspect ? Items::Inspect(aCommand, aRequest) : Change(aCommand, aRequest);
}
} // namespace TestHarness
