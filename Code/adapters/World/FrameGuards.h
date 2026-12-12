#pragma once
#include <Functions/Core.h>
#include <optional>

namespace Coop::Native
{
void PositionEmitter(BSXAudio2GameSound* apSound, const NiPoint3* apPosition, Engine::SignatureOf<68007>* apReal);
[[nodiscard]] uint32_t MaxPhysicsSteps();
void StepPhysics(float aSeconds, bool aComplex, std::optional<float> aStep, Engine::SignatureOf<77850>* apReal);
void ChangePortalGraph(ShadowSceneNode* apScene, void* apGraph, Engine::SignatureOf<106385>* apReal);
} // namespace Coop::Native
