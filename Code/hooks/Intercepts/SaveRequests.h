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
    Autosave,
    Quicksave,
    QueueAutosave,
    QueueQuicksave,
    Load,
    QueuedLoad
};

// Borrowed for the duration of 35727. Only device 2 supplies a name we can read.
struct SaveInvocation
{
    BGSSaveLoadManager* manager;
    int32_t device;
    uint32_t outputStats;
    const char* name;

    [[nodiscard]] const char* FileName() const;
    [[nodiscard]] bool Run() const;
};

struct DeferredSave
{
    uint64_t world;
    uint32_t outputStats;
    std::string name;
};

struct SaveRequestCallbacks
{
    bool (*save)(SaveCall, const SaveInvocation&, std::optional<uint64_t> aDeferredWorld);
    void (*created)(uintptr_t aFile, const char* apName, bool aTemporary, int32_t aDevice);
    void (*written)(uintptr_t aFile);
    bool (*forward)(SaveCall, const char* apName); // Load or native queue request.
};

// Install once before enabling the hooks. Replay between frames through the same save callback.
void SetSaveRequestCallbacks(SaveRequestCallbacks aCallbacks);
void RunDeferredSave(const DeferredSave& aSave);
} // namespace Hooks
