#pragma once
#include <Forms/TESBoundObject.h>

struct BGSExplosion;
// CommonLibSSE-NG BGSProjectile::data (+0x80), explosionType (+0x30).
// 1.7.104 launch sites 0x1407F9A4D and 0x1407FA531, docs/re/systems/projectiles.md.
struct BGSProjectile : TESBoundObject
{
    uint8_t pad30[0xB0 - sizeof(TESBoundObject)]{};
    BGSExplosion* explosionType{};
};
static_assert(offsetof(BGSProjectile, explosionType) == 0xB0);
