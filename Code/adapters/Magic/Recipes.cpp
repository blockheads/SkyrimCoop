#include <BGSCreatedObjectManager.h>
#include <Forms/AlchemyItem.h>
#include <Forms/EnchantmentItem.h>
#include <Functions/SaveLoad.h>
#include <RTTI.h>
#include <adapters/Magic/Recipes.h>

namespace Coop::Native
{
bool ReadSpell(SpellLanding& aEvent, const MagicItem& aSpell, const TESBoundObject* apSource)
{
    if (apSource)
    {
        if (!apSource->IsTemporary())
            aEvent.source = apSource->formID;
        else if (apSource == &aSpell)
            aEvent.sourceIsSpell = true;
        else
            return false;
    }
    if (!aSpell.IsTemporary())
    {
        aEvent.spell = aSpell.formID;
        return aEvent.spell != 0;
    }

    auto& recipe = aEvent.crafted.emplace();
    if (aSpell.formType == FormType::Alchemy)
    {
        const auto& mixture = static_cast<const AlchemyItem&>(aSpell);
        if (mixture.IsFood())
            return false;
        recipe.kind = mixture.IsPoison() ? RecipeKind::Poison : RecipeKind::Potion;
    }
    else if (const auto* enchantment = Cast<EnchantmentItem>(&aSpell))
    {
        const bool weapon = apSource && apSource->formType == FormType::Weapon;
        recipe.kind = weapon || enchantment->eCastingType != MagicSystem::CONSTANT_EFFECT ? RecipeKind::Weapon
                                                                                          : RecipeKind::Armor;
    }
    else
        return false;
    if (!ReadEffects(aSpell, recipe.effects))
        return false;
    // StackEffect has no condition program. Never turn a conditional entry into an unconditional one.
    for (const auto* entry : aSpell.listOfEffects)
        if (entry->Condition.pHead)
            return false;
    return true;
}

LandingSpell::LandingSpell(const SpellLanding& aEvent)
{
    if (!aEvent.crafted)
    {
        m_spell = Cast<MagicItem>(TESForm::GetById(aEvent.spell));
        return;
    }
    const auto& recipe = *aEvent.crafted;
    if (recipe.kind == RecipeKind::Potion || recipe.kind == RecipeKind::Poison)
    {
        StackKey item{kBrewed};
        item.mixture = Mixture{recipe.kind == RecipeKind::Poison, recipe.effects};
        m_brew.emplace(item);
        m_spell = static_cast<AlchemyItem*>(m_brew->Get());
        return;
    }
    StackKey item;
    item.weapon = m_weapon = recipe.kind == RecipeKind::Weapon;
    item.effects = recipe.effects;
    m_enchantment = Enchantment(item);
    m_spell = m_enchantment;
}

void LandingSpell::Applied(std::set<uint32_t>& aHeld)
{
    // 34049 retains temporary alchemy independently. An active enchantment
    // borrows its entries even after departure. Keep one reference in the
    // created object manager for the loaded game, releasing repeat acquisitions.
    if (m_enchantment && aHeld.insert(m_enchantment->formID).second)
        m_enchantment = nullptr;
}

LandingSpell::~LandingSpell()
{
    if (m_enchantment)
    {
        ENGINE_FUNCTION(release, 36169);
        release(BGSCreatedObjectManager::Get(), m_enchantment, m_weapon);
    }
}
} // namespace Coop::Native
