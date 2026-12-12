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
    if (!(aScale > 0) || apEffect->actorValueIndex != ActorValueInfo::kHealth || !(apEffect->applied > 0))
        return;
    const auto view = Read();
    if (!view || !m_canAct() || !view->actors->copies.contains(apEffect->hCaster))
        return;
    auto* player = PlayerCharacter::Get();
    auto* magic = apEffect->pSpell;
    if (!player || apEffect->pTarget != &player->magicTarget || !magic || magic->formType != FormType::Spell ||
        magic->IsTemporary() || magic->iHostileCount)
        return;
    const Reference caster(apEffect->hCaster);
    const auto* from = view->actors->Find(caster.Get());
    const auto* to = view->actors->Find(player);
    if (!from || from->side != CombatSide::OtherPlayer || !to)
        return;
    auto* spell = static_cast<SpellItem*>(magic);
    const float scale = spell->eCastingType == MagicSystem::CONCENTRATION ? aScale * aSeconds : aScale;
    for (uint32_t i = 0; i < spell->listOfEffects.length && i <= UINT16_MAX; ++i)
    {
        const auto* item = spell->listOfEffects[i];
        if (item && item == apEffect->pEffect && item->pEffectSetting)
        {
            view->input->Post(HealUse{from->life, to->life, spell->formID, item->pEffectSetting->formID,
                                      static_cast<uint16_t>(i), scale});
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
    if (!player || player->IsDead() || !form || form->IsDeleted() || form->formType != FormType::Spell)
        return;
    auto* spell = static_cast<SpellItem*>(form);
    if (spell->iHostileCount || aUse.entry >= spell->listOfEffects.length || !spell->IsHealingSpell())
        return;
    auto* item = spell->listOfEffects[aUse.entry];
    if (!item || !item->pEffectSetting || item->pEffectSetting->formID != aUse.effect)
        return;
    SpellSkillUsage use{item};
    ENGINE_FUNCTION(read, 11495);
    if (!read(spell, use) || !use.byEffect || use.skill != ActorValueInfo::kRestoration)
        return;
    const float amount = use.amount * aUse.scale;
    if (amount > 0 && std::isfinite(amount))
    {
        ENGINE_FUNCTION(advance, 40488);
        advance(player, use.skill, amount, spell, 0);
    }
}
} // namespace Coop::Native
