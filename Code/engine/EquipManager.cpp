#include <Interface/ItemMenuWatch.h>
#include <EquipManager.h>
#include <References.h>
#include <ExtraData/ExtraContainerChanges.h>



#include <Forms/TESAmmo.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <DefaultObjectManager.h>
#include <Functions/Core.h>
#include <Forms/BGSEquipSlot.h>

EquipManager* EquipManager::Get() noexcept
{
    POINTER_SKYRIMSE(EquipManager*, s_singleton, 400636);

    return *s_singleton.Get();
}
