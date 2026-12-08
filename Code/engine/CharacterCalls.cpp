#include <CharacterCalls.h>
#include <References.h>
#include <Forms/TESNPC.h>
#include <TES.h>
#include <GuestNpcs.h>
#include <characters/NpcHeldEvent.h>
#include <core/World.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/References.h>
#include <MovementCalls.h>
#include <WorldCalls.h>

bool CharacterCalls::IsHeldOnGuest(Actor& aActor) noexcept
{
    const uint32_t cSession = GuestNpcs::Session();
    if (!cSession)
        return false;
    const ActorExtension* pExtension = aActor.GetExtension();
    return GuestNpcs::Held(cSession, &aActor == PlayerCharacter::Get(), pExtension->IsCopy(), pExtension->ClaimedIn.load());
}

bool CharacterCalls::RefuseHeld3D(Actor& aActor) noexcept
{
    ActorExtension* pExtension = aActor.GetExtension();
    if (CharacterCalls::IsHeldOnGuest(aActor))
    {
        // Marked before the second look: SetActorCopy queues it once it reads the mark, or this sees the copy.
        pExtension->Refused3D.store(true);
        if (CharacterCalls::IsHeldOnGuest(aActor))
            return true;
    }
    pExtension->Refused3D.store(false);
    return false;
}

void CharacterCalls::FinishLoad3D(Actor& aActor) noexcept
{
    const bool cRefused = aActor.GetExtension()->Refused3D.load();
    if (!cRefused && !(aActor.GetNiNode() && CharacterCalls::IsHeldOnGuest(aActor)))
        return;
    const uint32_t cFormId = aActor.formID;
    if (cRefused)
        World::Post(NpcHeldEvent{cFormId});
    World::Queue([cFormId] {
        if (auto* pActor = Cast<Actor>(TESForm::GetById(cFormId)))
            CharacterCalls::ApplyHeld3D(*pActor);
    });
}

void CharacterCalls::ApplyHeld3D(Actor& aActor) noexcept
{
    // Held with 3D (shown before holding started, or a load begun then): reloaded, so refused.
    if (CharacterCalls::IsHeldOnGuest(aActor))
    {
        if (aActor.GetNiNode() && !aActor.IsDisabled())
            aActor.Reload3D();
        return;
    }
    if (!aActor.GetExtension()->Refused3D.load())
        return;
    // As Enable (19800): its cell loaded (TES::IsCellLoaded 13308), no 3D, then QueueReference (13057) at the cell's
    // priority (TES::GetCellLoadPriority 13321). A job still out only takes the priority: its Finish calls this again.
    ENGINE_FUNCTION(s_isCellLoaded, 13308);
    ENGINE_FUNCTION(s_getCellLoadPriority, 13321);
    ENGINE_FUNCTION(s_queueReference, 13057);
    POINTER_SKYRIMSE(void*, s_queuedHandles, 400332);
    TES* pTes = TES::Get();
    if (!pTes || !aActor.parentCell || aActor.IsDeleted() || aActor.GetNiNode() || !s_isCellLoaded(pTes, aActor.parentCell, false))
        return;
    s_queueReference(*s_queuedHandles.Get(), &aActor, s_getCellLoadPriority(pTes, aActor.parentCell, false), false);
}

GamePtr<Actor> CharacterCalls::Create(TESNPC* apBaseForm) noexcept
{
    auto pActor = CharacterCalls::New();
    // Prevent saving
    pActor->SetSkipSaveFlag(true);
    pActor->GetExtension()->SetCopy(true);

    const auto pPlayer = static_cast<Actor*>(TESForm::GetById(0x14));
    auto pCell = pPlayer->parentCell;
    const auto pWorldSpace = pPlayer->GetWorldSpace();

    pActor->SetLevelMod(4);
    pActor->MarkChanged(0x40000000);
    pActor->SetParentCell(pCell);
    pActor->SetBaseForm(apBaseForm);

    auto position = pPlayer->position;
    auto rotation = pPlayer->rotation;

    if (pCell && !(pCell->cellFlags[0] & 1))
        pCell = nullptr;

    WorldCalls::Spawn(*ModManager::Get(), position, rotation, pCell, pWorldSpace, pActor);

    MovementCalls::ForcePosition(*static_cast<Actor*>(pActor), position);

    pActor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::OTHER);

    pActor->formFlags &= 0xFFDFFFFF;

    return pActor;
}
