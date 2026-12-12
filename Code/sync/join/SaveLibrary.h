#pragma once
#include <deque>
#include <join/SaveTransfer.h>
#include <join/SaveTypes.h>
#include <span>

namespace Coop
{
// World data and other plugins only. Character selection is always new, including on a cache hit.
[[nodiscard]] SharedImage ShareWorld(const NativeSave& aFiles);

struct PreparedWorld
{
    SharedImage image;
    SaveTransfer::Stream stream;
};
[[nodiscard]] PreparedWorld PrepareWorld(const NativeSave& aFiles, const SharedImage& aBase = {});

// Retain at most 16 recent images and 256 MiB of their plain bytes in this process. Active transfers can
// still own an evicted image. The native save directory never contains files from this library.
class SaveLibrary
{
  public:
    void Keep(SharedImage aImage);
    [[nodiscard]] std::vector<std::string> Held() const;
    [[nodiscard]] SharedImage Base(std::string_view aWanted, std::span<const std::string> aHeld) const;
    [[nodiscard]] SharedImage Verified(std::string_view aId);
    void Forget(std::string_view aId);

  private:
    std::deque<SharedImage> m_recent;
    size_t m_bytes{};
};
} // namespace Coop
