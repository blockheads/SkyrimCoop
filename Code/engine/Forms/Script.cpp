#include <Forms/Script.h>
#include <VersionDb.h>

namespace
{
using TLookupFunction = ScriptFunction*(uint32_t);
// Script::LookupFunction (21963): returns SCRIPT_FUNCTION* entry for opcodes >= 0x100.
POINTER_SKYRIMSE(TLookupFunction, s_lookupFunction, 21963);
} // namespace

ScriptFunction* Script::LookupFunction(uint32_t aOpcode) noexcept
{
    return s_lookupFunction.Get()(aOpcode);
}
