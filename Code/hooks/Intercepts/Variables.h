#pragma once
#include <Functions/Core.h>
#include <Functions/Interface.h>

struct Script;
struct TESGlobal;

namespace Hooks
{
struct VariableCallbacks
{
    void (*wrote)(const TESGlobal*, float);
    void (*points)(StatsMenu*, int32_t, Engine::SignatureOf<52538>*);
    bool (*operation)(void*, Script*, uint32_t, TESObjectREFR*, uint32_t*, uint32_t, uint32_t*, uint32_t, bool, bool,
                      Engine::SignatureOf<23329>*);
};

void SetVariableCallbacks(VariableCallbacks aCallbacks);
} // namespace Hooks
