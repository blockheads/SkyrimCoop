#pragma once

#include <Components/TESCondition.h>

struct EffectSetting;

struct EffectItemData
{
    float fMagnitude;
    int32_t iArea;
    int32_t iDuration;
};

struct EffectItem
{
    [[nodiscard]] bool IsSummonEffect() const noexcept;
    [[nodiscard]] bool IsSlowEffect() const noexcept;
    [[nodiscard]] bool IsNightVisionEffect() const noexcept;

    EffectItemData data{};
    uint32_t padC{};
    EffectSetting* pEffectSetting{};
    float fRawCost{};
    TESCondition Condition{};
};
