#include <PlayerCharacter.h>
#include <Forms/BGSHeadPart.h>
#include <Forms/TESNPC.h>

#include <IFormFactory.h>

#include <FormState.h>
#include <SaveLoad.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>

TESForm* TESForm::GetById(const uint32_t aId)
{
    ENGINE_FUNCTION(getFormById, 14617);

    return getFormById.Get()(aId);
}

void TESForm::SetSkipSaveFlag(bool aSet) noexcept
{
    if (aSet)
    {
        // Every in-game flag (upstream): keeps a copy out of the save. Which bit does it is not traced.
        inGameFormFlags = 0xFFFF;
    }
    /*const uint32_t flag = 1 << 14;

    if (aSet)
        flags |= flag;
    else
        flags &= ~flag;*/
}

namespace
{
// Its entry in the change records (internalGetChangeFlags 35503); false for none.
// NOLINTNEXTLINE(misc-const-correctness): 35503 fills it
bool ReadChangeEntry(uint32_t aFormId, TESForm::ChangeFlags& aEntry) noexcept
{
    ENGINE_FUNCTION(internalGetChangeFlags, 35503);

    return internalGetChangeFlags(BGSSaveLoadGame::Get()->saveLoadChanges, aFormId, aEntry);
}
} // namespace

uint32_t TESForm::GetChangeFlags() const noexcept
{
    ChangeFlags changeFlags;
    return ReadChangeEntry(formID, changeFlags) ? changeFlags.flags : 0;
}

bool TESForm::HasStoredChanges() const noexcept
{
    ChangeFlags changeFlags;
    return ReadChangeEntry(formID, changeFlags) && changeFlags.storedBuffer != 0;
}

BGSHeadPart* TESNPC::GetCurrentHeadPart(uint32_t aType)
{
    ENGINE_FUNCTION(HasOverlays, 24790);
    ENGINE_FUNCTION(GetBaseOverlays, 24791);
    ENGINE_FUNCTION(GetNumBaseOverlays, 24792);

    if (!HasOverlays(this))
        return GetHeadPart(aType);

    BGSHeadPart* const* pOverlays = GetBaseOverlays(this);
    const uint32_t cCount = GetNumBaseOverlays(this);
    for (uint32_t i = 0; pOverlays && i < cCount; ++i)
        if (pOverlays[i] && pOverlays[i]->type == aType)
            return pOverlays[i];
    return nullptr;
}

BGSHeadPart* TESNPC::GetHeadPart(uint32_t aType)
{
    if (headparts)
    {
        for (auto i = 0; i < headpartsCount; ++i)
        {
            if (headparts[i] && headparts[i]->type == aType)
                return headparts[i];
        }
    }

    return nullptr;
}
