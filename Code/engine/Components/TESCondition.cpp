#include <Components/TESCondition.h>
#include <VersionDb.h>
#include <Functions/Forms.h>

bool TESConditionItem::IsTrue(ConditionCheckParams& aParams) const noexcept
{
    ENGINE_FUNCTION(s_isTrue, 29924);
    return s_isTrue.Get()(this, aParams);
}
