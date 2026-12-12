#include <DirectCall.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Sides.h>
#include <Intercepts/HeadTracking.h>
#include <RuntimeVersion.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
TrackingCallbacks s_calls{};
Engine::SignatureOf<37758>* s_detection{};
Engine::SignatureOf<12331>* s_select{};
Engine::SignatureOf<38012>* s_ambient{};
Engine::SignatureOf<37851>* s_path{};
Engine::SignatureOf<39856>* s_controller{};

struct ProcessTracking : Hooks::Detour<38009>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor, float aDelta, NiAVObject* apObject)
    {
        if (s_calls.process)
            return s_calls.process(apActor, aDelta, apObject, &Real);
        Real(apActor, aDelta, apObject);
    }
};

CrimeEngine::DetectionState* Detection(Actor* apActor, Actor* apTarget, uint32_t aPriority)
{
    if (s_calls.ask && !s_calls.ask(apActor))
        return nullptr;
    return s_detection(apActor, apTarget, aPriority);
}

bool Select(uint32_t& aHandle, TESObjectREFR*& apTarget)
{
    const bool found = s_select(aHandle, apTarget);
    if (s_calls.selected)
        s_calls.selected(found ? aHandle : 0);
    return found;
}

void Ambient(Actor* apActor, TESObjectREFR*& apTarget)
{
    if (s_calls.ambient)
        return s_calls.ambient(apActor, apTarget, s_ambient);
    s_ambient(apActor, apTarget);
}

bool Path(Actor* apActor, float aX, float aY, float aZ, NiPoint3* apPoint)
{
    return (s_calls.path && s_calls.path(apActor, apPoint)) || s_path(apActor, aX, aY, aZ, apPoint);
}

bhkCharacterController* Controller(AIProcess* apProcess)
{
    if (s_calls.controller && !s_calls.controller(apProcess))
        return nullptr;
    return s_controller(apProcess);
}

template <uint32_t Id>
void Redirect(uint8_t* apFrom, ptrdiff_t aOffset, Engine::Function<Id> aTarget, Engine::SignatureOf<Id>*& aOriginal,
              Engine::SignatureOf<Id>* apHook)
{
    if (const auto* site = DirectCall::Match(apFrom, aOffset, reinterpret_cast<uintptr_t>(aTarget.Get())))
        SwapCall(site, aOriginal, apHook);
    else
        spdlog::warn("Head tracking call to {} changed. Keeping the existing call.", Id);
}

Initializer s_tracking([] {
    const HookGate gate(__FILE__);
    if (PatchesSuppressed() || !SkyrimRuntime::DetectionSites)
        return;
    const VersionDbPtr<uint8_t> process(38009);
    const VersionDbPtr<uint8_t> target(37919);
    ENGINE_FUNCTION(detection, 37758);
    ENGINE_FUNCTION(select, 12331);
    ENGINE_FUNCTION(ambient, 38012);
    ENGINE_FUNCTION(path, 37851);
    ENGINE_FUNCTION(controller, 39856);
    Redirect(process.Get(), SkyrimRuntime::HeadDetection, detection, s_detection, &Detection);
    Redirect(process.Get(), SkyrimRuntime::HeadSelection, select, s_select, &Select);
    Redirect(process.Get(), SkyrimRuntime::HeadAmbient, ambient, s_ambient, &Ambient);
    Redirect(process.Get(), SkyrimRuntime::HeadPath, path, s_path, &Path);
    Redirect(target.Get(), SkyrimRuntime::GlanceController, controller, s_controller, &Controller);
    Install<ProcessTracking>();
});
} // namespace

void SetTrackingCallbacks(TrackingCallbacks aCallbacks)
{
    s_calls = aCallbacks;
}
} // namespace Hooks
