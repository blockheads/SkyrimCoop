#pragma once

#include <Forms/TESForm.h>
#include <Misc/BSString.h>

struct TESGlobal : TESForm
{
    // Record flag: Papyrus refuses to set it (GlobalVariable.SetValue, 55923).
    static constexpr uint32_t kConstant = 0x40;

    [[nodiscard]] bool IsConstant() const noexcept { return (formFlags & kConstant) != 0; }

    BSString editorId;
    uint8_t valueType;
    uint8_t pad[3];
    union
    {
        uint32_t i;
        float f;
    };
};

static_assert(offsetof(TESGlobal, editorId) == 0x20);
static_assert(offsetof(TESGlobal, f) == 0x34);
