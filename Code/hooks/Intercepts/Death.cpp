#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Graphics.h>
#include <Functions/Magic.h>
#include <Functions/Misc.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Death.h>
#include <ScopedSet.h>

namespace Hooks
{
namespace
{
DeathCallbacks s_calls{};
thread_local const Actor* s_dying{};

// A kill empties the magic slots by selecting nothing. Any other change of spell or shout is the player's own.
bool KeepsMagic(Actor* apActor, const TESForm* apForm)
{
    return s_dying == apActor && !apForm && s_calls.keepHands && s_calls.keepHands(apActor);
}

struct DropHands : Detour<37320>
{
    static void Hook(Actor* apActor)
    {
        if (!s_calls.keepHands || !s_calls.keepHands(apActor))
            Real(apActor);
    }
};

// KillImpl 37896 empties the magic twice: it selects nothing in every slot and the voice (38768, 38770), then unequips
// what the hands and the voice still select (38902, 38904).
struct RevertSpell : Detour<38768>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor, uint32_t aSlot, TESForm* apSpell)
    {
        if (!KeepsMagic(apActor, apSpell))
            Real(apActor, aSlot, apSpell);
    }
};

struct SetShout : Detour<38770>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor, TESForm* apShout)
    {
        if (!KeepsMagic(apActor, apShout))
            Real(apActor, apShout);
    }
};

struct UnequipSpell : Detour<38902>
{
    static constexpr bool kRecorded = false;
    static void Hook(EquipManager* apManager, Actor* apActor, TESForm* apSpell, TESForm* apSlot)
    {
        if (!KeepsMagic(apActor, nullptr))
            Real(apManager, apActor, apSpell, apSlot);
    }
};

struct UnequipShout : Detour<38904>
{
    static constexpr bool kRecorded = false;
    static void* Hook(EquipManager* apManager, Actor* apActor, TESForm* apShout)
    {
        return KeepsMagic(apActor, nullptr) ? nullptr : Real(apManager, apActor, apShout);
    }
};

struct EndsOnDeath : Detour<34084>
{
    static constexpr bool kRecorded = false;
    static bool Hook(ActiveEffect* apEffect)
    {
        return Real(apEffect) && !(s_calls.spareEffect && s_calls.spareEffect(apEffect, false));
    }
};

struct DispelVisitor : Detour<34573>
{
    static constexpr bool kRecorded = false;
    static uint32_t Hook(void* apVisitor, ActiveEffect* apEffect)
    {
        if (s_calls.spareEffect && s_calls.spareEffect(apEffect, true))
            return 1; // Continue visiting the rest of the list.
        return Real(apVisitor, apEffect);
    }
};

struct Mass : Detour<26020>
{
    static float Hook(const NiAVObject* apNode)
    {
        if (s_calls.mass)
            if (const auto value = s_calls.mass(apNode))
                return *value;
        return Real(apNode);
    }
};

struct Stage : Detour<37615>
{
    static void Hook(Actor* apActor, uint32_t aStage)
    {
        if (!s_calls.critical || !s_calls.critical(apActor, aStage))
            Real(apActor, aStage);
    }
};

struct Pile : Detour<54655>
{
    static void Hook(void* apVm, uint32_t aStack, Actor* apActor, TESForm* apPile)
    {
        if (!s_calls.pile || !s_calls.pile(apActor))
            Real(apVm, aStack, apActor, apPile);
    }
};

struct ShowRoot : Detour<40476>
{
    static void Hook(PlayerCharacter* apPlayer, bool aFirst)
    {
        Real(apPlayer, aFirst);
        if (s_calls.shown)
            s_calls.shown(apPlayer);
    }
};

struct Toggle : Detour<68545>
{
    static void Hook(BSInputEnableManager* apThis, uint32_t aFlags, bool aEnable, bool aStore)
    {
        if (s_calls.controls)
            aFlags = s_calls.controls(aFlags, aEnable);
        Real(apThis, aFlags, aEnable, aStore);
    }

    static void Plain(BSInputEnableManager* apThis, uint32_t aFlags, bool aEnable)
    {
        Real(apThis, aFlags, aEnable, false);
    }
};

Initializer s_death([] {
    Install<DropHands>();
    Install<RevertSpell>();
    Install<SetShout>();
    Install<UnequipSpell>();
    Install<UnequipShout>();
    Install<EndsOnDeath>();
    Install<DispelVisitor>();
    Install<Mass>();
    Install<Stage>();
    Install<Pile>();
    Install<ShowRoot>();
    Install<Toggle>();
});
} // namespace

void SetDeathCallbacks(const DeathCallbacks& aCallbacks)
{
    s_calls = aCallbacks;
}

void Kill(void (*apReal)(Actor*, Actor*, float, bool, bool), Actor* apActor, Actor* apKiller, float aDamage, bool aFlag,
          bool aImmediate)
{
    const ScopedSet<const Actor*> dying(s_dying, apActor);
    apReal(apActor, apKiller, aDamage, aFlag, aImmediate);
}

void AfterKill(Actor* apActor, Actor* apKiller)
{
    if (s_calls.killed)
        s_calls.killed(apActor, apKiller);
}

std::optional<bool> PlayerPrompt(TESObjectREFR* apTarget, BSString* apText)
{
    return s_calls.prompt ? s_calls.prompt(apTarget, apText) : std::nullopt;
}

void ToggleDeathControls(BSInputEnableManager* apManager, uint32_t aFlags, bool aEnable)
{
    Toggle::Plain(apManager, aFlags, aEnable);
}
} // namespace Hooks
