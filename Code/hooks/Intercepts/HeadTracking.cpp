#include <DirectCall.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/JitAssembly.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/HeadTracking.h>
#include <RuntimeVersion.h>
#include <cstring>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
TrackingCallbacks s_calls{};
ENGINE_FUNCTION(fresh, 37758);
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

CrimeEngine::DetectionState* Detection(Actor* apActor, uint32_t aSelected, uint32_t aLocal, Actor* apPlayer)
{
    Actor* local = aSelected == aLocal ? apPlayer : nullptr;
    if (s_calls.detection)
        return s_calls.detection(apActor, aSelected, local, fresh.Get());
    return local ? fresh(apActor, local, 3) : nullptr;
}

// 38009 compares the selected handle before it ever calls 37758. Rejoin at the original test
// of the returned state. The call site already has shadow space and aligned RSP.
struct SelectedPlayer final : CodeGenerator
{
    SelectedPlayer(const uint8_t* apResume, const uint32_t* apHandle, Actor* const* apPlayer)
    {
        mov(rcx, rsi);
        mov(edx, ebx);
        mov(r8, reinterpret_cast<uintptr_t>(apHandle));
        mov(r8d, ptr[r8]);
        mov(r9, reinterpret_cast<uintptr_t>(apPlayer));
        mov(r9, ptr[r9]);
        mov(rax, reinterpret_cast<uintptr_t>(&Detection));
        call(rax);
        jmp_S(apResume);
    }
};

void RedirectDetection(uint8_t* apProcess)
{
    POINTER_SKYRIMSE(uint32_t, handle, 403520);
    POINTER_SKYRIMSE(Actor*, player, 403521);
    const auto* call = DirectCall::Match(apProcess, SkyrimRuntime::HeadDetection, reinterpret_cast<uintptr_t>(fresh.Get()));
    auto* gate = apProcess ? apProcess + SkyrimRuntime::HeadPlayer : nullptr;
    const auto reads = [](const uint8_t* apEnd, const void* apGlobal) {
        int32_t relative{};
        std::memcpy(&relative, apEnd - 4, sizeof(relative));
        return reinterpret_cast<intptr_t>(apEnd) + relative == reinterpret_cast<intptr_t>(apGlobal);
    };
    if (!gate || call != gate + 24 || std::memcmp(gate, "\x3b\x1d", 2) != 0 || !reads(gate + 6, handle.Get()) ||
        std::memcmp(gate + 6, "\x75\x66\x41\xb8\x03\x00\x00\x00\x48\x8b\x15", 11) != 0 ||
        !reads(gate + 21, player.Get()) || std::memcmp(call - 3, "\x48\x8b\xce", 3) != 0 ||
        std::memcmp(call + 5, "\x48\x85\xc0", 3) != 0)
    {
        spdlog::warn("Player detection in 38009 changed. Keeping Skyrim's check.");
        return;
    }
    // A null state must skip to the same instruction as the original non-player branch.
    if (std::memcmp(call + 8, "\x74\x4c", 2) != 0)
    {
        spdlog::warn("Null detection branch in 38009 changed. Keeping Skyrim's check.");
        return;
    }
    const SelectedPlayer code(call + 5, handle.Get(), player.Get());
    Jump(gate, code.getCode());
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
    ENGINE_FUNCTION(select, 12331);
    ENGINE_FUNCTION(ambient, 38012);
    ENGINE_FUNCTION(path, 37851);
    ENGINE_FUNCTION(controller, 39856);
    RedirectDetection(process.Get());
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
