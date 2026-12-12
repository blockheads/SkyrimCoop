#pragma once
#include <Ui/Presentation.h>
#include <tools/PartyTypes.h>

namespace Coop
{
class Game;
namespace Runtime
{
// One history per visit. Receipt times survive HUD refreshes.
class PartyHud
{
  public:
    void Clear();
    void Say(std::string_view aMessage);
    // Returns actions for the Steam owner. Only the chosen panel can consume picker input.
    [[nodiscard]] std::vector<ChatCommand> Draw(Game* apGame, const JoinPanel& aPanel, std::vector<Ui::Intent>& aMenu);

  private:
    std::vector<Ui::ChatEntry> m_recent;
};
} // namespace Runtime
} // namespace Coop
