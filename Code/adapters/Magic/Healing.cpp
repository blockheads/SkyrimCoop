#include <Effects/ValueModifierEffect.h>
#include <Forms/SpellItem.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Magic/Spells.h>
#include <cmath>

namespace Coop::Native
{
// 34100 already checked the effect, the caster and the spell's usage data. Its next
// advance goes to the copy's empty Actor slot. Return only the observed share.
void Spells::Skill(ValueModifierEffect* apEffect, float aSeconds, float aScale) const
{
    const auto view = Read();
    if (!view || !m_canAct() || !view->actors->copies.contains(apEffect->hCaster))
        return;
    auto* player = PlayerCharacter::Get();
    auto* magic = apEffect->pSpell;
    if (!player || !magic || magic->formType != FormType::Spell)
        return;
    const Reference caster(apEffect->hCaster);
    const auto* from = view->actors->Find(caster.Get());
    const auto* to = view->actors->Find(player);
    if (!from || !to)
        return;
    auto* spell = static_cast<SpellItem*>(magic);
    HealFacts facts;
    facts.applied = apEffect->applied;
    facts.scale = aScale;
    facts.seconds = aSeconds;
    facts.health = apEffect->actorValueIndex == ActorValueInfo::kHealth;
    facts.here = apEffect->pTarget == &player->magicTarget;
    facts.hostile = spell->iHostileCount != 0;
    facts.concentration = spell->eCastingType == MagicSystem::CONCENTRATION;
    facts.shared = !spell->IsTemporary();
    facts.caster = Side(*view, caster.Get());
    const auto share = MagicCallbacks::HealShare(facts);
    if (!share)
        return;
    for (uint32_t i = 0; i < spell->listOfEffects.length && i <= UINT16_MAX; ++i)
    {
        const auto* item = spell->listOfEffects[i];
        if (item && item == apEffect->pEffect && item->pEffectSetting)
        {
            view->input->Post(HealUse{from->life, to->life, spell->formID, item->pEffectSetting->formID,
                                      static_cast<uint16_t>(i), *share});
            return;
        }
    }
}

void Spells::Practice(const HealUse& aUse)
{
    if (!m_canAct() || !Read())
        return;
    auto* player = PlayerCharacter::Get();
    auto* form = TESForm::GetById(aUse.spell);
    if (!player || !form || form->IsDeleted() || form->formType != FormType::Spell)
        return;
    auto* spell = static_cast<SpellItem*>(form);
    if (aUse.entry >= spell->listOfEffects.length)
        return;
    auto* item = spell->listOfEffects[aUse.entry];
    if (!item || !item->pEffectSetting || item->pEffectSetting->formID != aUse.effect)
        return;
    SpellSkillUsage use{item};
    ENGINE_FUNCTION(read, 11495);
    if (!read(spell, use))
        return;
    const auto amount = MagicCallbacks::PracticeAward({!player->IsDead(), spell->iHostileCount != 0,
                                                       spell->IsHealingSpell(), use.byEffect,
                                                       use.skill == ActorValueInfo::kRestoration, use.amount,
                                                       aUse.scale});
    if (amount)
    {
        ENGINE_FUNCTION(advance, 40488);
        advance(player, use.skill, *amount, spell, 0);
    }
}
} // namespace Coop::Native
