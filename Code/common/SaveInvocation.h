#pragma once

#include <cstdint>
#include <optional>
#include <string>

struct BGSSaveLoadManager;

namespace Hooks
{
enum class SaveCall : uint8_t
{
    Manual,
    Console,
    Journal,
    Autosave,
    Quicksave,
    QueueAutosave,
    QueueQuicksave,
    Load,
    QueuedLoad
};

// Borrowed during the intercepted call. Only device 2 supplies a name we can read.
struct SaveInvocation
{
    BGSSaveLoadManager* manager{};
    int32_t device{};
    uint32_t outputStats{};
    const char* name{};
    std::optional<uint64_t> overwriteTime; // Journal row identity, only at the outer 35533 boundary.

    [[nodiscard]] const char* FileName() const;
    [[nodiscard]] bool Run() const;
};

struct DeferredSave
{
    DeferredSave(uint64_t aWorld, SaveCall aCall, const SaveInvocation& aSave)
        : world(aWorld), call(aCall), outputStats(aSave.outputStats), overwriteTime(aSave.overwriteTime)
    {
        if (aSave.name)
            name.emplace(aSave.name);
    }

    [[nodiscard]] SaveInvocation Replay(BGSSaveLoadManager* apManager) const
    {
        // A null name asks Skyrim to generate one. An empty string does not.
        return {apManager, 2, outputStats, name ? name->c_str() : nullptr, overwriteTime};
    }

    uint64_t world;
    SaveCall call;
    uint32_t outputStats;
    std::optional<std::string> name;
    std::optional<uint64_t> overwriteTime;
};

} // namespace Hooks
