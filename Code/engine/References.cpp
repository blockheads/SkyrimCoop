#include <HookSwitch.h>
#include <Hooks/Sides.h>

#include <References.h>

#include <BSCore/LockOrder.h>

#include <Forms/TESPackage.h>
#include <SaveLoad.h>

#include <Misc/GameVM.h>

#include <TES.h>
#include <items/Overrides.h>
#include <AI/AIProcess.h>
#include <CopyPackage.h>
#include <Magic/MagicCaster.h>
#include <Sky/Sky.h>

#include <Bridges/PapyrusService.h>
#include <core/World.h>
#include <actorstate/AiStateChangeEvent.h>

#include <AI/AITimer.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>

namespace Settings
{
int32_t* GetDifficulty() noexcept
{
    POINTER_SKYRIMSE(int32_t, s_difficulty, 381472);
    return s_difficulty.Get();
}

float* GetGreetDistance() noexcept
{
    POINTER_SKYRIMSE(float, s_greetDistance, 370892);
    return s_greetDistance.Get();
}

} // namespace Settings

namespace GameplayFormulas
{
// DoDamage's own rule: the difficulty multiplier (26503) applies unless the call says not to and it would not lower
// the damage (only a landing's fall passes aDontAdjustDifficulty).
float CalculateRealDamage(const Actor* apHittee, float aDamage, bool aDontAdjustDifficulty) noexcept
{
    ENGINE_FUNCTION(s_getDifficultyMultiplier, 26503);
    const float cMultiplier = s_getDifficultyMultiplier(PlayerCharacter::Get()->difficulty, ActorValueInfo::kHealth, apHittee == PlayerCharacter::Get());
    return !aDontAdjustDifficulty || cMultiplier < 1.f ? aDamage * cMultiplier : aDamage;
}

} // namespace GameplayFormulas

namespace
{
// Packages the engine creates on the fly (movement blocked, flee, a ridden mount's DoNothing, ...) all arrive here,
// with no TESPackageEvent: an owned actor's AI state goes out again. A copy takes none (Copy/Packages.cpp).
struct PutCreatedPackage : Hooks::OnOwned<37570>
{
    static void Hook(OwnedRef aOwned, TESPackage* apPackage, bool aRunOnce, bool aCreated, bool aAllowFromFurniture)
    {
        Real(aOwned.Get(), apPackage, aRunOnce, aCreated, aAllowFromFurniture);
        World::Post(AiStateChangeEvent{aOwned->formID});
    }
};

Hooks::Initializer s_referencesHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<PutCreatedPackage>();
    });
} // namespace

// Actor::GetCurrentPackage (37399): what GetIsCurrentPackage (21529) and Papyrus read.
TESPackage* Actor::GetCurrentPackage() const noexcept
{
    ENGINE_FUNCTION(s_getCurrentPackage, 37399);
    return s_getCurrentPackage(this);
}

// ActorPackage::InitFromPackage (38959): ends the old package's data, makes the new one's; runs nothing.
void Actor::PutOwnerPackage(TESPackage* apPackage) noexcept
{
    ENGINE_FUNCTION(s_initFromPackage, 38959);
    if (currentProcess && apPackage)
        s_initFromPackage(&currentProcess->currentPackage, apPackage, nullptr, this);
}

// Actor::EndInterruptPackage (37474, true: not its EndDialogue call) clears the package and, with the slot empty, checks for a
// new one (39114): call once the actor is no longer a copy, or HookCheckForNewPackage gives it the do-nothing one back.
void Actor::EndReleasedCopyPackage() noexcept
{
    const TESPackage* pRunning = currentProcess ? currentProcess->currentPackage.package : nullptr;
    if (!pRunning || !CopyPackage::EndsOnRelease(pRunning->packType, pRunning->packFlags))
        return;
    ENGINE_FUNCTION(s_endInterruptPackage, 37474);
    s_endInterruptPackage(this, true);
}

// Actor::InitiateDoNothingPackage (37402): only in high or middle-high process.
void Actor::InitiateDoNothingPackage() noexcept
{
    ENGINE_FUNCTION(s_initiateDoNothingPackage, 37402);

    const TESPackage* pRunning = currentProcess ? currentProcess->currentPackage.package : nullptr;
    if (!(pRunning && pRunning->packType == TESPackage::kDoNothing))
    {
        if (GetExtension()->IsCopy() && currentProcess)
        {
            // PutCreatedPackage refuses a mount still in its paired transition; copies hold, never run, this package.
            ENGINE_FUNCTION(s_createPackage, 29496);
            ENGINE_FUNCTION(s_fillProcedureType, 29582);
            if (TESPackage* pPackage = CopyPackage::CreateDoNothing([&] { return s_createPackage(TESPackage::kDoNothing); },
                                                                    [&](TESPackage* apPackage) { s_fillProcedureType(apPackage, nullptr); }))
                PutOwnerPackage(pPackage);
        }
        else
            s_initiateDoNothingPackage(this);
    }
}
