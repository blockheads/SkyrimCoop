#include <physics/ScriptMotion.h>

#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <TESObjectREFR.h>
#include <HookSwitch.h>
#include <Functions/Papyrus.h>

ScriptMotion::Store& ScriptMotion::Get() noexcept
{
    static Store s_store;
    return s_store;
}

#include <Misc/SetMotionTypeFunctor.h>

namespace
{
// SetMotionTypeFunctor::Run (56332): the script's motion type, remembered for the host's world row.
struct Run : Hooks::Detour<56332>
{
    static void* Hook(SetMotionTypeFunctor* apThis, void* apResult)
    {
        // Only a call that changes it: with no 3D, 56332 reports the error and changes nothing.
        if (TESObjectREFR* pObject = TESObjectREFR::GetByHandle(apThis->reference); pObject && pObject->GetNiNode())
            ScriptMotion::Get().Remember(pObject->formID, ScriptMotion::Pack(apThis->motionType, apThis->allowActivate));
        return Real(apThis, apResult);
    }
};

Hooks::Initializer s_setMotionTypeHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<Run>();
});
} // namespace
