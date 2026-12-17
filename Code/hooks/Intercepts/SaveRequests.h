#pragma once

#include <SaveInvocation.h>

namespace Hooks
{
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
