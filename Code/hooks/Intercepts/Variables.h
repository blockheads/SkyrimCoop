#pragma once
#include <cstdint>

struct Script;
struct TESGlobal;

namespace Hooks
{
struct VariableCallbacks
{
    void (*wrote)(const TESGlobal*);
    void (*assigned)(Script*, uint32_t, uint32_t, bool, bool);
};

void SetVariableCallbacks(VariableCallbacks aCallbacks);
} // namespace Hooks
