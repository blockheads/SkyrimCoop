#pragma once
#include <Functions/Core.h>

namespace Coop::Native
{
void PositionEmitter(BSXAudio2GameSound* apSound, const NiPoint3* apPosition, Engine::SignatureOf<68007>* apReal);
[[nodiscard]] uint32_t MaxPhysicsSteps();
void SetPhysicsStep(float aSeconds);
void ClearStaleRooms();
} // namespace Coop::Native
