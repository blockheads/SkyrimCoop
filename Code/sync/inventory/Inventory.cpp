#include <Messages/BodyMessages.h>
#include <Messages/CopyMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Bag.h>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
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

void Inventory::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice))
    {
        m_actor = *body;
        for (auto& [id, work] : m_objects)
        {
            if (CancelTap(work.step, m_actor))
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
        auto* work = Find(m_objects, id.subject);
        const auto* item = Find(m_view.objects, id.subject);
        if (ReleasePlacement(id.life, work, item, body->latest.action))
            work->placement = Placement::Free;
        return;
    }
    if (const auto* dress = MessageAs<NotifyDress>(aNotice))
    {
        if (StoryGarment(dress->item))
            m_clothes.push_back(dress->item);
    }
    else if (const auto* edit = MessageAs<NotifyAliasEdit>(aNotice))
    {
        if (ValidAliasEdit(*edit))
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
        const auto step = ReceiveHandPose(item, m_view.player, *pose);
        if (step == HandPoseStep::Ignore)
            return;
        item->pose = *pose;
        if (step == HandPoseStep::Place)
            m_objects[pose->object].placement = Placement::Pending;
    }
    else if (const auto* count = MessageAs<NotifyQuantity>(aNotice))
    {
        const auto step = ReceiveQuantity(*count);
        if (step == QuantityStep::Ignore)
            return;
        m_view.amounts[count->item] = count->count;
        if (step == QuantityStep::Mark)
            m_marks.insert(count->item);
        if (step == QuantityStep::Adjust)
            m_adjustments[count->item] = {};
    }
    else if (const auto* amount = MessageAs<NotifyAmount>(aNotice))
    {
        if (!RelativeQuantity(*amount))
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
    // Native work can replace the input gate. Observe it again before each dependent operation.
    const auto actions = [&] { return FrameInventory(apHost != nullptr, m_session.AcceptingInput()); };
    if (actions().hostAliases)
    {
        m_mirrors.clear(); // The host already moved the real list before publishing the receipt.
        apHost->BetweenFrames(*this);
    }
    PresentDrops(apHost);
    if (actions().mirror)
        MirrorAliases();
    PresentObjects();
    if (actions().edit)
        EditAliases();
    RefreshStacks();
    AdjustStacks();
    if (actions().dress)
        DressPlayer();
    if (auto* aliases = m_port.Aliases())
        std::erase_if(m_marks, [aliases](const StackKey& aItem) { return aliases->Mark(aItem); });
    m_presenting = false;
}

std::vector<Taken> Inventory::Complete(GameLoop, HostInventory* apHost)
{
    const bool readersFinished = m_readersFinished.exchange(false);
    // A source may appear inside the same native call that found a holder unavailable.
    const auto appeared = m_appeared.Drain();
    std::vector<Taken> committed;
    if (apHost)
        committed = apHost->Complete(readersFinished, m_changed, appeared);
    for (auto& [id, mirror] : m_mirrors)
        mirror.step = WakeAlias(mirror.step, mirror.move, readersFinished, m_changed, appeared);
    SendMotion();
    WakeObjects(readersFinished, appeared);
    if (readersFinished)
        for (auto& [key, adjustment] : m_adjustments)
            adjustment.waiting = false;
    return committed;
}
} // namespace Coop
