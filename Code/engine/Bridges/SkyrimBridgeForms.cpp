// SkyrimBridge: forms and references (IFormBridge).
#include "SkyrimBridgeInternal.h"
#include <Functions/Forms.h>
#include <CombatCalls.h>
#include <MagicCalls.h>
#include <ItemCalls.h>

bool SkyrimBridge::FormExists(uint32_t aFormId) const noexcept
{
    return TESForm::GetById(aFormId) != nullptr;
}

uint8_t SkyrimBridge::GetFormType(uint32_t aFormId) const noexcept
{
    if (const TESForm* pForm = TESForm::GetById(aFormId))
        return static_cast<uint8_t>(pForm->formType);
    return 0;
}

bool SkyrimBridge::IsTwoHandedWeapon(uint32_t aFormId) const noexcept
{
    // Its equip slot covers both hands (BGSEquipSlot::Covers 23605), as AddEquippedObject (39192) fills them.
    ENGINE_FUNCTION(s_covers, 23605);
    const auto* pWeapon = Cast<TESObjectWEAP>(TESForm::GetById(aFormId));
    const auto& cObjects = DefaultObjectManager::Get();
    return pWeapon && pWeapon->equipSlot && s_covers(pWeapon->equipSlot, cObjects.leftEquipSlot) &&
           s_covers(pWeapon->equipSlot, cObjects.rightEquipSlot);
}

std::string SkyrimBridge::GetFormName(uint32_t aFormId) const noexcept
{
    if (const TESForm* pForm = TESForm::GetById(aFormId))
        return pForm->GetName();
    return {};
}

float SkyrimBridge::GetGlobalValue(uint32_t aFormId) const noexcept
{
    if (const TESGlobal* pGlobal = Cast<TESGlobal>(TESForm::GetById(aFormId)))
        return pGlobal->f;
    return 0.f;
}

void SkyrimBridge::SetGlobalValue(uint32_t aFormId, float aValue) noexcept
{
    Breadcrumbs::Record("SetGlobalValue", aFormId);
    if (TESGlobal* pGlobal = Cast<TESGlobal>(TESForm::GetById(aFormId)))
        pGlobal->f = aValue;
}

uint32_t SkyrimBridge::LookupCellByCoords(uint32_t aWorldSpaceFormId, int32_t aX, int32_t aY) const noexcept
{
    TESWorldSpace* pWS = Cast<TESWorldSpace>(TESForm::GetById(aWorldSpaceFormId));
    if (!pWS)
        return 0;
    const TESObjectCELL* pCell = pWS->LoadCell(aX, aY);
    return pCell ? pCell->formID : 0;
}

std::vector<IFormBridge::ModEntry> SkyrimBridge::GetLoadedMods() const noexcept
{
    std::vector<ModEntry> result;
    auto* cpModManager = ModManager::Get();
    if (!cpModManager)
        return result;

    for (auto* pMod : cpModManager->mods)
    {
        if (!pMod || !pMod->IsLoaded())
            continue;

        ModEntry entry;
        entry.Id = pMod->GetId();
        entry.IsLite = pMod->IsLite();
        entry.Filename = pMod->filename;
        result.push_back(std::move(entry));
    }

    return result;
}

bool SkyrimBridge::IsConcentrationSpell(uint32_t aFormId) const noexcept
{
    if (const SpellItem* pSpell = Cast<SpellItem>(TESForm::GetById(aFormId)))
        return pSpell->eCastingType == MagicSystem::CastingType::CONCENTRATION;
    return false;
}

bool SkyrimBridge::IsHealingSpell(uint32_t aFormId) const noexcept
{
    if (const SpellItem* pSpell = Cast<SpellItem>(TESForm::GetById(aFormId)))
        return pSpell->IsHealingSpell();
    return false;
}

bool SkyrimBridge::IsBuffSpell(uint32_t aFormId) const noexcept
{
    if (const MagicItem* pSpell = Cast<MagicItem>(TESForm::GetById(aFormId)))
        return pSpell->IsBuffSpell();
    return false;
}

bool SkyrimBridge::IsWardSpell(uint32_t aFormId) const noexcept
{
    if (const SpellItem* pSpell = Cast<SpellItem>(TESForm::GetById(aFormId)))
        return pSpell->IsWardSpell();
    return false;
}

bool SkyrimBridge::IsInvisibilitySpell(uint32_t aFormId) const noexcept
{
    if (const SpellItem* pSpell = Cast<SpellItem>(TESForm::GetById(aFormId)))
        return pSpell->IsInvisibilitySpell();
    return false;
}

bool SkyrimBridge::IsMagicItem(uint32_t aFormId) const noexcept
{
    return Cast<MagicItem>(TESForm::GetById(aFormId)) != nullptr;
}

bool SkyrimBridge::ObjectHasLock(uint32_t aObjectFormId) const noexcept
{
    if (const TESObjectREFR* pObj = GetRefr(aObjectFormId))
        return pObj->GetLock() != nullptr;
    return false;
}

bool SkyrimBridge::ObjectIsLocked(uint32_t aObjectFormId) const noexcept
{
    if (const TESObjectREFR* pObj = GetRefr(aObjectFormId))
        if (const Lock* pLock = pObj->GetLock())
            return pLock->IsLocked();
    return false;
}

uint8_t SkyrimBridge::GetObjectLockLevel(uint32_t aObjectFormId) const noexcept
{
    if (const TESObjectREFR* pObj = GetRefr(aObjectFormId))
        if (const Lock* pLock = pObj->GetLock())
            return pLock->lockLevel;
    return 0;
}

bool SkyrimBridge::SetObjectLock(uint32_t aObjectFormId, bool aLocked, uint8_t aLockLevel) noexcept
{
    Breadcrumbs::Record("SetObjectLock", aObjectFormId, static_cast<uint32_t>(aLocked));
    TESObjectREFR* pObj = GetRefr(aObjectFormId);
    if (!pObj)
        return false;

    Lock* pLock = pObj->GetLock();
    if (!pLock && aLocked)
    {
        pLock = pObj->CreateLock();
        if (!pLock)
        {
            spdlog::error("SkyrimBridge::SetObjectLock — failed to create lock for {:X}", aObjectFormId);
            return false;
        }
    }

    if (pLock)
    {
        pLock->lockLevel = aLockLevel;
        pLock->SetLock(aLocked);
    }

    return true;
}

uint8_t SkyrimBridge::GetObjectOpenState(uint32_t aObjectFormId) const noexcept
{
    if (TESObjectREFR* pObj = GetRefr(aObjectFormId))
        return static_cast<uint8_t>(pObj->GetOpenState());
    return 0;
}

bool SkyrimBridge::PoseObjectOpenState(uint32_t aObjectFormId) noexcept
{
    TESObjectREFR* pObject = GetRefr(aObjectFormId);
    if (!pObject || pObject->IsDeleted())
        return true;
    if (pObject->IsDisabled() || !pObject->GetNiNode())
        return false;
    ReferenceStates::PoseOpenState(*pObject);
    return true;
}

bool SkyrimBridge::IsObjectBaseFormType(uint32_t aObjectFormId, uint8_t aFormType) const noexcept
{
    if (const TESObjectREFR* pObj = GetRefr(aObjectFormId); pObj && pObj->baseForm)
        return static_cast<uint8_t>(pObj->baseForm->formType) == aFormType;
    return false;
}

Inventory SkyrimBridge::GetObjectInventory(uint32_t aObjectFormId) const noexcept
{
    if (const TESObjectREFR* pObj = GetRefr(aObjectFormId))
        return ItemCalls::GetInventory(*pObj);
    return {};
}

void SkyrimBridge::LaunchProjectile(uint32_t aShooterFormId, uint32_t aCellFormId,
                                     float aOriginX, float aOriginY, float aOriginZ,
                                     uint32_t aProjectileBaseId, uint32_t aWeaponId, uint32_t aAmmoId,
                                     uint32_t aSpellId, uint32_t aCastingSource,
                                     float aZAngle, float aXAngle, float aYAngle,
                                     int32_t aArea, float aPower, float aScale,
                                     bool aAlwaysHit, bool aNoDamageOutsideCombat, bool aAutoAim,
                                     bool /*aDeferInit*/, bool aForceConeOfFire,
                                     bool aUnkBool1, bool aUnkBool2) noexcept
{
    Breadcrumbs::Record("LaunchProjectile", aShooterFormId, aCellFormId);
    TESObjectCELL* pParentCell = Cast<TESObjectCELL>(TESForm::GetById(aCellFormId));
    if (!pParentCell)
    {
        spdlog::warn("SkyrimBridge::LaunchProjectile — invalid parent cell {:X}", aCellFormId);
        return;
    }

    TESObjectREFR* pShooter = Cast<TESObjectREFR>(TESForm::GetById(aShooterFormId));

    Projectile::LaunchData launchData{};
    launchData.pParentCell = pParentCell;
    launchData.pShooter = pShooter;
    launchData.Origin.x = aOriginX;
    launchData.Origin.y = aOriginY;
    launchData.Origin.z = aOriginZ;
    launchData.pProjectileBase = TESForm::GetById(aProjectileBaseId);
    launchData.pFromWeapon = Cast<TESObjectWEAP>(TESForm::GetById(aWeaponId));
    launchData.pFromAmmo = Cast<TESAmmo>(TESForm::GetById(aAmmoId));
    launchData.fZAngle = aZAngle;
    launchData.fXAngle = aXAngle;
    launchData.fYAngle = aYAngle;
    launchData.pSpell = Cast<MagicItem>(TESForm::GetById(aSpellId));
    launchData.eCastingSource = static_cast<MagicSystem::CastingSource>(aCastingSource);
    launchData.iArea = aArea;
    launchData.fPower = aPower;
    launchData.fScale = aScale;
    launchData.bAlwaysHit = aAlwaysHit;
    launchData.bNoDamageOutsideCombat = aNoDamageOutsideCombat;
    launchData.bAutoAim = aAutoAim;
    launchData.bForceConeOfFire = aForceConeOfFire;
    launchData.bUseOrigin = true; // always use origin to avoid desync
    launchData.bUnkBool1 = aUnkBool1;
    launchData.bUnkBool2 = aUnkBool2;

    BSPointerHandle<Projectile> result;
    CombatCalls::Launch(&result, launchData);
}

Inventory SkyrimBridge::GetActorEquipment(uint32_t aActorFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aActorFormId))
        return ItemCalls::GetEquipment(*pActor);
    return {};
}

void SkyrimBridge::ActorDropOrPickUpObject(uint32_t aActorFormId, const Inventory::Entry& aItem) noexcept
{
    Breadcrumbs::Record("ActorDropOrPickUpObject", aActorFormId);
    if (Actor* pActor = GetActor(aActorFormId))
        ItemCalls::DropOrPickUpObject(*pActor, aItem, nullptr, nullptr);
}

int32_t SkyrimBridge::TagStackInPlace(uint32_t aObjectFormId, uint32_t aItemFormId, const std::string& acName, int32_t aCount) noexcept
{
    TESObjectREFR* pHolder = GetRefr(aObjectFormId);
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(aItemFormId));
    return pHolder && pItem ? ::TagStackInPlace(*pHolder, *pItem, acName.c_str(), aCount) : 0;
}

void SkyrimBridge::ObjectAddOrRemoveItem(uint32_t aObjectFormId, const Inventory::Entry& aItem) noexcept
{
    Breadcrumbs::Record("ObjectAddOrRemoveItem", aObjectFormId);
    if (TESObjectREFR* pObj = GetRefr(aObjectFormId))
        ItemCalls::AddOrRemoveItem(*pObj, aItem);
}

void SkyrimBridge::SetCopyItemCount(const CopyActor& acCopy, const GameId& acItem, int32_t aCount, const std::vector<Inventory::Entry>& acStacks) noexcept
{
    Breadcrumbs::Record("SetCopyItemCount", acCopy.FormId());
    Actor* pActor = GetActor(acCopy.FormId());
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(ItemForm(acItem)));
    if (pActor && pItem)
        SetCarriedStacks(*pActor, *pItem, aCount, acStacks);
}

bool SkyrimBridge::ActorIsWearingBodyPiece(uint32_t aActorFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aActorFormId))
        return pActor->IsWearingBodyPiece();
    return false;
}

bool SkyrimBridge::ActorShouldWearBodyPiece(uint32_t aActorFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aActorFormId))
        return pActor->ShouldWearBodyPiece();
    return false;
}

void SkyrimBridge::ActorResetInventory(const OwnedActor& acActor, bool aBroadcast) noexcept
{
    Breadcrumbs::Record("ActorResetInventory", acActor.FormId(), static_cast<uint32_t>(aBroadcast));
    if (TESObjectREFR* pObj = GetRefr(acActor.FormId()))
        pObj->ResetInventory(aBroadcast);
}

void SkyrimBridge::ActorUnequipShout(const CopyActor& acCopy, uint32_t aShoutFormId) noexcept
{
    Breadcrumbs::Record("ActorUnequipShout", acCopy.FormId(), aShoutFormId);
    Actor* pActor = GetActor(acCopy.FormId());
    TESForm* pShout = TESForm::GetById(aShoutFormId);
    if (pActor && pShout)
        ItemCalls::UnEquipShout(*EquipManager::Get(), pActor, pShout);
}

void SkyrimBridge::ActorResetEquipment(const CopyActor& acCopy, const MagicEquipment& acMagic) noexcept
{
    if (auto* pActor = GetActor(acCopy.FormId()))
    {
        ItemCalls::UnEquipAll(*pActor);
        ItemCalls::SetMagicEquipment(*pActor, acMagic);
    }
}

void SkyrimBridge::ActorEquipItem(const CopyActor& acCopy, uint32_t aItemFormId,
                                    uint32_t aEquipSlotFormId, int32_t aCount) noexcept
{
    Breadcrumbs::Record("ActorEquipItem", acCopy.FormId(), aItemFormId);
    Actor* pActor = GetActor(acCopy.FormId());
    TESForm* pItem = TESForm::GetById(aItemFormId);
    TESForm* pSlot = aEquipSlotFormId ? TESForm::GetById(aEquipSlotFormId) : nullptr;
    if (pActor && pItem)
        ItemCalls::Equip(*EquipManager::Get(), pActor, pItem, nullptr, aCount, pSlot, false, true, false, false);
}

void SkyrimBridge::ActorWearStack(const OwnedActor& acActor, const Inventory::Entry& acStack) noexcept
{
    Actor* pActor = GetActor(acActor.FormId());
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(ItemForm(acStack.BaseId)));
    if (!pActor || !pItem)
        return;
    // 38894 with abForceEquip off: no ExtraCannotWear (16066), as Actor.EquipItem's default.
    ItemCalls::Equip(*EquipManager::Get(), pActor, pItem, FindNamedList(*pActor, *pItem, acStack.ExtraName), 1, nullptr, false, false, true, false);
}

void SkyrimBridge::ActorUnequipItem(const CopyActor& acCopy, uint32_t aItemFormId,
                                      uint32_t aEquipSlotFormId, int32_t aCount) noexcept
{
    Breadcrumbs::Record("ActorUnequipItem", acCopy.FormId(), aItemFormId);
    Actor* pActor = GetActor(acCopy.FormId());
    TESForm* pItem = TESForm::GetById(aItemFormId);
    TESForm* pSlot = aEquipSlotFormId ? TESForm::GetById(aEquipSlotFormId) : nullptr;
    if (pActor && pItem)
        ItemCalls::UnEquip(*EquipManager::Get(), pActor, pItem, nullptr, aCount, pSlot, false, true, false, false, nullptr);
}

bool SkyrimBridge::IsBoundWeaponSpell(uint32_t aFormId) const noexcept
{
    SpellItem* pSpell = Cast<SpellItem>(TESForm::GetById(aFormId));
    return pSpell ? pSpell->IsBoundWeaponSpell() : false;
}

void SkyrimBridge::AddMagicTargetEffect(const OwnedActor& acTarget, uint32_t aCasterFormId,
                                         uint32_t aSpellFormId, uint32_t aEffectFormId,
                                         float aMagnitude, bool aIsDualCasting,
                                         bool aApplyHealPerkBonus, bool aApplyStaminaPerkBonus) noexcept
{
    Breadcrumbs::Record("AddMagicTargetEffect", acTarget.FormId(), aCasterFormId);
    MagicItem* pSpell = Cast<MagicItem>(TESForm::GetById(aSpellFormId));
    if (!pSpell)
        return;
    EffectItem* pEffect = pSpell->GetEffect(aEffectFormId);
    if (!pEffect)
        return;

    Actor* pTarget = GetActor(acTarget.FormId());
    if (!pTarget)
        return;

    Actor* pCaster = aCasterFormId ? GetActor(aCasterFormId) : nullptr;

    // For slow effects, redirect to player
    if (pEffect->IsSlowEffect())
        pTarget = PlayerCharacter::Get();

    MagicTarget::AddTargetData data{};
    data.pCaster = pCaster;
    data.pSpell = pSpell;
    data.pEffectItem = pEffect;
    data.fMagnitude = aMagnitude;
    data.fUnkFloat1 = 1.0f;
    data.eCastingSource = MagicSystem::CastingSource::CASTING_SOURCE_COUNT;
    data.bDualCast = aIsDualCasting;

    MagicCalls::AddTarget(pTarget->magicTarget, data, aApplyHealPerkBonus, aApplyStaminaPerkBonus);
}

bool SkyrimBridge::IsLoadDoor(uint32_t aObjectFormId) const noexcept
{
    const TESObjectREFR* pObject = GetRefr(aObjectFormId);
    return pObject && pObject->baseForm && pObject->baseForm->formType == FormType::Door &&
           pObject->extraData.Contains(ExtraDataType::Teleport);
}
