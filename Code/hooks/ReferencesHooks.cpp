#include <HookSwitch.h>
#include <Hooks/Sides.h>

#include <References.h>

#include <BSCore/LockOrder.h>

#include <Forms/TESPackage.h>
#include <SaveLoad.h>

#include <Misc/GameVM.h>

#include <TES.h>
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
#include <PlayerCharacter.h>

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

