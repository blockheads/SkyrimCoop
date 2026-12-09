// A copy's AI state: its owner's, where the engine asks an object, not a field (docs/design/copy-contract.md, "AI
// state"; the fields are written by IActorBridge::SetCopyAiFields), and no package or fight of its own.
#include <Actor.h>
#include <copy/AiState.h>
#include <AI/AIProcess.h>
#include <Forms/TESQuest.h>
#include <Forms/TESPackage.h>
#include <ActorExtension.h>
#include <BSCore/LockOrder.h>
#include <CopyCombat.h>
#include <core/Counters.h>
#include <CopyPackage.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <References.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <ActorStateCalls.h>

namespace
{
// Actor::GetCurrentScene (37247, the Actor override of TESObjectREFR vfunc 0x4A): what IsInScene (21682) and
// Papyrus GetCurrentScene read.
struct GetCurrentScene : Hooks::OnCopy<37247>
{
    static BGSScene* Hook(CopyRef aCopy)
    {
        const uint32_t cSceneId = ExtensionOf(*aCopy.Get())->OwnerSceneId;
        return cSceneId ? Cast<BGSScene>(TESForm::GetById(cSceneId)) : nullptr;
    }

    // Skyrim's own answer, past this hook: the copy's own engine's scene (Actor::GetOwnCurrentScene).
    static BGSScene* Plain(Actor* apActor) { return Real(apActor); }
};

// 37399 can return an old ExtraPackage behind the copy's idle placeholder. An owner's explicit none stays none.
struct GetCurrentPackage : Hooks::OnCopy<37399>
{
    static TESPackage* Hook(CopyRef aCopy)
    {
        auto* pPackage = Real(aCopy.Get());
        return CopyPackage::Read(true, ExtensionOf(*aCopy.Get())->OwnerPackageId.load(std::memory_order_relaxed),
                                 pPackage ? pPackage->formID : 0) ? pPackage : nullptr;
    }
};

// Actor::StartCombat (38561): an NPC's attack runs it on its victim (AIProcess::StartAssault). It decides (ends
// packages, equips, leaves the scene): never on a copy, whose fight CopyCombatGroups::Hold puts on it.
struct StartCombat : Hooks::OnCopy<38561>
{
    static bool Hook(CopyRef aCopy, Actor* apTarget, void* apGroup)
    {
        if (!CopyCombat::MayStart(true, false))
        {
            COUNT("copy combat refused", 1);
            return false;
        }
        return Real(aCopy.Get(), apTarget, apGroup);
    }
};

// A copy picks no packages (copy contract): it holds its owner's (SetCopyAiFields), else the engine's do-nothing one,
// so the engine treats it like any NPC with a package; its UpdateAI does not run it (Copy/Movement.cpp). Not inlined: the hook's
// own frames are a pass-through.
__declspec(noinline) bool KeepCopyPackage(Actor* apActor)
{
    const AIProcess* pProcess = apActor->currentProcess;
    const TESPackage* pPackage = pProcess ? pProcess->currentPackage.package : nullptr;
    const uint32_t cOwnerPackageId = ExtensionOf(*apActor)->OwnerPackageId;
    auto* pOwnerPackage = cOwnerPackageId ? Cast<TESPackage>(TESForm::GetById(cOwnerPackageId)) : nullptr;
    const bool cRunsDoNothing = pPackage && pPackage->packType == TESPackage::kDoNothing;
    switch (CopyAi::NextPackage(pProcess, pOwnerPackage, pPackage == pOwnerPackage, cRunsDoNothing, cRunsDoNothing && apActor->GetCurrentPackage()))
    {
    case CopyAi::PackageStep::PutOwners:
        apActor->PutOwnerPackage(pOwnerPackage);
        break;
    case CopyAi::PackageStep::DoNothing:
        ActorStateCalls::InitiateDoNothingPackage(*apActor);
        break;
    case CopyAi::PackageStep::Keep:
        break;
    }
    return false;
}

// The package pick (39114): a copy keeps what it holds.
struct CheckForNewPackage : Hooks::OnCopy<39114>
{
    static bool Hook(void*, CopyRef aCopy, uint64_t) { return KeepCopyPackage(aCopy.Get()); }
};

// ActorPackage::InitFromPackage (38959), every package put in an actor's slot: a copy's running slot keeps its owner's
// (CopyPackage). Its own game can pick one anyway, a follower alias's combat override (actor-ai-and-copies.md).
struct InitFromPackage : Hooks::OnCopy<38959>
{
    static void Hook(ActorPackage* apThis, TESPackage* apPackage, TESObjectREFR* apTarget, CopyRef aCopy)
    {
        if (apPackage && aCopy->currentProcess && apThis == &aCopy->currentProcess->currentPackage)
        {
            const auto* pExtension = ExtensionOf(*aCopy.Get());
            const uint32_t cPut = CopyPackage::Put(true, pExtension->OwnerPackageId, apPackage->formID);
            if (cPut != apPackage->formID)
                if (auto* pOwners = Cast<TESPackage>(TESForm::GetById(cPut)))
                {
                    spdlog::info("Copy {:X} keeps its owner's package {:X}, not {:X}", aCopy->formID, cPut, apPackage->formID);
                    apPackage = pOwners;
                    apTarget = nullptr;
                }
        }
        Real(apThis, apPackage, apTarget, aCopy.Get());
    }
};

// Actor::PutCreatedPackage (37570): the packages the engine creates on the fly. A copy takes none.
struct PutCreatedPackage : Hooks::OnCopy<37570>
{
    static void Hook(CopyRef, TESPackage*, bool, bool, bool) {}
};

Hooks::Initializer s_copyAiStateHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<GetCurrentScene>();
        Hooks::Install<GetCurrentPackage>();
        Hooks::Install<StartCombat>();
        Hooks::Install<InitFromPackage>();
        Hooks::Install<CheckForNewPackage>();
        // Every actor's package pick runs through it: a lock order there is the engine's unless a copy's (KeepCopyPackage).
        LockOrder::IgnoreFrames(Hooks::EntryOf<CheckForNewPackage>());
        Hooks::Install<PutCreatedPackage>();
    });
} // namespace

BGSScene* ActorStateCalls::GetOwnCurrentScene(const Actor& acActor) noexcept
{
    return ::GetCurrentScene::Plain(const_cast<Actor*>(&acActor));
}

BGSScene* Actor::GetCurrentScene() const noexcept
{
    ENGINE_FUNCTION(s_getCurrentScene, 37247);
    return s_getCurrentScene(const_cast<Actor*>(this));
}
