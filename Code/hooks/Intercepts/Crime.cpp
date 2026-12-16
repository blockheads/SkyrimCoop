#include <DirectCall.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Crime.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>

struct PackageTarget;
namespace Hooks
{
namespace
{
CrimeCallbacks s_crime{};

struct StealAlarm : Detour<37422>
{
    static void Hook(Actor* apActor, TESObjectREFR* apRef, TESForm* apItem, int32_t aCount, int32_t aTotal,
                     TESForm* apOwner, bool aWarn)
    {
        if (s_crime.stealAlarm)
            return s_crime.stealAlarm(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn, &Real);
        return Real(apActor, apRef, apItem, aCount, aTotal, apOwner, aWarn);
    }
};

struct CaughtPicking : Detour<37423>
{
    static void Hook(PlayerCharacter* apPlayer, TESObjectREFR* apVictim, TESForm* apItem, int32_t aCount)
    {
        if (s_crime.caughtPicking)
            return s_crime.caughtPicking(apPlayer, apVictim, apItem, aCount, &Real);
        return Real(apPlayer, apVictim, apItem, aCount);
    }
};

struct Assault : Detour<37425>
{
    static void Hook(Actor* apVictim, Actor* apAttacker, bool aHostile, uint32_t aValue)
    {
        if (s_crime.assault)
            return s_crime.assault(apVictim, apAttacker, aHostile, aValue, &Real);
        return Real(apVictim, apAttacker, aHostile, aValue);
    }
};

struct Murder : Detour<37426>
{
    static void Hook(Actor* apVictim, Actor* apAttacker)
    {
        if (s_crime.murder)
            return s_crime.murder(apVictim, apAttacker, &Real);
        return Real(apVictim, apAttacker);
    }
};

struct Trespass : Detour<37427>
{
    static void Hook(Actor* apActor, TESObjectREFR* apRef, TESForm* apOwner, uint32_t aCrime)
    {
        if (s_crime.trespass)
            return s_crime.trespass(apActor, apRef, apOwner, aCrime, &Real);
        return Real(apActor, apRef, apOwner, aCrime);
    }
};

struct Werewolf : Detour<37428>
{
    static void Hook(Actor* apWitness, Actor* apActor)
    {
        if (s_crime.werewolf)
            return s_crime.werewolf(apWitness, apActor, &Real);
        return Real(apWitness, apActor);
    }
};

struct IsEnemy : Detour<24504>
{
    static constexpr bool kRecorded = false;
    static bool Hook(TESFaction* apFaction)
    {
        return s_crime.enemy ? s_crime.enemy(apFaction, &Real) : Real(apFaction);
    }
};

struct SetEnemy : Detour<24505>
{
    static void Hook(TESFaction* apFaction, bool aEnemy)
    {
        Real(apFaction, aEnemy);
        if (s_crime.changed)
            s_crime.changed();
    }
};

struct CrimeGold : Detour<37379>
{
    static constexpr bool kRecorded = false;
    static uint32_t Hook(Actor* apActor, TESFaction* apFaction)
    {
        if (s_crime.crimeGold)
            return s_crime.crimeGold(apActor, apFaction, &Real);
        return Real(apActor, apFaction);
    }
};

struct Known : Detour<41354>
{
    static constexpr bool kRecorded = false;
    static bool Hook(ProcessLists* apProcesses, TESObjectREFR* apVictim, TESObjectREFR* apCriminal, Actor* apWitness,
                     uint32_t aType, int32_t aUnknown, int32_t aDay)
    {
        if (s_crime.known)
            return s_crime.known(apProcesses, apVictim, apCriminal, apWitness, aType, aUnknown, aDay, &Real);
        return Real(apProcesses, apVictim, apCriminal, apWitness, aType, aUnknown, aDay);
    }
};

struct Report : Detour<37679>
{
    static void Hook(Actor* apActor, CrimeEngine::Crime* apCrime)
    {
        if (s_crime.report)
            return s_crime.report(apActor, apCrime, &Real);
        return Real(apActor, apCrime);
    }
};

struct Knowledge : Detour<39515>
{
    static constexpr bool kRecorded = false;
    static void* Hook(void* apProcess, Actor* apWitness, Actor* apTarget)
    {
        if (s_crime.knowledge)
            return s_crime.knowledge(apProcess, apWitness, apTarget, &Real);
        return Real(apProcess, apWitness, apTarget);
    }
};

struct Detection : Detour<37764>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(Actor* apWitness, Actor* apTarget, uint32_t aPriority)
    {
        if (s_crime.detection)
            return s_crime.detection(apWitness, apTarget, aPriority, &Real);
        return Real(apWitness, apTarget, aPriority);
    }
};

struct Assigned : Detour<39557>
{
    static constexpr bool kRecorded = false;
    static void* Hook(AIProcess* apProcess, void* apCrime)
    {
        if (s_crime.assigned)
            return s_crime.assigned(apProcess, apCrime, &Real);
        return Real(apProcess, apCrime);
    }
};

struct Judge : Detour<39631>
{
    static constexpr bool kRecorded = false;
    static void* Hook(AIProcess* apProcess, Actor* apWitness)
    {
        if (s_crime.judge)
            return s_crime.judge(apProcess, apWitness, &Real);
        return Real(apProcess, apWitness);
    }
};

struct Warning : Detour<39673>
{
    static constexpr bool kRecorded = false;
    static void Hook(AIProcess* apProcess, Actor* apActor)
    {
        if (s_crime.warning)
            return s_crime.warning(apProcess, apActor, &Real);
        return Real(apProcess, apActor);
    }
};

struct Fine : Detour<40659>
{
    static void Hook(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTravel, bool aStolen)
    {
        if (s_crime.fine)
            return s_crime.fine(apPlayer, apFaction, aTravel, aStolen, &Real);
        return Real(apPlayer, apFaction, aTravel, aStolen);
    }
};

struct Prison : Detour<40655>
{
    static uintptr_t Hook(PlayerCharacter* apPlayer, TESFaction* apFaction, bool aTake, bool aFlag)
    {
        if (s_crime.prison)
            return s_crime.prison(apPlayer, apFaction, aTake, aFlag, &Real);
        return Real(apPlayer, apFaction, aTake, aFlag);
    }
};

struct Seize : Detour<16120>
{
    static uintptr_t Hook(ExtraContainerChanges::Data* apItems, TESObjectREFR* apFrom, TESObjectREFR* apTo,
                          TESForm* apOwner, bool aAll, bool aShow)
    {
        if (s_crime.seize)
            return s_crime.seize(apItems, apFrom, apTo, apOwner, aAll, aShow, &Real);
        return Real(apItems, apFrom, apTo, apOwner, aAll, aShow);
    }
};

struct OpenLock : Detour<51959>
{
    static uintptr_t Hook(TESObjectREFR* apRef)
    {
        if (s_crime.openLock)
            return s_crime.openLock(apRef, &Real);
        return Real(apRef);
    }
};

struct LockCrime : Detour<51981>
{
    static bool Hook(void* apMenu)
    {
        if (s_crime.lockCrime)
            return s_crime.lockCrime(apMenu, &Real);
        return Real(apMenu);
    }
};

using TSetLocation = uintptr_t(void*, TESObjectREFR*);
using TSetTarget = uint32_t(PackageTarget*, TESObjectREFR*);
using TIsFacing = bool(Actor*, TESObjectREFR*);
using TTurnBody = uintptr_t(Actor*, const NiPoint3*, float);
using TGetHandle = uint32_t*(uint32_t*, TESObjectREFR*);
using TSay = uintptr_t(void*, Actor*, uint32_t, uint32_t, TESObjectREFR*, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
                       uintptr_t);
using TPlayAction = bool(void*, Actor*, uint32_t, TESForm*, TESObjectREFR*);
TSetLocation* RealWarningLocation{};
TSetTarget* RealWarningTarget{};
TIsFacing* RealWarnIsFacing{};
TTurnBody* RealWarnTurnBody{};
TGetHandle* RealWarnHandle{};
TSay* RealWarnSay{};
TPlayAction* RealWarnAction{};

TESObjectREFR* Warned(TESObjectREFR* apPassed, bool aStart)
{
    return s_crime.warned ? s_crime.warned(apPassed, aStart) : apPassed;
}

uintptr_t WarningLocation(void* aLocation, TESObjectREFR* aRef)
{
    return RealWarningLocation(aLocation, Warned(aRef, true));
}

uint32_t WarningTarget(PackageTarget* aTarget, TESObjectREFR* aRef)
{
    TESObjectREFR* pWarned = Warned(aRef, true);
    return RealWarningTarget(aTarget, pWarned);
}
bool WarnIsFacing(Actor* aActor, TESObjectREFR* aRef)
{
    return RealWarnIsFacing(aActor, Warned(aRef, false));
}

uintptr_t WarnTurnBody(Actor* aActor, const NiPoint3* aPoint, float aSpeed)
{
    return RealWarnTurnBody(aActor, s_crime.turn ? s_crime.turn(aPoint) : aPoint, aSpeed);
}

uint32_t* WarnHandle(uint32_t* aHandle, TESObjectREFR* aRef)
{
    return RealWarnHandle(aHandle, Warned(aRef, false));
}

uintptr_t WarnSay(void* aProcess, Actor* aActor, uint32_t aKind, uint32_t aTopic, TESObjectREFR* aTarget, uintptr_t a6,
                  uintptr_t a7, uintptr_t a8, uintptr_t a9, uintptr_t a10)
{
    return RealWarnSay(aProcess, aActor, aKind, aTopic, Warned(aTarget, false), a6, a7, a8, a9, a10);
}

bool WarnAction(void* aProcess, Actor* aActor, uint32_t aAction, TESForm* aBase, TESObjectREFR* aTarget)
{
    return RealWarnAction(aProcess, aActor, aAction, aBase, Warned(aTarget, false));
}

template <class T> void SwapWarningCall(uint32_t aFunction, uint32_t aOffset, uint32_t aCallee, T*& aReal, T* aHook)
{
    const VersionDbPtr<uint8_t> function(aFunction);
    const VersionDbPtr<uint8_t> callee(aCallee);
    if (const auto* site = DirectCall::Match(function.Get(), aOffset, reinterpret_cast<uintptr_t>(callee.Get())))
        SwapCall(site, aReal, aHook);
    else
        spdlog::error("Invalid steal warning call {}+{:X}", aFunction, aOffset);
}

void (*s_serve)(Skills**, int32_t);
void Sentence(Skills** apSkills, int32_t aBounty)
{
    if (!s_crime.sentence || s_crime.sentence(aBounty))
        s_serve(apSkills, aBounty);
}

Initializer s_install([] {
    const HookGate gate(__FILE__);
    if (!SkyrimRuntime::CrimeSites || PatchesSuppressed())
        return;
    // 1.7.104, the skill loss in ServeTime, before its WaitStep loop.
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const VersionDbPtr<uint8_t> jail(40656);
    if (const auto* site = DirectCall::Match(jail.Get(), SkyrimRuntime::ServeTimeSkillCall,
                                             image + SkyrimRuntime::ServeTimeSkillTarget))
        SwapCall(site, s_serve, &Sentence);
    else
        spdlog::error("Jail skill call missing");
    SwapWarningCall(37556, SkyrimRuntime::WarningLocation, 29811, RealWarningLocation, &WarningLocation);
    SwapWarningCall(37556, SkyrimRuntime::WarningTarget, 29855, RealWarningTarget, &WarningTarget);
    SwapWarningCall(39673, SkyrimRuntime::WarningFacing, 37250, RealWarnIsFacing, &WarnIsFacing);
    SwapWarningCall(39673, SkyrimRuntime::WarningTurn, 37811, RealWarnTurnBody, &WarnTurnBody);
    SwapWarningCall(39673, SkyrimRuntime::WarningHandle, 12325, RealWarnHandle, &WarnHandle);
    SwapWarningCall(39673, SkyrimRuntime::WarningSay, 39333, RealWarnSay, &WarnSay);
    SwapWarningCall(39673, SkyrimRuntime::WarningAction, 39255, RealWarnAction, &WarnAction);
    Install<StealAlarm>();
    Install<CaughtPicking>();
    Install<Assault>();
    Install<Murder>();
    Install<Trespass>();
    Install<Werewolf>();
    Install<CrimeGold>();
    Install<IsEnemy>();
    Install<SetEnemy>();
    Install<Known>();
    Install<Report>();
    Install<Knowledge>();
    Install<Detection>();
    Install<Assigned>();
    Install<Judge>();
    Install<Warning>();
    Install<Fine>();
    Install<Prison>();
    Install<Seize>();
    Install<OpenLock>();
    Install<LockCrime>();
});
} // namespace

void SetCrimeCallbacks(CrimeCallbacks aCalls)
{
    s_crime = aCalls;
}

void ServeTime(Skills** apSkills, int32_t aBounty)
{
    if (s_serve)
        s_serve(apSkills, aBounty);
}
} // namespace Hooks
