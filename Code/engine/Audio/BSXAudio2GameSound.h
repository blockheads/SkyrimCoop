#pragma once

#include <cstddef>
#include <cstdint>

// A playing sound on the XAudio2 platform (CommonLibSSE-NG BSXAudio2GameSound; 1.7.104 vtable 0x141a21110).
struct BSXAudio2GameSound
{
    void* vftable;               // 000
    uint8_t pad008[0x40 - 0x08]; // 008
    uint32_t resourceFile;       // 040: its file's hash
    uint8_t pad044[0x4C - 0x44]; // 044
    uint32_t soundId;            // 04C
    uint8_t pad050[0x220 - 0x50];
};
static_assert(offsetof(BSXAudio2GameSound, resourceFile) == 0x40);
static_assert(offsetof(BSXAudio2GameSound, soundId) == 0x4C);
static_assert(sizeof(BSXAudio2GameSound) == 0x220);
