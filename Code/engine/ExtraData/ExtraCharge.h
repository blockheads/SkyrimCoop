#pragma once

#include "ExtraData/ExtraData.h"

struct ExtraCharge : BSExtraData
{
    static constexpr auto eExtraData = ExtraDataType::Charge;

    float fCharge{};
};

static_assert(sizeof(ExtraCharge) == 0x18);
