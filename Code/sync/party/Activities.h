#pragma once
#include <map>
#include <party/ActivityTypes.h>

namespace Coop
{
// Only the host's serial handlers mutate these roles. A later life never inherits an earlier one's hold.
class Activities
{
  public:
    [[nodiscard]] std::optional<Claim> Use(ActorLife aBody) const;
    [[nodiscard]] bool Start(const ActorFacts& aFirst, Role aFirstRole, const ActorFacts& aSecond, Role aSecondRole,
                             ActionId aAction);
    [[nodiscard]] bool Hold(ActorLife aBody, Claim aUse);
    void Release(ActorLife aBody, ActionId aAction);

  private:
    std::map<std::pair<SubjectId, LifeId>, Claim> m_roles;
};
} // namespace Coop
