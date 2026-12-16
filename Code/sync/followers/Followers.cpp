#include <Messages/CopyMessages.h>
#include <Messages/FollowerMessages.h>
#include <core/Lookup.h>
#include <followers/Followers.h>

namespace Coop
{
void Followers::Press(ActorLife aPlayer, ActorLife aTarget)
{
    if (m_session.AcceptingInput() && aPlayer != ActorLife{} && aTarget != ActorLife{})
        m_session.Send(MessageFrom<RequestFollowerPress>({aPlayer, aTarget, ++m_number}));
}

const PartyFollower* Followers::FindMember(ActorLife aBody) const
{
    const auto* current = Find(m_members, aBody.actor);
    return current && current->body == aBody ? current : nullptr;
}

void Followers::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* update = MessageAs<NotifyFollower>(aNotice))
    {
        if (update->member)
        {
            m_members[update->body.actor] = *update;
            if (m_port)
                m_port->Track(update->body, true);
        }
        else
            Remove(update->body);
    }
    if (const auto* gone = MessageAs<NotifyRetireActor>(aNotice))
        Remove(*gone);
}

void Followers::Remove(ActorLife aBody)
{
    if (!FindMember(aBody))
        return;
    m_members.erase(aBody.actor);
    if (m_port)
        m_port->Track(aBody, false);
}
} // namespace Coop
