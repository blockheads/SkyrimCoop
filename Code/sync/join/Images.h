#pragma once
#include <cstddef>
#include <join/SaveLibrary.h>
#include <join/SaveTypes.h>
#include <join/rules/CoSaveFiles.h>
#include <memory>

namespace Coop
{
struct SaveAccess;

struct PartyWrite
{
    std::shared_ptr<const std::string> bytes; // Empty if even the aged party without positions cannot be written.
    bool omittedPositions{}; // The size limit forced a return to the prior set or to no positions.
};

[[nodiscard]] PartyWrite WriteParty(const SaveAccess& aAccess, size_t aLimit = kMaxCoSaveRecordSize);
[[nodiscard]] std::string WriteRecords(const WorldSave& aWorld);
[[nodiscard]] std::optional<WorldSave> ReadRecords(std::string_view aBytes);
[[nodiscard]] std::optional<WorldSave> ReadRecords(const NativeSave& aFiles);
struct PrivateImage
{
    SharedImage world;
    std::string records;
};
struct OpenedImage
{
    NativeSave files;
    SharedImage shared;
    bool reused{};
};

[[nodiscard]] std::optional<SaveTransfer::Stream> PrepareImage(const PrivateImage& aTarget, const SharedImage& aBase);
[[nodiscard]] std::optional<OpenedImage> OpenImage(const SaveTransfer::Stream& aStream, const SharedImage& aBase);
[[nodiscard]] DecodedWorld OpenWorld(const SaveTransfer::Stream& aStream, const SharedImage& aBase);
} // namespace Coop
