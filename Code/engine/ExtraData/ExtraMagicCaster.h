#pragma once
#include <ExtraData/ExtraData.h>
#include <Magic/MagicCaster.h>

// 19710 returns the MagicCaster subobject. Its reference and blamed actor are
// separate, even for a script casting from a freshly created activator.
struct ExtraMagicCaster : BSExtraData
{
    MagicCaster caster;
    TESObjectREFR* source;
    uint32_t blame;
};
static_assert(offsetof(ExtraMagicCaster, caster) == 0x10);
static_assert(offsetof(ExtraMagicCaster, caster) + offsetof(MagicCaster, pCurrentSpell) == 0x38);
static_assert(offsetof(ExtraMagicCaster, source) == 0x58);
static_assert(offsetof(ExtraMagicCaster, blame) == 0x60);
static_assert(sizeof(ExtraMagicCaster) == 0x68);
