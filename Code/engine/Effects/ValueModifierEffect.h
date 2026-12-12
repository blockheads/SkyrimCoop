#pragma once

#include <Effects/ActiveEffect.h>
#include <Forms/ActorValueInfo.h>
#include <RTTI.h>

struct Actor;

struct ValueModifierEffect : public ActiveEffect
{
    ~ValueModifierEffect() override = default;
    virtual void sub_19();
    virtual void sub_1A();
    virtual void sub_1B();
    virtual void sub_1C();
    virtual void sub_1D();
    virtual void sub_1E();
    virtual void sub_1F();
    virtual void ApplyActorEffect(Actor* actor, float effectValue, unsigned int unk1);

    uint32_t actorValueIndex{};
    float applied{}; // 35086 stores the final value less the starting value. 35088 uses its magnitude.
};
static_assert(sizeof(ValueModifierEffect) == 0x98);
static_assert(offsetof(ValueModifierEffect, applied) == 0x94);

// ValueModifierEffect 35086's value is a heal on health.
[[nodiscard]] inline bool HealsHealth(ActiveEffect* apEffect, float aValue) noexcept
{
    const auto* pEffect = Cast<ValueModifierEffect>(apEffect);
    return pEffect && pEffect->actorValueIndex == ActorValueInfo::kHealth && aValue > 0.0f;
}
