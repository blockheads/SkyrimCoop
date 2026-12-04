#include <Effects/ActiveEffect.h>

#include <Forms/EffectSetting.h>
#include <Magic/EffectItem.h>

void ActiveEffect::Dispel(bool aForce) noexcept
{
    POINTER_SKYRIMSE(void(ActiveEffect*, bool), s_dispel, 34061);
    s_dispel(this, aForce);
}

uint32_t ActiveEffect::EffectFormId() const noexcept
{
    const auto* pItem = static_cast<const EffectItem*>(pEffect);
    return pItem && pItem->pEffectSetting ? pItem->pEffectSetting->formID : 0;
}
