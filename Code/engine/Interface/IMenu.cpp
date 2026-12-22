
#include <Interface/IMenu.h>
#include <Interface/Menus/LockpickingMenu.h>
#include <VersionDb.h>

void IMenu::ClearFlag(uint32_t auiFlag)
{
    uiMenuFlags &= ~auiFlag;
}

TESObjectREFR*& LockpickingMenu::Target() noexcept
{
    POINTER_SKYRIMSE(TESObjectREFR*, target, 406271);
    return *target.Get();
}
