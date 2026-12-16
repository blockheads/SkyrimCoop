#include <party/Activities.h>
#include <party/rules/Activities.h>

namespace Coop
{
std::optional<Claim> Activities::Use(ActorLife aBody) const
{
    const auto it = m_roles.find({aBody.actor, aBody.life});
    if (it == m_roles.end())
        return {};
    return it->second;
}

bool Activities::Start(const ActorFacts& aFirst, Role aFirstRole, const ActorFacts& aSecond, Role aSecondRole,
                       ActionId aAction)
{
    if (!CanStartTogether(aFirst, aSecond) || Use(aFirst.body) || Use(aSecond.body) || aAction == ActionId{})
        return false;
    m_roles[{aFirst.body.actor, aFirst.body.life}] = {aFirstRole, aAction};
    m_roles[{aSecond.body.actor, aSecond.body.life}] = {aSecondRole, aAction};
    return true;
}

bool Activities::Hold(ActorLife aBody, Claim aUse)
{
    return aUse.action != ActionId{} && m_roles.try_emplace({aBody.actor, aBody.life}, aUse).second;
}

void Activities::Release(ActorLife aBody, ActionId aAction)
{
    const auto it = m_roles.find({aBody.actor, aBody.life});
    if (it != m_roles.end() && it->second.action == aAction)
        m_roles.erase(it);
}
} // namespace Coop
