#pragma once
#include <future>
#include <string>
#include <tools/PartyTypes.h>
#include <vector>

namespace Coop
{
class Game;
class NetworkGame;
struct PacketView;
namespace Runtime
{
void ObserveTraffic(const PacketView& aPacket);
[[nodiscard]] std::vector<std::string> Performance(const NetworkGame* apNetwork);

class Reports
{
  public:
    // The frame takes a snapshot and receives the resulting local path. The writer never owns the game.
    [[nodiscard]] std::string Start(ReportJob aJob, Game* apGame);
    [[nodiscard]] std::string Poll();
    [[nodiscard]] bool Busy() const
    {
        return m_writer.valid();
    }

  private:
    std::future<std::string> m_writer;
};
} // namespace Runtime
} // namespace Coop
