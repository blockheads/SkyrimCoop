#include <Forms/EnchantmentItem.h>
#include <Forms/IngredientItem.h>
#include <Functions/Forms.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Saves/Knowledge.h>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kIngredientUse = 1u << 31;
constexpr uint16_t kEffects = 0xf;

template <class T> T* Lookup(uint32_t aId)
{
    auto* form = aId && aId < 0xff000000 ? TESForm::GetById(aId) : nullptr;
    return form ? Cast<T>(form) : nullptr;
}

bool SetKnown(std::span<const uint32_t> aIds, bool aKnown)
{
    // TESForm::SetPlayerKnows records the change without a learned popup.
    ENGINE_FUNCTION(setKnown, 14639);
    for (const auto id : aIds)
    {
        auto* enchantment = Lookup<EnchantmentItem>(id);
        if (!enchantment)
            return false;
        setKnown(enchantment, aKnown);
        if (((enchantment->formFlags & kPlayerKnows) != 0) != aKnown)
            return false;
    }
    return true;
}
} // namespace

bool ReadKnowledge(CharacterSheet& aSheet)
{
    const auto* data = ModManager::Get();
    if (!data)
        return false;
    aSheet.ingredients.clear();
    aSheet.enchantments.clear();
    for (const auto* ingredient : data->ingredients)
    {
        if (!ingredient || !ingredient->formID || ingredient->IsTemporary())
            continue;
        const auto effects = static_cast<uint16_t>(ingredient->knownEffectFlags & kEffects);
        if (effects || ingredient->playerUses)
            aSheet.ingredients[ingredient->formID] = {effects, ingredient->playerUses};
    }
    for (const auto* enchantment : data->enchantments)
        if (enchantment && enchantment->formID && !enchantment->IsTemporary() &&
            (enchantment->formFlags & kPlayerKnows))
            aSheet.enchantments.push_back(enchantment->formID);
    return true;
}

bool HasKnowledgeForms(const CharacterSheet& aSheet)
{
    if (!ModManager::Get())
        return false;
    for (const auto& [id, known] : aSheet.ingredients)
        if (!Lookup<IngredientItem>(id))
            return false;
    for (const auto id : aSheet.enchantments)
        if (!Lookup<EnchantmentItem>(id))
            return false;
    return true;
}

bool ApplyKnowledge(const std::map<uint32_t, IngredientKnowledge>& aIngredients, std::span<const uint32_t> aForget,
                    std::span<const uint32_t> aLearn)
{
    for (const auto& [id, known] : aIngredients)
    {
        auto* ingredient = Lookup<IngredientItem>(id);
        if (!ingredient || known.effects > kEffects)
            return false;
        ingredient->knownEffectFlags =
            static_cast<uint16_t>((ingredient->knownEffectFlags & ~kEffects) | known.effects);
        ingredient->playerUses = known.uses;
        ingredient->MarkChanged(kIngredientUse);
    }
    return SetKnown(aForget, false) && SetKnown(aLearn, true);
}
} // namespace Coop::Native
