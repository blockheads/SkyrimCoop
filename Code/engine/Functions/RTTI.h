#pragma once

// RTTI: the engine's dynamic cast, apart so RTTI.h (in the client PCH) pulls in no other table (EngineFunction.h).
#include <EngineFunction.h>

ENGINE_SIGNATURE(109689, void*(const void* acpThis, uint32_t a1, const void* acpBaseRTTI, const void* acpTargetRTTI, uint32_t a4)); // RTDynamicCast
