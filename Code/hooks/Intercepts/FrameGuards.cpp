#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Functions/Graphics.h>
#include <Intercepts/FrameGuards.h>
#include <NetImmerse/Ni2DBuffer.h>

namespace Hooks
{
namespace
{
FrameGuards s_calls{};

struct SetEmitterPosition : Detour<68007>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSXAudio2GameSound* apSound, const NiPoint3* apPosition)
    {
        if (s_calls.emitter)
            return s_calls.emitter(apSound, apPosition, &Real);
        Real(apSound, apPosition);
    }
};

struct UpdatePhysicsTimes : Detour<77850>
{
    static constexpr bool kRecorded = false;
    static void Hook(float aSeconds, bool aComplex, bool aVats)
    {
        if (s_calls.step)
            s_calls.step();
        Real(aSeconds, aComplex, aVats);
    }
};

struct Draw : Detour<36559>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(Main* apMain, uint32_t aMode, bool aMenu)
    {
        if (s_calls.beforeDraw)
            s_calls.beforeDraw();
        return Real(apMain, aMode, aMenu);
    }
};

struct UpdateReplayDelays : Detour<20122>
{
    static constexpr bool kRecorded = false;
    static void Hook(TESObjectREFR* apReference)
    {
        if (s_calls.idles)
            return s_calls.idles(apReference, &Real);
        Real(apReference);
    }
};

// The last release takes two references of each part (77322), and each has one: the second reads freed memory.
struct ReleaseTexture : Detour<77322>
{
    static void Hook(BSGraphics::Renderer* apRenderer, Ni2DBuffer* apTexture)
    {
        if (InterlockedDecrement(&apTexture->references) != 0)
            return;
        apTexture->references = 1;
        for (auto* part : {apTexture->texture, apTexture->unk08, apTexture->resourceView})
            if (part)
                part->AddRef();
        Real(apRenderer, apTexture);
    }
};

Initializer s_guards([] {
    const HookGate gate(__FILE__);
    Install<SetEmitterPosition>();
    Install<UpdatePhysicsTimes>();
    Install<Draw>();
    Install<UpdateReplayDelays>();
    Install<ReleaseTexture>();
});
} // namespace

void SetFrameGuards(FrameGuards aCallbacks)
{
    s_calls = aCallbacks;
}
} // namespace Hooks
