#include <Forms/TESObjectCELL.h>
#include <ExtraData/ExtraOwnership.h>
#include <FormChangeRows.h>
#include <TESObjectREFR.h>
#include <VersionDb.h>

std::vector<TESObjectREFR*> TESObjectCELL::GetRefsByFormTypes(const std::vector<FormType>& aFormTypes) const noexcept
{
    std::vector<TESObjectREFR*> references{};

    if (!refData.refArray)
        return references;

    for (uint32_t i = 0; i < refData.capacity; i++)
    {
        TESObjectREFR* pRef = refData.refArray[i].Get();
        if (!pRef)
            continue;

        for (FormType formType : aFormTypes)
        {
            if (pRef->baseForm->formType == formType)
                references.push_back(pRef);
        }
    }

    return references;
}

bool TESObjectCELL::GetGrid(int32_t& aX, int32_t& aY) const noexcept
{
    struct ExteriorData
    {
        int32_t cellX;
        int32_t cellY;
    };
    const auto* pExterior = reinterpret_cast<const ExteriorData*>(cellData);
    if (IsInterior() || !pExterior)
        return false;
    aX = pExterior->cellX;
    aY = pExterior->cellY;
    return true;
}

std::vector<TESObjectREFR*> TESObjectCELL::GetReferences() noexcept
{
    std::vector<TESObjectREFR*> references;
    lock.Lock();
    if (refData.refArray)
        for (uint32_t i = 0; i < refData.capacity; ++i)
            if (TESObjectREFR* pRef = refData.refArray[i].Get())
                references.push_back(pRef);
    lock.Unlock();
    return references;
}

TESForm* TESObjectCELL::GetOwner() const noexcept
{
    const auto* pOwnership = static_cast<ExtraOwnership*>(extraData.GetByType(ExtraDataType::Ownership));
    return pOwnership ? pOwnership->owner : nullptr;
}

void TESObjectCELL::SetOwner(TESForm* apOwner) noexcept
{
    extraData.SetOwner(apOwner);
}

void* TESObjectCELL::GetbhkWorld() noexcept
{
    using TGetWorld = void*(TESObjectCELL*);
    POINTER_SKYRIMSE(TGetWorld, s_getWorld, 18995);
    return s_getWorld(this);
}

uint16_t TESObjectCELL::GetSavedFlags() const noexcept
{
    return static_cast<uint16_t>((cellFlags[0] | cellFlags[1] << 8) & FormChangeRows::cCellSavedFlags);
}

void TESObjectCELL::SetSavedFlags(uint16_t aFlags) noexcept
{
    // Public 19014, its owner's door unlocked 19015, warn to leave 19017: (cell, on), each records change flag 2.
    using TSetFlag = void(TESObjectCELL*, bool);
    POINTER_SKYRIMSE(TSetFlag, s_setPublic, 19014);
    POINTER_SKYRIMSE(TSetFlag, s_setOwnerDoorUnlocked, 19015);
    POINTER_SKYRIMSE(TSetFlag, s_setWarnToLeave, 19017);
    const uint16_t cHere = GetSavedFlags();
    if ((cHere ^ aFlags) & 0x20)
        s_setPublic(this, (aFlags & 0x20) != 0);
    if ((cHere ^ aFlags) & 0x40)
        s_setOwnerDoorUnlocked(this, (aFlags & 0x40) != 0);
    if ((cHere ^ aFlags) & 0x200)
        s_setWarnToLeave(this, (aFlags & 0x200) != 0);
}

bool TESObjectCELL::IsTrespassing(Actor* apActor) noexcept
{
    using TIsTrespassing = bool(TESObjectCELL*, Actor*);
    POINTER_SKYRIMSE(TIsTrespassing, s_isTrespassing, 18909);
    return s_isTrespassing(this, apActor);
}
