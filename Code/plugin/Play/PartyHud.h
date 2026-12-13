#pragma once
#include <Play/Reports.h>
#include <Ui/Presentation.h>
#include <tools/PartyTypes.h>

namespace Coop
{
class NetworkGame;
namespace Runtime
{
// One history per visit. Receipt times survive HUD refreshes.
class PartyHud
{
  public:
    void Clear();
    [[nodiscard]] bool FinishReports()
    {
        static_cast<void>(m_reports.Poll());
        return !m_reports.Busy();
    }
    void Say(std::string_view aMessage);
    // Returns actions for the Steam owner. Only the chosen panel can consume picker input.
    [[nodiscard]] std::vector<ChatCommand> Draw(const NetworkGame* apNetwork, const JoinPanel& aPanel,
                                                std::vector<Ui::Intent>& aMenu);

  private:
    Reports m_reports;
    std::vector<Ui::ChatEntry> m_recent;
};
} // namespace Runtime
} // namespace Coop
