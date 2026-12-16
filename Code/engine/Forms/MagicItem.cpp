#include "Forms/MagicItem.h"
#include <Memory.h>
#include <TES.h>
#include <RTTI.h>
#include <Utils.h>

namespace
{
// Keywords may be on the spell or its effects. Contains can report a match on an empty list.
bool HasMagicKeyword(const MagicItem& aItem, uint32_t aFormId) noexcept
{
    auto* keyword = Cast<BGSKeyword>(TESForm::GetById(aFormId));
    if (!keyword)
        return false;
    const auto contains = [keyword](const BGSKeywordForm& aKeywords) {
        return aKeywords.count > 0 && EngineVirtual(aKeywords).Contains(keyword);
    };
    if (contains(aItem.keyword))
        return true;
    for (const auto* effect : aItem.listOfEffects)
        if (effect && effect->pEffectSetting && contains(effect->pEffectSetting->keywordForm))
            return true;
    return false;
}
} // namespace

bool MagicItem::IsWardSpell() const noexcept
{
    return HasMagicKeyword(*this, 0x1ea69);
}

bool MagicItem::IsInvisibilitySpell() const noexcept
{
    // Readying the Bow of Shadows triggers invisibility. Keyword patches can make
    // that condition look like a cast spell.
    static const uint32_t s_bowOfShadows = [] {
        const Mod* pMod = ModManager::Get()->GetByName("ccbgssse038-bowofshadows.esl");
        const auto* pSpell = pMod ? Cast<MagicItem>(TESForm::GetById(pMod->GetFormId(0x805))) : nullptr;
        return pSpell ? pSpell->formID : 0u;
    }();
    if (formID == s_bowOfShadows)
        return false;

    return HasMagicKeyword(*this, 0x1ea6f);
}

bool MagicItem::IsHealingSpell() const noexcept
{
    return HasMagicKeyword(*this, 0x1ceb0);
}
