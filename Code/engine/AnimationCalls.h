#pragma once

#include <string>

struct TESObjectREFR;

// Our animation calls on engine objects (future hooks/animation).
namespace AnimationCalls
{
bool LoadAnimationGraphState(const TESObjectREFR& acReference, const std::string& acState) noexcept;
// That state's actor state words alone: a copy whose graph is its stream's.
bool LoadGraphStateFlags(const TESObjectREFR& acReference, const std::string& acState) noexcept;
} // namespace AnimationCalls
