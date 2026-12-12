#pragma once
#include <join/SaveTransfer.h>
#include <join/SaveTypes.h>
#include <memory>

namespace Coop
{
struct SaveAccess;
[[nodiscard]] std::shared_ptr<const std::string> WriteParty(const SaveAccess& aAccess);
[[nodiscard]] std::string WriteRecords(const WorldSave& aWorld);
[[nodiscard]] std::optional<WorldSave> ReadRecords(std::string_view aBytes);
[[nodiscard]] std::optional<WorldSave> ReadRecords(const NativeSave& aFiles);
[[nodiscard]] std::optional<SaveTransfer::Stream> PrepareImage(const NativeSave& aFiles, const WorldSave& aGuest);
[[nodiscard]] std::optional<NativeSave> OpenImage(const SaveTransfer::Stream& aStream, const EntryStatus& aExpected);
} // namespace Coop
