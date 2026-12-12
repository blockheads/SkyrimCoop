#pragma once
#include <Functions/Core.h>

struct Script;
struct TESGlobal;

namespace Hooks
{
struct VariableCallbacks
{
    void (*wrote)(const TESGlobal*, float);
    bool (*operation)(void*, Script*, uint32_t, TESObjectREFR*, uint32_t*, uint32_t, uint32_t*, uint32_t, bool, bool,
                      Engine::SignatureOf<23329>*);
};

void SetVariableCallbacks(VariableCallbacks aCallbacks);
} // namespace Hooks
