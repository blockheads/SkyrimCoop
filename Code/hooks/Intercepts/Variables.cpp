#include <Forms/TESGlobal.h>
#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Variables.h>

namespace Hooks
{
namespace
{
VariableCallbacks s_variables{};

struct SetValue : Detour<55923>
{
    static void Hook(void* apVm, uint32_t aStack, TESGlobal* apGlobal, float aValue)
    {
        const float before = apGlobal ? apGlobal->f : 0.f;
        Real(apVm, aStack, apGlobal, aValue);
        if (s_variables.wrote)
            s_variables.wrote(apGlobal, before);
    }
};

struct PerkPoints : Detour<52538>
{
    static void Hook(StatsMenu* apMenu, int32_t aDelta)
    {
        if (s_variables.points)
            return s_variables.points(apMenu, aDelta, &Real);
        Real(apMenu, aDelta);
    }
};

struct Operation : Detour<23329>
{
    static bool Hook(void* apContext, Script* apScript, uint32_t aOpcode, TESObjectREFR* apTarget, uint32_t* apLength,
                     uint32_t aOffset, uint32_t* apDepth, uint32_t aLine, bool aSkip, bool aScan)
    {
        if (s_variables.operation)
            return s_variables.operation(apContext, apScript, aOpcode, apTarget, apLength, aOffset, apDepth, aLine,
                                         aSkip, aScan, &Real);
        return Real(apContext, apScript, aOpcode, apTarget, apLength, aOffset, apDepth, aLine, aSkip, aScan);
    }
};

Initializer s_hook([] {
    Install<SetValue>();
    Install<Operation>();
    Install<PerkPoints>();
});
} // namespace

void SetVariableCallbacks(VariableCallbacks aCallbacks)
{
    s_variables = aCallbacks;
}
} // namespace Hooks
