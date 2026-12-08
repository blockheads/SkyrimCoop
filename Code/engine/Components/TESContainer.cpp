#include "Components/TESContainer.h"
#include <VersionDb.h>
#include <Functions/Forms.h>

int64_t TESContainer::GetItemCount(TESForm* apItem) const noexcept
{
    // (container, item): the item's count among the base container's entries.
    ENGINE_FUNCTION(s_getItemCount, 14529);

    return s_getItemCount(this, apItem);
}
