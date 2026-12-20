#pragma once

#include <Components/BaseFormComponent.h>

struct TESLeveledList : BaseFormComponent
{
    struct LEVELED_OBJECT
    {
        TESForm* pForm;
        uint16_t count;
        uint16_t level;
        uint32_t padC;
        void* pItemExtra;
    };

    // CommonLibSSE-NG CALCED_OBJECT and BSScrapArray.
    struct Rolled
    {
        TESForm* form;
        int32_t count;
        uint32_t pad0C;
        uint8_t extra[0x18];
    };
    struct Roll
    {
        void* heap{};
        Rolled* data{};
        uint32_t capacity{};
        uint32_t pad14{};
        uint32_t size{};
    };

    LEVELED_OBJECT* pLeveledListA; // this array has count at offset -8
    uint8_t unk10[0x28 - 0x10];
};

static_assert(sizeof(TESLeveledList) == 0x28);
static_assert(sizeof(TESLeveledList::Rolled) == 0x28);
static_assert(offsetof(TESLeveledList::Roll, data) == 0x8 && offsetof(TESLeveledList::Roll, size) == 0x18);
