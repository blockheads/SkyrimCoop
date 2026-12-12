#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace Hooks
{
// An owned device-2 request. A null name asks Skyrim to generate one.
struct DeferredSave
{
    uint64_t world;
    uint32_t outputStats;
    std::optional<std::string> name;
};

struct SaveRequestCallbacks
{
    // Consult published state only. An allowed save gets the current world's lifetime token, including in solo play.
    std::optional<uint64_t> (*allowSave)(bool aAutosave);
    bool (*allowLoad)(bool aDirect); // Only a direct load can have the Journal's pending fade.
    bool (*defer)(DeferredSave);
    bool (*scratch)(); // Thread-local, only around the transfer's own synchronous call.
};

void SetSaveRequestCallbacks(SaveRequestCallbacks aCallbacks);
// Consume once between frames. Returns Skyrim's result, or false if permission or the world changed.
[[nodiscard]] bool RunDeferredSave(const DeferredSave& aSave);
} // namespace Hooks
