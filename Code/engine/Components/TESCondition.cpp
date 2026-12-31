#include <Components/TESCondition.h>
#include <Forms/TESGlobal.h>
#include <Functions/Forms.h>
#include <VersionDb.h>

bool TESConditionItem::IsTrue(ConditionCheckParams& aParams) const noexcept
{
    ENGINE_FUNCTION(s_isTrue, 29924);
    return s_isTrue.Get()(this, aParams);
}

float TESConditionItem::Operand() const noexcept
{
    if (!flags.global)
        return comparison.value;
    return comparison.global ? comparison.global->f : 0.f;
}
