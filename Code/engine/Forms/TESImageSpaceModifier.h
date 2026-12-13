#pragma once

#include <Forms/TESForm.h>

// Prefix of DNAM read by ImageSpaceModifierInstanceForm::IsFinished (18566).
struct TESImageSpaceModifier : TESForm
{
    bool animated{};
    uint8_t pad21[3]{};
    float duration{};
};

static_assert(offsetof(TESImageSpaceModifier, animated) == 0x20);
static_assert(offsetof(TESImageSpaceModifier, duration) == 0x24);
