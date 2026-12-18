#pragma once

#include "Components/TESCondition.h"
#include "Forms/TESForm.h"

struct TESTopic;

// One line of a topic (CommonLibSSE-NG TESTopicInfo): said when its conditions pass.
struct TESTopicInfo : TESForm
{
    enum : uint16_t
    {
        kSayOnce = 1 << 2,      // TOPIC_INFO_DATA::kSayOnce
        kInfoRefusal = 1 << 4,  // TOPIC_INFO_DATA::kInfoRefusal: never marked said
        kInvisibleContinue = 1 << 6, // xEdit's name: once said, the engine says its first choice itself (35285)
    };

    TESTopic* parentTopic{};   // 20
    TESTopicInfo* dataInfo{};  // 28
    TESCondition objConditions; // 30, held here: 25615 passes its address to 29889
    uint16_t infoIndex{};      // 38
    bool saidOnce{};           // 3A, said here (a kSayOnce line is not said again)
    uint8_t favorLevel{};      // 3B
    uint16_t flags{};          // 3C, TOPIC_INFO_DATA
    uint16_t timeUntilReset{}; // 3E, not 0: not said again to the player within its reset hours
    uint32_t fileOffset{};     // 40, its record in its plugin: the responses are read from there (GetResponseList 25626)

    // One response of the line (TESTopicInfo::ResponseData): its text and the next one.
    struct ResponseData
    {
        uint8_t unk00[0x28];
        const char* text;    // 28
        uint8_t unk30[0x40 - 0x30];
        ResponseData* next;  // 40
    };
};

static_assert(offsetof(TESTopicInfo, parentTopic) == 0x20);
static_assert(offsetof(TESTopicInfo, objConditions) == 0x30);
static_assert(offsetof(TESTopicInfo, saidOnce) == 0x3A);
static_assert(offsetof(TESTopicInfo, flags) == 0x3C);
static_assert(offsetof(TESTopicInfo, timeUntilReset) == 0x3E);
static_assert(offsetof(TESTopicInfo, fileOffset) == 0x40);
static_assert(offsetof(TESTopicInfo::ResponseData, text) == 0x28 && offsetof(TESTopicInfo::ResponseData, next) == 0x40);
