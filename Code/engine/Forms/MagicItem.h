#pragma once

#include <Forms/TESBoundObject.h>
#include <Forms/EffectSetting.h>
#include <Forms/BGSKeyword.h>
#include <Magic/EffectItem.h>
#include <Components/BGSKeywordForm.h>
#include <Components/TESFullName.h>
#include <Primitives.h>

#include <optional>
#include <vector>

struct MagicItem : TESBoundObject
{
    [[nodiscard]] bool IsWardSpell() const noexcept;
    [[nodiscard]] bool IsInvisibilitySpell() const noexcept;
    [[nodiscard]] bool IsHealingSpell() const noexcept;
    [[nodiscard]] bool IsBuffSpell() const noexcept;
    bool IsBoundWeaponSpell() noexcept;

    EffectItem* GetEffect(const uint32_t aEffectId) noexcept;

    TESFullName fullName;
    BGSKeywordForm keyword;
    GameArray<EffectItem*> listOfEffects;
    int32_t iHostileCount;
    EffectSetting* pAVEffectSetting;
    uint32_t uiPreloadCount;
    void* pPreloadItem;
};

static_assert(sizeof(MagicItem) == 0x90);
