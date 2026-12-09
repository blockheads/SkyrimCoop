#pragma once

struct Actor;
struct MenuTopicManager;
struct SubtitleManager;
struct TESObjectREFR;
struct TESTopicInfo;

// Our dialogue calls on engine objects (future hooks/dialogue). Each lives beside the hook it passes.
namespace DialogueCalls
{
// The voice file played, past our hook: not sent (ActorHooks/Speech.cpp, 37542).
void SpeakSound(Actor& aActor, const char* pFile);
// A subtitle shown past our hook: not sent (Misc/SubtitleManager.cpp, 52626). aForceDisplay: shown at any distance,
// not only within fMaxSubtitleDistance.
void ShowSubtitle(SubtitleManager& aManager, TESObjectREFR* apSpeaker, const char* apSubtitleText, TESTopicInfo* apTopicInfo,
                  bool aForceDisplay = false) noexcept;
// Whether there is an option to show (35267, as the menu asks before filling its list), the picked node unchanged
// (DialogueMenuPolicy).
[[nodiscard]] bool HasOptions(MenuTopicManager& aManager) noexcept;
} // namespace DialogueCalls
