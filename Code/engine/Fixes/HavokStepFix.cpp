#include <TES.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <physics/HavokStep.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

// Engine bug fix: Havok steps by fMaxTime (1/60) whatever the frame rate; above 60 fps a step longer than the
// frame wakes resting clutter, which creeps. Each frame's step is the frame, as HIGGS and HavokFix do
// (S4, docs/re/systems/physics.md, "Havok's step").

namespace
{
constexpr float cLongestStep = 1.f / 60.f; // the step Skyrim's physics is tuned to

float& SettingFloat(Setting& aSetting) noexcept
{
    return *reinterpret_cast<float*>(&aSetting.data);
}

// UpdateTimeManager's call (77850): sets this frame's step from fMaxTime(Complex) and the time to simulate.
struct UpdatePhysicsTimes : Hooks::Detour<77850>
{
    static void Hook(float aSeconds, bool aComplex, bool aVats)
    {
        POINTER_SKYRIMSE(Setting, s_maxTime, 389102);        // fMaxTime:HAVOK
        POINTER_SKYRIMSE(Setting, s_maxTimeComplex, 389144); // fMaxTimeComplex:HAVOK
        POINTER_SKYRIMSE(Setting, s_maxSteps, 389138);       // uMaxNumPhysicsStepsPerUpdate:HAVOK
        static const float s_complexRatio = SettingFloat(*s_maxTimeComplex.Get()) / SettingFloat(*s_maxTime.Get());

        if (aSeconds > 0.f)
        {
            const auto cMaxSteps = static_cast<uint32_t>(s_maxSteps.Get()->data);
            const float cStep = Physics::HavokStep(aSeconds, cLongestStep, cMaxSteps);
            SettingFloat(*s_maxTime.Get()) = cStep;
            SettingFloat(*s_maxTimeComplex.Get()) = cStep * s_complexRatio;
        }
        Real(aSeconds, aComplex, aVats);
    }
};

Hooks::Initializer s_havokStepHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<UpdatePhysicsTimes>(); // bhkWorld's per-frame physics times
});
} // namespace
