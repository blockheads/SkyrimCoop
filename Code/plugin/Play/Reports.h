#pragma once
#include <future>
#include <string>
#include <tools/PartyTypes.h>

namespace Coop
{
class Game;
struct PacketView;
namespace Runtime
{
void ObserveTraffic(const PacketView& aPacket);
[[nodiscard]] std::string Performance();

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
