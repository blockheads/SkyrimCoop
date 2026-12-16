#include <Actor.h>
#include <DirectCall.h>
#include <Functions/Graphics.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/JitAssembly.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Stealth.h>
#include <RuntimeVersion.h>
#include <cstring>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
StealthCallbacks s_calls{};

struct InstallState : Hooks::Detour<42704>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActorKnowledge* apKnowledge, CrimeEngine::DetectionState* apState)
    {
        if (s_calls.pass)
            s_calls.pass(apKnowledge, apState);
        Real(apKnowledge, apState);
    }
};

struct KeepQueued : Hooks::Detour<42705>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActorKnowledge* apKnowledge, CrimeEngine::DetectionState* apState)
    {
        if (s_calls.pass)
            s_calls.pass(apKnowledge, apState);
        Real(apKnowledge, apState);
    }
};

struct ActionValue : Hooks::Detour<37711>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor, int32_t aValue)
    {
        if (!s_calls.noise || s_calls.noise(apActor))
            Real(apActor, aValue);
    }
};

struct Highest : Hooks::Detour<41408>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(ProcessLists* apLists, Actor* apActor, uint32_t& aSeeing)
    {
        int32_t level{};
        if (s_calls.highest && s_calls.highest(apActor, level, aSeeing))
            return level;
        return Real(apLists, apActor, aSeeing);
    }
};

struct Lowest : Hooks::Detour<46877>
{
    static constexpr bool kRecorded = false;
    static float Hook(CombatManager* apManager, Actor* apActor)
    {
        float value{};
        if (s_calls.lowest && s_calls.lowest(apActor, value))
            return value;
        return Real(apManager, apActor);
    }
};

Engine::SignatureOf<19750>* s_bumped{};
Engine::SignatureOf<38571>* s_combat{};
Engine::SignatureOf<37764>* s_detection{};
Engine::SignatureOf<39509>* s_light{};
Engine::SignatureOf<27284>* s_skill{};

// Only the noise check in player update. The collision itself has already happened.
TESObjectREFR* Bumped(NiAVObject* apNode)
{
    auto* ref = s_bumped(apNode);
    return s_calls.noise && !s_calls.noise(ref) ? nullptr : ref;
}

bool Combat(Actor* apVictim, Actor* apStriker)
{
    bool value{};
    if (s_calls.combat && s_calls.combat(apVictim, apStriker, value))
        return value;
    return s_combat(apVictim, apStriker);
}

int32_t Detection(Actor* apVictim, Actor* apStriker, uint32_t aPriority)
{
    int32_t level{};
    if (s_calls.detection && s_calls.detection(apVictim, apStriker, level))
        return level;
    return s_detection(apVictim, apStriker, aPriority);
}

float Light(void* apProcess)
{
    float value{};
    if (s_calls.light && s_calls.light(apProcess, value))
        return value;
    return s_light(apProcess);
}

float Skill(ActorValueOwner* apOwner, uint32_t aId)
{
    float value{};
    if (s_calls.skill && s_calls.skill(apOwner, value))
        return value;
    return s_skill(apOwner, aId);
}

bool Compare(TESObjectREFR* apTarget, const TESObjectREFR* apPlayer)
{
    const bool native = apTarget == apPlayer;
    return s_calls.player ? s_calls.player(apTarget, native) : native;
}

// cmp r14,[rip+disp32] followed by je. Preserve volatile registers and leave ZF for the original branch.
struct CompareTarget final : CodeGenerator
{
    CompareTarget(uint8_t* apResume, const void* apGlobal) : CodeGenerator(256)
    {
        push(rax);
        push(rcx);
        push(rdx);
        push(r8);
        push(r9);
        push(r10);
        push(r11);
        sub(rsp, 0x88);
        for (int i = 0; i < 6; ++i)
            movdqu(ptr[rsp + 0x20 + static_cast<size_t>(i) * 16], Xbyak::Xmm(i));
        mov(rcx, r14);
        mov(rdx, reinterpret_cast<uintptr_t>(apGlobal));
        mov(rdx, ptr[rdx]);
        mov(rax, reinterpret_cast<uintptr_t>(&Compare));
        call(rax);
        cmp(al, 1);
        for (int i = 0; i < 6; ++i)
            movdqu(Xbyak::Xmm(i), ptr[rsp + 0x20 + static_cast<size_t>(i) * 16]);
        lea(rsp, ptr[rsp + 0x88]);
        pop(r11);
        pop(r10);
        pop(r9);
        pop(r8);
        pop(rdx);
        pop(rcx);
        pop(rax);
        jmp_S(apResume);
    }
};

void CompareAt(uint32_t aId, ptrdiff_t aOffset, uint32_t aGlobal)
{
    const VersionDbPtr<uint8_t> function(aId);
    const VersionDbPtr<uint8_t> player(aGlobal);
    auto* site = function.Get() ? function.Get() + aOffset : nullptr;
    int32_t relative{};
    if (site)
        std::memcpy(&relative, site + 3, sizeof(relative));
    if (!site || std::memcmp(site, "\x4c\x3b\x35", 3) != 0 || site[7] != 0x74 ||
        reinterpret_cast<intptr_t>(site + 7) + relative != reinterpret_cast<intptr_t>(player.Get()))
    {
        spdlog::warn("Unrecognized player comparison in {}. Keeping Skyrim's comparison.", aId);
        return;
    }
    const CompareTarget code(site + 7, player.Get());
    Jump(site, code.getCode());
}

void InstallBump()
{
    const VersionDbPtr<uint8_t> update(40447);
    ENGINE_FUNCTION(find, 19750);
    if (const auto* site =
            DirectCall::Match(update.Get(), SkyrimRuntime::BumpedReference, reinterpret_cast<uintptr_t>(find.Get())))
        SwapCall(site, s_bumped, &Bumped);
    else
        spdlog::warn("Changed bump lookup in 40447. Keeping native bump noise.");
}

void InstallStrike()
{
    const VersionDbPtr<uint8_t> strike(44016);
    ENGINE_FUNCTION(combat, 38571);
    ENGINE_FUNCTION(level, 37764);
    const auto* targets =
        DirectCall::Match(strike.Get(), SkyrimRuntime::StrikeCombatTarget, reinterpret_cast<uintptr_t>(combat.Get()));
    const auto* detected =
        DirectCall::Match(strike.Get(), SkyrimRuntime::StrikeDetection, reinterpret_cast<uintptr_t>(level.Get()));
    if (targets && detected)
    {
        SwapCall(targets, s_combat, &Combat);
        SwapCall(detected, s_detection, &Detection);
    }
    else
        spdlog::warn("Changed calls in 44016. Keeping native sneak attacks.");
}

void InstallDetection()
{
    const VersionDbPtr<uint8_t> sense(37774);
    ENGINE_FUNCTION(light, 39509);
    ENGINE_FUNCTION(skill, 27284);
    if (const auto* site =
            DirectCall::Match(sense.Get(), SkyrimRuntime::DetectionLight, reinterpret_cast<uintptr_t>(light.Get())))
        SwapCall(site, s_light, &Light);
    else
        spdlog::warn("Changed light call in 37774.");
    if (const auto* site =
            DirectCall::Match(sense.Get(), SkyrimRuntime::DetectionSneak, reinterpret_cast<uintptr_t>(skill.Get())))
        SwapCall(site, s_skill, &Skill);
    else
        spdlog::warn("Changed sneak call in 37774.");
    CompareAt(37774, SkyrimRuntime::DetectionRange, 401069);
    CompareAt(37768, SkyrimRuntime::DetectionRays, 403521);
    CompareAt(37919, SkyrimRuntime::CloseGlance, 403521);
}

Initializer s_stealth([] {
    const HookGate gate(__FILE__);
    if (PatchesSuppressed() || !SkyrimRuntime::DetectionSites)
        return;
    InstallBump();
    InstallStrike();
    InstallDetection();
    Install<InstallState>();
    Install<KeepQueued>();
    Install<ActionValue>();
    Install<Highest>();
    Install<Lowest>();
});
} // namespace

void SetStealthCallbacks(StealthCallbacks aCallbacks)
{
    s_calls = aCallbacks;
}
} // namespace Hooks
