#pragma once
#include <Functions/Core.h>
#include <Functions/References.h>

namespace Coop::Native
{
void PositionEmitter(BSXAudio2GameSound* apSound, const NiPoint3* apPosition, Engine::SignatureOf<68007>* apReal);
void SetPhysicsStep(float aSeconds);
void ClearStaleRooms();
void UpdateReplayDelays(TESObjectREFR* apReference, Engine::SignatureOf<20122>* apReal);
} // namespace Coop::Native
