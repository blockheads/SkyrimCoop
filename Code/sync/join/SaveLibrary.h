#pragma once
#include <deque>
#include <join/SaveTransfer.h>
#include <join/SaveTypes.h>
#include <span>

namespace Coop
{
using SharedImage = std::shared_ptr<const SaveTransfer::Image>;

// World data and other plugins only. Character selection is always new, including on a cache hit.
[[nodiscard]] SharedImage ShareWorld(const NativeSave& aFiles);

struct PreparedWorld
{
    SharedImage image;
    SaveTransfer::Stream stream;
};
[[nodiscard]] PreparedWorld PrepareWorld(const NativeSave& aFiles);

// Scoped to this game process. The host keeps candidate bases and the guest keeps verified received worlds.
// A transfer holds a strong reference until completion, even if its base falls out of the recent list.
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
