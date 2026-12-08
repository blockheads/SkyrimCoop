#pragma once

#include <Misc/BSFixedString.h>
#include <NoCopyMove.h>

struct TESIdleForm;

struct ActionOutput
{
    ActionOutput();
    ~ActionOutput() { Release(); }
    NO_COPY_MOVE(ActionOutput);

    void Release();

    BSFixedString eventName;       // 28
    BSFixedString targetEventName; // 30
    int result{0};                    // 38
    TESIdleForm* targetIdleForm{nullptr};   // 40
    TESIdleForm* idleForm{nullptr};         // 48
    uint32_t unk1{0};
};
