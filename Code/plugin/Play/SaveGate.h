#pragma once
#include <adapters/Saves/Scratch.h>
#include <join/SavePublication.h>

namespace Coop::Runtime
{
// Call Begin before changing a world. A missing or unsettled host record blocks the write.
void WatchSaveRequests();
void BeginSaves(SaveMode aMode, uint64_t aWorld);
void PublishSaves(std::shared_ptr<const std::string> aRecords);
[[nodiscard]] SavePublication::View Access();
void DrainSaves();
[[nodiscard]] std::shared_ptr<const std::string> PinnedRecords();
void RecordWritten(bool aWritten);

[[nodiscard]] std::optional<NativeSave> TakePrivate(Native::Scratch& aSlot,
                                                    std::shared_ptr<const std::string> aRecords);
[[nodiscard]] bool LoadPrivate(Native::Scratch& aSlot, const NativeSave& aFiles);
} // namespace Coop::Runtime
