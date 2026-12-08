#pragma once

#include "ExtraData/ExtraData.h"

struct ExtraWorn : BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::Worn;
};

static_assert(sizeof(ExtraWorn) == 0x10);
