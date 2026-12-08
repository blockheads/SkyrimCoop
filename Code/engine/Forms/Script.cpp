#include <Forms/Script.h>
#include <VersionDb.h>
#include <Functions/Forms.h>

namespace
{
// Script::LookupFunction (21963): returns SCRIPT_FUNCTION* entry for opcodes >= 0x100.
ENGINE_FUNCTION(s_lookupFunction, 21963);
} // namespace

ScriptFunction* Script::LookupFunction(uint32_t aOpcode) noexcept
{
    return s_lookupFunction.Get()(aOpcode);
}
