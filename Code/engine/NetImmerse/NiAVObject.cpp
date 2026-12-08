#include <NetImmerse/NiAVObject.h>
#include <NetImmerse/NiUpdateData.h>
#include <VersionDb.h>
#include <Functions/Graphics.h>

void NiAVObject::Update(uint32_t aFlags) noexcept
{
    ENGINE_FUNCTION(s_update, 70251);
    NiUpdateData data{.flags = aFlags};
    s_update.Get()(this, &data);
}

bool NiAVObject::SetMotionType(uint32_t aMotionType, bool aRecurse, bool aForce, bool aAllowActivate) noexcept
{
    ENGINE_FUNCTION(s_setMotionType, 77866);
    return s_setMotionType.Get()(this, aMotionType, aRecurse, aForce, aAllowActivate);
}
