#pragma once
#include <join/SaveLibrary.h>
#include <join/SaveTypes.h>
#include <memory>

namespace Coop
{
struct SaveAccess;
[[nodiscard]] std::shared_ptr<const std::string> WriteParty(const SaveAccess& aAccess);
[[nodiscard]] std::string WriteRecords(const WorldSave& aWorld);
[[nodiscard]] std::optional<WorldSave> ReadRecords(std::string_view aBytes);
[[nodiscard]] std::optional<WorldSave> ReadRecords(const NativeSave& aFiles);
struct PrivateImage
{
    SharedImage world;
    std::string records;

    // The file worker can finish before SKSE reports the record it actually loaded.
    [[nodiscard]] SharedImage Match(const std::string* apRecords) const;
};
[[nodiscard]] PrivateImage ReadOrdinaryImage(const NativeSave& aFiles);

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
