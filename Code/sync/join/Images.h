#pragma once
#include <join/SaveTransfer.h>
#include <join/SaveTypes.h>

namespace Coop
{
[[nodiscard]] std::string WriteRecords(const WorldSave& aWorld);
[[nodiscard]] std::optional<WorldSave> ReadRecords(std::string_view aBytes);
[[nodiscard]] std::optional<SaveTransfer::Stream> PrepareImage(const std::string& aGame, const WorldSave& aGuest);
[[nodiscard]] std::optional<NativeSave> OpenImage(const SaveTransfer::Stream& aStream, const EntryStatus& aExpected);
} // namespace Coop
