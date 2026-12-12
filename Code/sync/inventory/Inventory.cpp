#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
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
    if (const auto* body = MessageAs<NotifyBodyTrack>(aNotice))
    {
        // The hand may have opened while this model was unloaded. Never replay
        // an old release over the flight or rest supplied by physics.
        const auto id = body->latest.id;
        if (id.life != LifeId{})
            return;
        auto* work = Find(m_objects, id.subject);
        const auto* item = Find(m_view.objects, id.subject);
        if (work && work->placement != Placement::None && item && !item->grip && body->latest.action > item->pose.action)
            work->placement = Placement::Free;
        return;
    }
    if (const auto* offer = MessageAs<NotifyStock>(aNotice))
        m_view.offers[{offer->merchant, offer->item}] = *offer;
    else if (const auto* list = MessageAs<NotifyAlias>(aNotice))
    {
        if (NewlyHeld(Find(m_view.aliases, list->stack), *list))
            Mirror(*list);
        m_view.aliases[list->stack] = *list;
    }
    else if (const auto* dress = MessageAs<NotifyDress>(aNotice))
    {
        if (dress->item != ItemId{} && dress->item < ItemId{0xff000000})
            m_clothes.push_back(dress->item);
    }
    else if (const auto* edit = MessageAs<NotifyAliasEdit>(aNotice))
    {
        if (edit->before.alias != SubjectId{} && edit->before.WellFormed())
            m_edits.push_back(*edit);
    }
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
        if (count->item.HasBinding())
        {
            if (count->count)
                m_marks.insert(count->item);
        }
        else
            m_adjustments[count->item] = {};
    }
    else if (const auto* amount = MessageAs<NotifyAmount>(aNotice))
    {
        if (!amount->item.WellFormed() || amount->item.HasBinding())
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
    {
        m_mirrors.clear(); // The host already moved the real list before publishing the receipt.
        apHost->BetweenFrames(*this);
    }
    PresentDrops(apHost);
    if (!apHost && m_session.AcceptingInput())
        MirrorAliases();
    PresentObjects();
    if (m_session.AcceptingInput())
        EditAliases();
    RefreshStacks();
    AdjustStacks();
    if (m_session.AcceptingInput())
        DressPlayer();
    if (auto* aliases = m_port.Aliases())
        std::erase_if(m_marks, [aliases](const StackKey& aItem) { return aliases->Mark(aItem); });
    m_presenting = false;
}

void Inventory::Complete(GameLoop, HostInventory* apHost)
{
    const bool readersFinished = m_readersFinished.exchange(false);
    // A source may appear inside the same native call that found a holder unavailable.
    const auto appeared = m_appeared.Drain();
    if (apHost)
        apHost->Complete(readersFinished, m_changed, appeared);
    for (auto& [id, mirror] : m_mirrors)
        if ((mirror.step == AliasStep::WaitForReaders && readersFinished) ||
            (mirror.step == AliasStep::WaitForHolders && HoldersChanged(mirror.move, m_changed, appeared)))
            mirror.step = AliasStep::Ready;
    SendMotion();
    WakeObjects(readersFinished, appeared);
    if (readersFinished)
        for (auto& [key, adjustment] : m_adjustments)
            adjustment.waiting = false;
}
} // namespace Coop
