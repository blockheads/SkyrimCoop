#pragma once

#include "ExtraData/ExtraData.h"

// A stored package's data (ExtraDataList::SetPackageData 11902): null leaves an empty entry, which a save skips.
struct ExtraPackageData : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::PackageData;

    void* data; // TESPackageData*
};

static_assert(offsetof(ExtraPackageData, data) == 0x10);
static_assert(sizeof(ExtraPackageData) == 0x18);
