#pragma once

#include <cstdint>

// Each live ActiveEffect's embedded visuals controller (+0x08) and its magic effect's form id, kept by our hooks while
// the effect is alive: a ProcessLists walk names a reference effect's effect by its controller pointer alone, never
// reading it (StopHitEffectsVisitor 34116 clears it, and the destructor frees it, outside the list's lock).
namespace DrawnEffects
{
void Record(const void* apController, uint32_t aEffectId) noexcept;
void Forget(const void* apController) noexcept;
// 0 when not recorded (another controller kind, or an effect already stopping).
uint32_t Find(const void* apController) noexcept;
} // namespace DrawnEffects
