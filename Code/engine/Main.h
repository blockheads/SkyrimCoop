#pragma once

#include <cstddef>
#include <cstdint>

// The engine's main object (CommonLibSSE RE::Main, singleton 403449). freezeTime skips the world's update in
// Main::Update (36564): calendar, sky, the player, ProcessLists, projectiles, TES; the VM update (ours) still runs.
struct Main
{
    static Main* Get() noexcept;

    uint8_t pad0[0x10];
    bool quitGame;        // 0x10: WinMain's loop (36544) ends after the frame that sees it
    uint8_t pad11[0x3];
    bool onIdle;          // 0x14: CommonLibSSE-NG RE::Main::onIdle (zero before the main loop; 16128 checks it)
    uint8_t pad15;
    bool freezeTime;      // 0x16
    bool freezeNextFrame; // 0x17
};
static_assert(offsetof(Main, quitGame) == 0x10);
static_assert(offsetof(Main, onIdle) == 0x14);
static_assert(offsetof(Main, freezeTime) == 0x16);
static_assert(offsetof(Main, freezeNextFrame) == 0x17);
