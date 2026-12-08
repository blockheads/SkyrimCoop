#pragma once

#include "Forms/MagicItem.h"

#include <Magic/MagicSystem.h>
#include "Forms/BGSListForm.h"

struct EnchantmentItem : MagicItem
{

    int32_t iCostOverride;
    int32_t iFlags;
    MagicSystem::CastingType eCastingType;
    int32_t iChargeOverride;
    MagicSystem::Delivery eDelivery;
    MagicSystem::SpellType eSpellType;
    float fChargeTime;
    EnchantmentItem* pBaseEnchantment;
    BGSListForm* pWornRestrictions;
};

static_assert(sizeof(EnchantmentItem) == 0xC0);
