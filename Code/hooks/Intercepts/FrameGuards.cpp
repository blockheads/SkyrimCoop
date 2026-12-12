#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/FrameGuards.h>

namespace Hooks
{
namespace
{
FrameGuards s_calls{};

struct SetEmitterPosition : Detour<68007>
{
    static void Hook(BSXAudio2GameSound* apSound, const NiPoint3* apPosition)
    {
        s_calls.emitter(apSound, apPosition, &Real);
    }
};

struct UpdatePhysicsTimes : Detour<77850>
{
    static void Hook(float aSeconds, bool aComplex)
    {
        s_calls.step(aSeconds, aComplex, &Real);
    }
};

struct SetPortalGraph : Detour<106385>
{
    static void Hook(ShadowSceneNode* apScene, void* apGraph)
    {
        s_calls.graph(apScene, apGraph, &Real);
    }
};

Initializer s_guards([] {
    const HookGate gate(__FILE__);
    Install<SetEmitterPosition>();
    Install<UpdatePhysicsTimes>();
    Install<SetPortalGraph>();
});
} // namespace

void SetFrameGuards(FrameGuards aCallbacks)
{
    s_calls = aCallbacks;
}
} // namespace Hooks
