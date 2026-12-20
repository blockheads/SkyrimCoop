#pragma once

#include "Forms/TESBoundObject.h"
#include "Forms/TESLeveledList.h"

struct TESLevItem : TESBoundObject, TESLeveledList
{
};

static_assert(sizeof(TESLevItem) == 0x58);
