#include <Interface/GFxArray.h>

#include <VersionDb.h>
#include <Functions/Interface.h>

namespace GFxArray
{
void Release(GFxValue& aValue) noexcept
{
    ENGINE_FUNCTION(s_release, 82270);
    if (aValue.type & GFxValue::kManaged)
        s_release(aValue.objectInterface, &aValue, aValue.value.object);
    aValue = {};
}
} // namespace GFxArray
