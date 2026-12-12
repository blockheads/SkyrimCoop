#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Objects.h>
#include <inventory/rules/Take.h>
#include <utility>

namespace Coop
{
Inventory::Inventory(Session& aSession, InventoryPort& aPort, ActorLife aActor)
    : m_session(aSession), m_port(aPort), m_actor(aActor), m_view{aSession.World(), aSession.Local()}
{
}

void Inventory::Publish(GameLoop)
{
    if (!std::exchange(m_dirty, false))
        return;
    m_published.store(std::make_shared<const InventoryView>(m_view));
}

void Inventory::TradeAt(const Stock& aOffer, Side aSide)
{
    const auto price = aSide == Side::Buy ? aOffer.buy : aOffer.sell;
    m_session.Send(MessageFrom<RequestTrade>({m_actor, aOffer.merchant, aOffer.item, aOffer.revision, price, aSide}));
}

void Inventory::TakeAlias(SubjectId aSource, SubjectId aStack)
{
    m_session.Send(MessageFrom<RequestAlias>({m_actor, aSource, aStack}));
}

void Inventory::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice))
    {
        m_actor = *body;
        for (auto& [id, work] : m_objects)
        {
            if (const auto actor = PendingTap(work.step); actor && *actor != m_actor)
            {
                work.step = {};
                work.waiting = false;
            }
        }
        return;
    }
    if (const auto* offer = MessageAs<NotifyStock>(aNotice))
        m_view.offers[{offer->merchant, offer->item}] = *offer;
    else if (const auto* list = MessageAs<NotifyAlias>(aNotice))
        m_view.aliases[list->stack] = *list;
    else if (const auto* moved = MessageAs<NotifyAliasMoved>(aNotice))
        m_view.lastMove = *moved;
    else if (const auto* loose = MessageAs<NotifyLooseItem>(aNotice))
        OnObject(*loose);
    else if (const auto* taken = MessageAs<NotifyTaken>(aNotice))
        OnTaken(*taken);
    else if (const auto* refusal = MessageAs<NotifyUnavailable>(aNotice))
        Refused(*refusal);
    else if (const auto* pose = MessageAs<NotifyPose>(aNotice))
    {
        auto* item = Find(m_view.objects, pose->object);
        if (!item || !item->grip || !AcceptPose(item, item->grip->writer, *pose))
            return;
        item->pose = *pose;
        if (item->grip->writer != m_view.player)
            m_objects[pose->object].placement = Placement::Pending;
    }
    else if (const auto* count = MessageAs<NotifyQuantity>(aNotice))
    {
        if (!count->item.WellFormed() || count->count < 0)
            return;
        m_view.amounts[count->item] = count->count;
        m_adjustments[count->item] = {};
    }
    else if (const auto* amount = MessageAs<NotifyAmount>(aNotice))
    {
        if (!amount->item.WellFormed())
            return;
        auto& total = m_view.amounts[amount->item];
        const auto next = ApplyAmount(total, amount->delta);
        if (!next)
            return;
        auto [row, inserted] = m_adjustments.try_emplace(amount->item, PendingAdjustment{total});
        row->second.waiting = false;
        total = *next;
    }
    else
        return;
    m_dirty = true;
}

void Inventory::Appeared(WorldId aWorld, SubjectId aObject)
{
    if (aWorld == m_view.world)
        m_appeared.Post(aObject);
}

void Inventory::ReadersFinished()
{
    m_readersFinished = true;
}

void Inventory::BetweenFrames(GameLoop, HostInventory* apHost, uint64_t aNow)
{
    m_presenting = true;
    ObserveHand(aNow);
    for (auto it = m_readbacks.begin(); it != m_readbacks.end();)
    {
        const auto base = it->first;
        ++it;
        ReadBack(base);
    }
    if (apHost)
        apHost->BetweenFrames(*this);
    PresentObjects();
    RefreshStacks();
    AdjustStacks();
    m_presenting = false;
}

AliasObservation Inventory::Transfer(const AliasWork& aWork)
{
    auto* aliases = m_port.Aliases();
    if (!aliases)
        return {aWork.move, AliasAccess::Cancelled};
    if (aWork.operation == AliasOperation::Move)
        m_echo = Amount{StackKey{aWork.move.list.item}, 1};
    const auto result = aliases->Transfer(aWork);
    m_echo.reset();
    return result;
}

void Inventory::Complete(GameLoop, HostInventory* apHost)
{
    const bool readersFinished = m_readersFinished.exchange(false);
    if (apHost)
        apHost->Complete(readersFinished);
    SendMotion();
    WakeObjects(readersFinished);
    if (readersFinished)
        for (auto& [key, adjustment] : m_adjustments)
            adjustment.waiting = false;
}
} // namespace Coop
