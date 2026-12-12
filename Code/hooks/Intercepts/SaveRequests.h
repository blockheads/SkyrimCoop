#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace Hooks
{
using SaveRecords = std::shared_ptr<const std::string>;

enum class SaveCall : uint8_t
{
    Manual,
    Console,
    Autosave,
    Quicksave,
    QueueAutosave,
    QueueQuicksave,
    Load,
    QueuedLoad
};

struct SavePermission
{
    enum Step : uint8_t
    {
        Refuse,
        Forward,
        Write,
        Defer,
        Cancel
    } step{};
    uint64_t world{};
    SaveRecords records{};
};

// 22940 passes a stack name and ignores the save result.
struct DeferredSave
{
    uint64_t world;
    uint32_t outputStats;
    std::string name;
};

enum class DeferredSaveResult : uint8_t
{
    Cancelled,
    Refused,
    Failed,
    Saved
};

struct SaveRequestCallbacks
{
    // Read one publication. The name is borrowed only for matching Scratch. No UI or gameplay calls here.
    SavePermission (*permission)(SaveCall, const char* apName, std::optional<uint64_t> aDeferredWorld);
    void (*refused)(SaveCall, uint64_t aWorld); // Post only. Never called on replay.
    bool (*defer)(DeferredSave);
};

// Install once before enabling the hooks. Drain only between frames, after publishing the new records.
void SetSaveRequestCallbacks(SaveRequestCallbacks aCallbacks);
[[nodiscard]] DeferredSaveResult RunDeferredSave(const DeferredSave& aSave);
// Read in SKSE's synchronous saving callback. Empty outside a Write call.
[[nodiscard]] SaveRecords SavingRecords();
} // namespace Hooks
