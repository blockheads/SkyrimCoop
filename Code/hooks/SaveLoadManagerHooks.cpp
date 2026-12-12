#include <SaveLoadManager.h>

#include <ReferenceStates.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/SaveLoad.h>

namespace
{
// PrepareForLoad (35779), called only by Thread::LoadGame_HookTarget (35600): every load (menu, quickload, Continue,
// the party's) forgets the states remembered from the save before it.
struct PrepareForLoad : Hooks::Detour<35779>
{
    static uint64_t Hook(BGSSaveLoadManager* apManager, uint32_t aRequest)
    {
        ReferenceStates::ForgetDeferred();
        return Real(apManager, aRequest);
    }
};

Hooks::Initializer s_loadHook([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<PrepareForLoad>();
});
} // namespace
