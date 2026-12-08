#include <Misc/BSString.h>
#include <VersionDb.h>
#include <Functions/Misc.h>

bool BSString::Set(const char* acpText, uint32_t aLength) noexcept
{
    ENGINE_FUNCTION(s_set, 439876);
    return s_set(this, acpText, aLength);
}
