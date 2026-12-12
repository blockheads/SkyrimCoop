#pragma once
#include <game/NetworkGame.h>

namespace Coop
{
// The real link with either a fixed peer account or two already loaded fixture worlds.
class LocalSession final : public NetworkGame
{
  public:
    LocalSession(GamePorts aPorts, LocalInstall aInstall, uint64_t aPeer);
    LocalSession(GamePorts aPorts, const std::string& aOrder, const Bag& aBag);
    [[nodiscard]] const std::map<std::string, uint64_t>& SentBytes() const
    {
        return m_bytes;
    }

  private:
    void Sent(bool aRequest, std::string_view aBytes) override;
    std::map<std::string, uint64_t> m_bytes;
};
} // namespace Coop
