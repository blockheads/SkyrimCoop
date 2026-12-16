#include <ExtraData/ExtraContainerChanges.h>

#include <TESObjectREFR.h>

#include <atomic>
#include <VersionDb.h>
#include <Functions/Core.h>

ExtraDataList* ExtraContainerChanges::Entry::GetFavoriteList() noexcept
{
    ENGINE_FUNCTION(s_favoriteList, 15998);
    return s_favoriteList(this);
}

void ExtraContainerChanges::Data::SetFavorite(Entry* apEntry, ExtraDataList* apList) noexcept
{
    ENGINE_FUNCTION(s_setFavorite, 16098);
    s_setFavorite(this, apEntry, apList);
}
