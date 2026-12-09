#include <Misc/BSScript.h>
#include <Misc/NativeFunction.h>

#include <Memory.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <Bridges/PapyrusService.h>
#include <HookSwitch.h>
#include <Functions/Misc.h>


namespace
{
struct RegisterPapyrusFunction : Hooks::Detour<104788>
{
    static void Hook(BSScript::IVirtualMachine* apThis, NativeFunction* apFunction)
    {
        // At once: hooks such as HookActivate look natives up (PAPYRUS_FUNCTION) before our first update, caching for good.
        PapyrusNatives::Add(apFunction->typeName.AsAscii(), apFunction->functionName.AsAscii(), apFunction->functionAddress);

        Real(apThis, apFunction);
    }
};

Hooks::Initializer s_vmHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<RegisterPapyrusFunction>();
    });
} // namespace
