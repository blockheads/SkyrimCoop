#include <Actor.h>
#include <Components/TESContainer.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/AlchemyItem.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESFaction.h>
#include <RTTI.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/ItemStacks.h>
#include <TestHarness/Play/RecipeId.h>
#include <Values/Identity.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <algorithm>
#include <array>
#include <bit>
#include <inventory/StackTypes.h>
#include <map>
#include <utility>
#include <vector>

namespace TestHarness::Items
{
namespace
{
namespace Native = Coop::Native;

struct Row
{
    Coop::StackCounts held;
    GameList<ExtraDataList>* lists{};
};

// Observations must not roll untouched containers or allocate their changes (16039).
std::map<TESForm*, Row> Contents(const TESObjectREFR& aHolder, TESForm* apOnly = nullptr)
{
    const auto include = [apOnly](TESForm* apForm) {
        return apOnly ? apForm == apOnly : Native::ItemBase(apForm) || (apForm && apForm->formType == FormType::Light);
    };
    std::map<TESForm*, Row> rows;
    if (const auto* base = aHolder.GetContainer())
        for (uint32_t i = 0; i < base->count; ++i)
            if (const auto* entry = base->entries[i]; entry && include(entry->form))
                rows[entry->form].held.base += entry->count;
    const auto* changes = aHolder.FindContainerChanges();
    if (!changes || !changes->entries)
        return rows;
    for (const auto* entry : *changes->entries)
    {
        if (!entry || !include(entry->form))
            continue;
        auto& row = rows[entry->form];
        row.held.delta = entry->count;
        row.lists = entry->dataList;
        if (row.lists)
            for (const auto* list : *row.lists)
                if (list && list->Contains(ExtraDataType::LeveledItem))
                    row.held.rolled = true;
    }
    return rows;
}

Json Extras(const Row& aRow)
{
    Json stacks = Json::array();
    if (aRow.lists)
        for (const auto* list : *aRow.lists)
        {
            if (!list)
                continue;
            const BSReadLockGuard guard(list->lock);
            const auto* count = static_cast<const ExtraCount*>(list->GetByTypeUnlocked(ExtraDataType::Count));
            Json types = Json::array();
            for (const auto* extra = list->data; extra; extra = extra->next)
                types.push_back(static_cast<uint32_t>(extra->GetType()));
            // The original count is ExtraDataList::GetCount(), the number of nodes.
            stacks.push_back({{"count", types.size()}, {"quantity", count ? count->count : 1}, {"types", std::move(types)}});
        }
    return {{"ok", true}, {"stacks", std::move(stacks)}};
}

// The production key normalizes party names and identifies created forms by effects.
// Diagnostics need the actual name and form numbers on this game.
Json Describe(uint32_t aBase, const Coop::Quantity& aStack, const ExtraDataList* apList)
{
    const auto& item = aStack.item;
    auto name = item.name;
    auto enchantment = static_cast<uint32_t>(item.enchantment);
    auto poison = static_cast<uint32_t>(item.poison);
    if (apList)
    {
        const BSReadLockGuard guard(apList->lock);
        const auto* text = static_cast<const ExtraTextDisplayData*>(apList->GetByTypeUnlocked(ExtraDataType::TextDisplayData));
        if (text && text->iOwnerInstance == ExtraTextDisplayData::kCustomName && text->DisplayName.data)
        {
            const std::string_view raw(text->DisplayName.data);
            name = raw.substr(0, text->usCustomNameLength ? text->usCustomNameLength : raw.size());
        }
        const auto* effect = static_cast<const ExtraEnchantment*>(apList->GetByTypeUnlocked(ExtraDataType::Enchantment));
        if (effect && effect->pEnchantment)
            enchantment = effect->pEnchantment->formID;
        const auto* coating = static_cast<const ExtraPoison*>(apList->GetByTypeUnlocked(ExtraDataType::Poison));
        if (coating && coating->pPoison)
            poison = coating->pPoison->formID;
    }
    return {{"item", aBase}, {"count", aStack.count}, {"worn", item.worn}, {"worn_left", item.wornLeft},
            {"health", item.health}, {"enchantment", enchantment}, {"enchant_charge", item.enchantCharge},
            {"charge", item.charge.value_or(0.f)}, {"poison", poison}, {"poison_count", item.poisonCount},
            {"soul", item.soul}, {"name", name}, {"owner", static_cast<uint32_t>(item.owner)}};
}

// A rolled list can survive at zero. Never offer a stale list or count it again as loose.
bool Visit(const TESForm& aBase, Row aRow, const auto& aRead)
{
    auto remaining = aRow.held.Total();
    if (aRow.lists)
        for (auto* list : *aRow.lists)
        {
            if (!list || !remaining)
                continue;
            auto stack = Native::Stack(aBase, list);
            if (!stack)
            {
                const auto* count = static_cast<const ExtraCount*>(list->GetByType(ExtraDataType::Count));
                if (count && count->count <= 0)
                    continue;
                return false;
            }
            const auto share = Coop::CountList(remaining, stack->count, &stack->item);
            if (!share.count)
                return false;
            remaining = share.remaining;
            stack->count = share.count;
            aRead(*stack, list);
        }
    if (const auto count = remaining)
    {
        auto stack = Native::Stack(aBase, nullptr);
        if (!stack)
            return false;
        stack->count = count;
        aRead(*stack, nullptr);
    }
    return true;
}

} // namespace

Json Recipe(uint32_t aForm)
{
    const auto* base = TESForm::GetById(aForm);
    const auto stack = base && !base->IsDeleted() && base->IsTemporary() ? Native::Stack(*base, nullptr) : std::nullopt;
    if (!stack || !stack->item.mixture)
        return Failure("not a player-made potion or poison");
    const auto& recipe = *stack->item.mixture;
    Json effects = Json::array();
    for (const auto& effect : recipe.effects)
        effects.push_back({{"effect", static_cast<uint32_t>(effect.effect)}, {"magnitude", effect.magnitude},
                           {"duration", effect.duration}});
    return {{"ok", true}, {"id", RecipeId(recipe)}, {"poison", recipe.poison}, {"effects", std::move(effects)}};
}

Json Inspect(std::string_view aCommand, const Json& aRequest)
{
    auto* object = Cast<TESObjectREFR>(TESForm::GetById(aRequest.value("object", 0x14u)));
    if (!object || object->IsDeleted())
        return Failure("no such object");
    Json stacks = Json::array();
    if (!object->GetContainer())
    {
        if (aCommand != "item_stacks" || !Native::ItemBase(object->baseForm))
            return Failure("no such inventory");
        const auto stack = Native::Stack(*object->baseForm, &object->extraData);
        if (!stack)
            return Failure("cannot read loose item");
        stacks.push_back(Describe(object->baseForm->formID, *stack, &object->extraData));
    }
    else if (aCommand == "item_count" || aCommand == "stack_extras")
    {
        auto* item = Cast<TESBoundObject>(TESForm::GetById(aRequest.value("item", aRequest.value("form", 0u))));
        if (!item)
            return Failure("no such item");
        const auto row = Contents(*object, item)[item];
        if (aCommand == "stack_extras")
            return Extras(row);
        Json result{{"ok", true}, {"count", row.held.Total()}};
        if (aRequest.value("vendor", false))
        {
            // Read the holders behind the open menu. Never refill its list or restock a chest to observe a sale.
            const auto* actor = Cast<Actor>(object);
            const auto* faction = actor ? actor->currentVendorFaction : nullptr;
            if (!faction)
                return Failure("vendor faction unavailable");
            const auto* chest = faction->merchantContainer;
            auto* gold = TESForm::GetById(static_cast<uint32_t>(Coop::kGold));
            if (!gold || (chest && (chest->IsDeleted() || !chest->GetContainer())))
                return Failure("vendor inventory unavailable");
            result["chest"] = chest ? chest->formID : 0;
            result["stored"] = chest ? Contents(*chest, item)[item].held.Total() : 0;
            result["gold"] = Contents(*object, gold)[gold].held.Total();
            result["stored_gold"] = chest ? Contents(*chest, gold)[gold].held.Total() : 0;
        }
        return result;
    }
    else if (aCommand == "container_items")
    {
        Json items = Json::array();
        for (const auto& [base, row] : Contents(*object))
            items.push_back({{"item", base->formID}, {"count", row.held.Total()}});
        return {{"ok", true}, {"items", std::move(items)}};
    }
    else
        for (const auto& [base, row] : Contents(*object))
        {
            const auto append = [&](const Coop::Quantity& aStack, const ExtraDataList* apList) {
                if (apList || object->formType == FormType::Character)
                    stacks.push_back(Describe(base->formID, aStack, apList));
            };
            if (!Visit(*base, row, append))
                return Failure("cannot read held stack");
        }
    return {{"ok", true}, {"stacks", std::move(stacks)}};
}

std::optional<Selection> Select(const TESObjectREFR& aPlayer, TESBoundObject& aBase, int32_t aCount, bool aPlain)
{
    std::optional<Selection> result;
    const auto choose = [&](const Coop::Quantity& aStack, ExtraDataList* apList) {
        if (result || aStack.count < aCount || aStack.item.worn || aStack.item.wornLeft || aStack.item.cannotWear ||
            Native::PlainStack(aStack.item) != aPlain || (aStack.item.HasBinding() && aCount != aStack.count))
            return;
        result = Selection{{aStack.item, aCount}, apList};
    };
    if (!Visit(aBase, Contents(aPlayer, &aBase)[&aBase], choose))
        return {};
    return result;
}

int32_t Count(const TESObjectREFR& aHolder, TESBoundObject& aBase, const Coop::StackKey& aKey)
{
    int32_t count{};
    const auto add = [&](const Coop::Quantity& aStack, ExtraDataList*) {
        if (aStack.item == aKey)
            count += aStack.count;
    };
    return Visit(aBase, Contents(aHolder, &aBase)[&aBase], add) ? count : -1;
}
} // namespace TestHarness::Items
