#pragma once

#include "Forms/TESForm.h"

struct TESObjectREFR;
struct TESQuest;
struct TESTopicInfo;

// A dialogue topic (CommonLibSSE-NG TESTopic): only what building a menu option needs.
struct TESTopic : TESForm
{
    // The line the speaker says to the player for it, as AddTopic (35303) asks (25544): its quest running, the
    // first line whose conditions pass (a random one of them for a random topic), none said within its reset hours.
    TESTopicInfo* LineFor(TESObjectREFR* apSpeaker, TESObjectREFR* apPlayer) noexcept;

    uint8_t unk20[0x30 - 0x20]{}; // 20, TESFullName
    uint8_t topicFlags{};         // 30, DIALOGUE_DATA: bit 0, do all before repeating (25544)
    uint8_t unk31[0x40 - 0x31]{}; // 31, type, subtype, branch
    TESQuest* ownerQuest{};       // 40
    TESTopicInfo** topicInfos{};  // 48, its lines
    uint32_t numTopicInfos{};     // 50
};

static_assert(offsetof(TESTopic, topicFlags) == 0x30); // CommonLib data.topicFlags
static_assert(offsetof(TESTopic, ownerQuest) == 0x40);
static_assert(offsetof(TESTopic, topicInfos) == 0x48);
static_assert(offsetof(TESTopic, numTopicInfos) == 0x50);
