#include <WorldCalls.h>
#include <BaseChange.h>
#include <world/LockRow.h>
#include <Animation/TESActionData.h>

void WorldCalls::SetBaseObject(TESObjectREFR& aReference, TESBoundObject* apBase) noexcept
{
    // Actor's override (37466) also sets its race from the new NPC base.
    aReference.SetBaseForm(apBase);
    // A temporary base is never recorded, and an older record goes (BaseChange.h).
    if (apBase && RecordsBaseChange(apBase->formID))
        aReference.MarkChanged(aReference.CHANGE_REFR_BASEOBJECT);
    else
        aReference.UnsetChanged(aReference.CHANGE_REFR_BASEOBJECT);
    if (!aReference.GetNiNode() || aReference.IsDisabled())
        return;
    // The 3D is the old base's.
    aReference.Reload3D();
}

bool WorldCalls::SetLockState(TESObjectREFR& aReference, bool aLocked, uint8_t aLockLevel) noexcept
{
    Lock* pLock = aReference.GetLock();
    // Keep ExtraLock when carrying a nonzero lock level unlocked (Cmd_Unlock / LockpickingMenu 51968).
    if (!pLock && LockRow::NeedsExtraLock(aLocked, aLockLevel))
        pLock = aReference.CreateLock();
    if (!pLock)
        return !aLocked;
    pLock->lockLevel = aLockLevel;
    pLock->SetLock(aLocked);
    WorldCalls::LockChange(aReference); // AddLockChange (19512) past our hook
    return true;
}
