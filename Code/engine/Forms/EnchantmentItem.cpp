#include "Forms/EnchantmentItem.h"

#include <BGSCreatedObjectManager.h>
#include <VersionDb.h>
#include <Functions/SaveLoad.h>

EnchantmentItem* EnchantmentItem::Create(const Inventory::EnchantmentData& aData) noexcept
{
    // BGSCreatedObjectManager::AddWeaponEnchantment / AddArmorEnchantment.
    ENGINE_FUNCTION(s_addWeaponEnchantment, 36165);
    ENGINE_FUNCTION(s_addArmorEnchantment, 36166);

    NewEffects effects;
    if (!effects.Set(aData.Effects))
        return nullptr;
    return (aData.IsWeapon ? s_addWeaponEnchantment.Get() : s_addArmorEnchantment.Get())(BGSCreatedObjectManager::Get(), &effects.Array);
}
