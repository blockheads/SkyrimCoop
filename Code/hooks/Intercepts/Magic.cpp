#include <DirectCall.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/JitAssembly.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Magic.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <cstring>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
MagicCallbacks s_magic{};
bool s_guarded{};

Engine::SignatureOf<38766>* s_hitSpell{};

void HitSpell(Actor* apVictim, SpellItem* apSpell, Actor* apAttacker, TESBoundObject* apWeapon)
{
    if (!s_magic.hitSpell || !s_magic.hitSpell(apVictim, apSpell, apAttacker))
        s_hitSpell(apVictim, apSpell, apAttacker, apWeapon);
}

void InstallHitSpell(uint32_t aCaller, ptrdiff_t aOffset)
{
    const HookGate gate(__FILE__);
    if (PatchesSuppressed() || !aOffset)
        return;
    const VersionDbPtr<uint8_t> caller(aCaller);
    ENGINE_FUNCTION(apply, 38766);
    if (const auto* site = DirectCall::Match(caller.Get(), aOffset, reinterpret_cast<uintptr_t>(apply.Get())))
        SwapCall(site, s_hitSpell, &HitSpell);
    else
        spdlog::warn("Hit perk site {} changed, keeping its native call", aCaller);
}

struct SpellCast : Detour<34144>
{
    static void Hook(ActorMagicCaster* apCaster, bool aSuccess, int32_t aCount, MagicItem* apSpell)
    {
        if (!aSuccess || !s_magic.start || s_magic.start(apCaster, apSpell))
            Real(apCaster, aSuccess, aCount, apSpell);
    }
};
struct InterruptCast : Detour<34140>
{
    static void Hook(ActorMagicCaster* apCaster, bool aRefund)
    {
        if (s_magic.interrupt)
            s_magic.interrupt(apCaster);
        Real(apCaster, aRefund);
    }
};
struct UpdateCast : Detour<34143>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActorMagicCaster* apCaster, float aDelta)
    {
        if (s_magic.freeCast)
            s_magic.freeCast(apCaster);
        Real(apCaster, aDelta);
    }
};
struct CheckCast : Detour<34145>
{
    static constexpr bool kRecorded = false;
    static bool Hook(ActorMagicCaster* apCaster, MagicItem* apSpell, bool aDual, float* apStrength, uint32_t* apReason,
                     bool aBase)
    {
        if (s_magic.freeCast)
            s_magic.freeCast(apCaster);
        return Real(apCaster, apSpell, aDual, apStrength, apReason, aBase);
    }
};
struct CreateSummon : Detour<34993>
{
    static void Hook(ActiveEffect* apEffect)
    {
        if (!s_magic.blockSummon || !s_magic.blockSummon())
            Real(apEffect);
    }
};
struct AddTarget : Detour<34526>
{
    static constexpr bool kRecorded = false;
    static bool Hook(MagicTarget* apTarget, MagicTarget::AddTargetData& aData)
    {
        return s_magic.add ? s_magic.add(apTarget, aData, &Real) : Real(apTarget, aData);
    }
};
struct ApplyPerks : Detour<37703>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor)
    {
        if (!s_magic.copyPerks || !s_magic.copyPerks(apActor))
            Real(apActor);
    }
};
struct Evaluate : Detour<34062>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActiveEffect* apEffect, float aDelta, bool aForce)
    {
        if (s_magic.evaluate)
            return s_magic.evaluate(apEffect, aDelta, aForce, &Real);
        Real(apEffect, aDelta, aForce);
    }
};
const void* s_skillReturn{};
struct SkillScale : Detour<35088>
{
    static constexpr bool kRecorded = false;
    static float Hook(ValueModifierEffect* apEffect, float aSeconds)
    {
        const auto scale = Real(apEffect, aSeconds);
        if (s_magic.skill && _ReturnAddress() == s_skillReturn)
            s_magic.skill(apEffect, aSeconds, scale);
        return scale;
    }
};

void InstallSkillScale()
{
    const HookGate gate(__FILE__);
    if (PatchesSuppressed() || !SkyrimRuntime::EffectSkillScale)
        return;
    const VersionDbPtr<uint8_t> advance(34100);
    const uint8_t call[]{0xff, 0x90, 0xc0, 0, 0, 0};
    const auto* site = advance.Get() ? advance.Get() + SkyrimRuntime::EffectSkillScale : nullptr;
    if (!site || std::memcmp(site, call, sizeof(call)) != 0)
        return spdlog::warn("Changed effect skill call in 34100. Skipping remote healing credit.");
    s_skillReturn = site + sizeof(call);
    Install<SkillScale>();
}

struct Value : Detour<35086>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActiveEffect* apEffect, Actor* apTarget, float aValue, unsigned aFlags)
    {
        if (s_magic.value)
            return s_magic.value(apEffect, apTarget, aValue, aFlags, &Real);
        Real(apEffect, apTarget, aValue, aFlags);
    }
};
struct StartVisuals : Detour<34094>
{
    static void Hook(ActiveEffect* apEffect)
    {
        Real(apEffect);
        if (s_magic.visual)
            s_magic.visual(apEffect, true, false);
    }
};
struct ApplyVisuals : Detour<34065>
{
    static void Hook(ActiveEffect* apEffect)
    {
        Real(apEffect);
        if (s_magic.visual)
            s_magic.visual(apEffect, false, false);
    }
};
struct StopVisuals : Detour<34050>
{
    static void Hook(ActiveEffect* apEffect)
    {
        if (s_magic.visual)
            s_magic.visual(apEffect, false, true);
        Real(apEffect);
    }
};
struct HasSpell : Detour<34513>
{
    static constexpr bool kRecorded = false;
    static bool Hook(MagicTarget* apTarget, MagicItem* apSpell)
    {
        if (s_magic.has)
            if (const auto result = s_magic.has(apTarget, apSpell, nullptr, nullptr, nullptr))
                return *result;
        return Real(apTarget, apSpell);
    }
};
struct HasEffect : Detour<34517>
{
    static constexpr bool kRecorded = false;
    static bool Hook(MagicTarget* apTarget, EffectSetting* apEffect)
    {
        if (s_magic.has)
            if (const auto result = s_magic.has(apTarget, nullptr, apEffect, nullptr, nullptr))
                return *result;
        return Real(apTarget, apEffect);
    }
};
struct HasKeyword : Detour<34518>
{
    static constexpr bool kRecorded = false;
    static bool Hook(MagicTarget* apTarget, BGSKeyword* apKeyword, MagicItem** appSpell)
    {
        if (s_magic.has)
            if (const auto result = s_magic.has(apTarget, nullptr, nullptr, apKeyword, appSpell))
                return *result;
        return Real(apTarget, apKeyword, appSpell);
    }
};
struct Launch : Detour<44108>
{
    static constexpr bool kRecorded = false;
    static BSPointerHandle<Projectile>* Hook(BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& aData)
    {
        return s_magic.fire ? s_magic.fire(apResult, aData, s_guarded, &Real) : Real(apResult, aData);
    }
};

// FireProjectile dereferences the result even when Launch returned no handle.
// Preserve the original 1.7.104 null exit before suppressing a copy's duplicate.
bool GuardLaunch()
{
    if (!SkyrimRuntime::FiredProjectile)
        return false;
    const VersionDbPtr<uint8_t> fire(34452);
    constexpr uint8_t load[]{0x48, 0x8b, 0x5c, 0x24, 0x50};
    if (!fire.Get())
        return false;
    auto* site = fire.Get() + SkyrimRuntime::FiredProjectile;
    if (std::memcmp(site, load, sizeof(load)) != 0)
        return false;
    struct Guard final : CodeGenerator
    {
        explicit Guard(uint8_t* apResume)
        {
            mov(rbx, ptr[rsp + 0x50]);
            test(rbx, rbx);
            jz("exit");
            jmp_S(apResume);
            L("exit");
            mov(al, 0);
            add(rsp, 0x138);
            pop(r15);
            pop(r14);
            pop(r13);
            pop(r12);
            pop(rdi);
            pop(rsi);
            pop(rbx);
            pop(rbp);
            ret();
        }
    };
    const Guard guard(site + sizeof(load));
    Jump(site, guard.getCode());
    return true;
}
Initializer s_magicHooks([] {
    s_guarded = GuardLaunch();
    InstallHitSpell(38748, SkyrimRuntime::WeaponHitSpell);
    InstallHitSpell(38627, SkyrimRuntime::BashHitSpell);
    InstallHitSpell(43710, SkyrimRuntime::ArrowHitSpell);
    Install<SpellCast>();
    Install<InterruptCast>();
    Install<UpdateCast>();
    Install<CheckCast>();
    Install<CreateSummon>();
    Install<AddTarget>();
    Install<ApplyPerks>();
    Install<Evaluate>();
    Install<Value>();
    InstallSkillScale();
    Install<StartVisuals>();
    Install<ApplyVisuals>();
    Install<StopVisuals>();
    Install<HasSpell>();
    Install<HasEffect>();
    Install<HasKeyword>();
    Install<Launch>();
});
} // namespace
void SetMagicCallbacks(MagicCallbacks aCallbacks)
{
    s_magic = aCallbacks;
}
} // namespace Hooks
