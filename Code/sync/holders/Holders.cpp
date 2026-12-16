#include <Messages/CopyMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <holders/Holders.h>
#include <holders/HostHolders.h>
#include <holders/rules/Menu.h>
#include <utility>

namespace Coop
{
std::optional<HolderTarget> CreatedContainers::Resolve(HolderId aHolder) const
{
    if (aHolder.birth == ActionId{})
        return {};
    const ObjectId id{static_cast<uint32_t>(aHolder.object), aHolder.birth};
    return CreatedTarget(id, here(id));
}

void Holders::Use(HolderInput aInput)
{
    if (m_pPort && m_session.AcceptingInput())
        m_inputs.push_back(std::move(aInput));
}

void Holders::Changed(uint32_t aForm)
{
    if (m_pPort && aForm)
        m_changed.insert(aForm);
}

void Holders::RequestList(ActorLife aViewer, const std::optional<HolderTarget>& aTarget,
                          std::shared_ptr<HolderList> aList, bool aBarter)
{
    const auto change = ChangeMenu(m_open, aTarget, aList != nullptr, aBarter);
    if (change.evict && m_open)
        m_replicas.erase(m_open->id);
    CloseMenu();
    if (change.send)
    {
        HolderRequest open{aViewer, aTarget ? aTarget->id : HolderId{}, ++m_press};
        if (change.shop)
        {
            open.barter.emplace();
            m_opening = open.press;
        }
        else if (change.waitList)
            m_pendingList = open.press;
        m_session.Send(MessageFrom<RequestHolder>(open));
    }
    m_open = aTarget;
    m_list = std::move(aList);
}

void Holders::RefuseList(Reason aReason)
{
    if (m_gift && GiftList(m_list ? m_list->gift : 0, m_gift))
        m_gift->step = GiftStep::StockRefused;
    else
        m_refusal = aReason;
}

void Holders::InterruptMenus(GameLoop, ActorLife aViewer)
{
    m_inputs.clear();
    m_speech.clear(); // Accepted replies have already moved their practice to m_earned.
    // A request to open can still be in flight. The ordinary ordered close retires it too.
    RequestList(aViewer, {}, {}, false);
}

void Holders::CloseMenu()
{
    if (m_list)
        m_list->ready = false;
    m_pendingList = 0;
    m_unmatched = 0;
    m_submitted.reset();
    m_list.reset();
    m_open.reset();
    CloseShop();
}

void Holders::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    if (const auto* offer = MessageAs<NotifyGiftMenu>(aNotice))
        GiftNotice(*offer);
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice); body && NewHolderLife(aView.local, *body))
    {
        if (std::ranges::any_of(m_inputs, [](const HolderInput& aInput) {
                return LostSelection(aInput.move, aInput.unreadable);
            }))
            m_refusal = Reason::Ineligible;
        m_inputs.clear();
        CloseMenu();
    }
    if (const auto* refusal = MessageAs<NotifyUnavailable>(aNotice); refusal && FromHolderMenu(*refusal, m_open))
        RefuseList(refusal->reason);
    const auto retire = [&](const HolderRemoval& aPlan) {
        if (aPlan.retire)
        {
            m_replicas.erase(*aPlan.retire);
            std::erase_if(m_bindings, [&](const auto& aRow) { return aRow.holder == *aPlan.retire; });
        }
        if (aPlan.close)
            CloseMenu();
    };
    if (const auto* gone = MessageAs<NotifyRetireActor>(aNotice))
        retire(RetireHolder({gone->actor, gone->life}, m_open));
    if (const auto* object = MessageAs<NotifyObjectState>(aNotice); m_pPort && object)
    {
        const auto plan = ChestChange(*object, aView, m_open);
        if (plan.refresh)
            m_births.insert(object->id);
        if (plan.close)
            m_refusal = Reason::Gone;
        retire(plan);
    }
    ShopNotice(aNotice, aView);
    if (aView.here == aView.host || !m_pPort)
        return;
    if (const auto* binding = MessageAs<NotifyHolderBinding>(aNotice); binding && ValidBinding(*binding))
        m_bindings.push_back(*binding);
    if (const auto* reply = MessageAs<NotifyHolderOpened>(aNotice); reply && m_open && m_pendingList)
    {
        const auto* row = Find(m_replicas, m_open->id);
        if (row && AnswersList(m_pendingList, *reply, row->contents.revision))
            m_pendingList = 0;
    }
    if (const auto* contents = MessageAs<NotifyHolderContents>(aNotice); contents && ValidContents(*contents))
    {
        if (!ShowContents(contents->holder, m_open, aView))
            return;
        auto& row = m_replicas[contents->holder];
        // A reopen after a local reset can reuse the same revision.
        if (AcceptList(row.contents.revision, contents->revision))
        {
            row.contents = *contents;
            row.dirty = true;
            if (ListedHolder(m_list != nullptr, m_open, contents->holder))
                m_list->ready = false;
        }
    }
}

void Holders::Send(const CopyView& aView, std::span<const ActorSource> aSources, const CreatedContainers& aCreated)
{
    while (!m_inputs.empty())
    {
        const auto& input = m_inputs.front();
        auto target = ResolveMenuHolder(input.menu, aView, aSources);
        if (!input.menu.actor && input.menu.form >= 0xff000000)
        {
            const auto id = aCreated.shared(input.menu.form);
            target = CreatedTarget(id, aCreated.here(id));
        }
        auto plan = PlanMenu(input.menu, input.unreadable, input.move, input.barter.has_value(),
                             target, m_open, m_opening, m_revision);
        if (plan.step == HolderMenuStep::Read && plan.target)
            plan = ResolveOpening(*plan.target, m_pPort->Read(*plan.target));
        switch (plan.step)
        {
        case HolderMenuStep::Wait:
        case HolderMenuStep::Read:
            return;
        case HolderMenuStep::Open:
            RequestList(aView.local, plan.target, input.list, input.barter.has_value());
            if (m_list && !m_open)
                m_refusal = Reason::Gone;
            break;
        case HolderMenuStep::Gone:
            m_refusal = Reason::Gone;
            break;
        case HolderMenuStep::Refuse:
            m_refusal = Reason::TransferFailed;
            break;
        case HolderMenuStep::Stale:
            m_shopRefusal = Reason::StaleOffer;
            break;
        case HolderMenuStep::Gift:
        case HolderMenuStep::Barter:
        case HolderMenuStep::Submit: {
            if (!plan.target)
                break;
            HolderRequest press{aView.local, plan.target->id, ++m_press, input.move, input.barter};
            if (plan.step == HolderMenuStep::Gift && m_gift)
                press.gift = m_gift->offer.ticket;
            if (plan.step == HolderMenuStep::Barter && press.barter)
            {
                press.barter->revision = m_revision;
                m_speech.emplace(press.press, input.speech);
            }
            m_session.Send(MessageFrom<RequestHolder>(press));
            break;
        }
        }
        m_inputs.pop_front();
    }
}

void Holders::Present(const CopyView& aView, const CreatedContainers& aCreated)
{
    for (auto& [id, row] : m_replicas)
    {
        if (!VisibleHolder(id, m_chest, m_open, aView))
            continue;
        auto target = id.life == LifeId{} ? (m_chest ? m_chest : m_open) : LocalTarget(id, aView);
        if (id.birth != ActionId{})
            target = aCreated.Resolve(id);
        const auto step = PlanReplica(id, target, row.dirty, row.binding, target && m_changed.contains(target->form),
                                      m_open, m_list != nullptr, m_pendingList);
        if (step == ReplicaStep::Skip || !target)
            continue;
        if (m_list && (step == ReplicaStep::Listed || step == ReplicaStep::Pending))
            m_list->ready = false;
        if (step == ReplicaStep::Pending)
        {
            row.dirty = true;
            continue;
        }
        row.binding = target->copy;
        Reconcile(row, *target, step == ReplicaStep::Listed);
    }
    std::erase_if(m_replicas, [&](const auto& aRow) {
        return ForgetHolder(aRow.first, m_chest, m_open, aView, aRow.second.dirty);
    });
}

void Holders::Reconcile(Replica& aRow, HolderTarget aTarget, bool aListed)
{
    auto seen = PrepareReplica(aTarget.id) ? m_pPort->PrepareHolder(aTarget) : m_pPort->Read(aTarget);
    auto step = BeginReconcile(seen, aTarget, aListed, m_open);
    aRow.dirty = false;
    if (seen)
        aTarget.handle = seen->handle;
    unsigned edits = 0;
    while (step == ReconcileStep::Edit && seen)
    {
        const auto edit = NextHolderEdit(*seen, aRow.contents.items);
        step = ContinueReconcile(edit, aListed, m_submitted, edits);
        if (step != ReconcileStep::Edit || !edit)
            break;
        auto after = m_pPort->Change(aTarget, *edit);
        ++edits;
        const auto result = ResolveReconcile(*edit, aListed, *seen, after);
        if (result.remember)
            m_submitted = edit;
        step = result.step;
        aRow.dirty = result.dirty;
        seen = std::move(after);
    }
    if (step == ReconcileStep::Retry)
        aRow.dirty = true;
    if (step == ReconcileStep::Refuse)
        RefuseList(Reason::Gone);
    if (step == ReconcileStep::Check && seen && m_list)
        CheckList(aRow, aTarget, *seen);
}

void Holders::CheckList(Replica& aRow, const HolderTarget& aTarget, const HolderRead& aSeen)
{
    const auto check = CheckLoot(aTarget.id, aSeen, aRow.contents.items, m_unmatched);
    m_unmatched = check.attempts;
    aRow.dirty = check.retry;
    if (!check.attempts)
        m_submitted.reset();
    if (check.report)
    {
        m_pPort->UnmatchedLoot(aTarget, *check.report);
        if (!check.ready)
            RefuseList(Reason::Gone);
    }
    m_list->ready = check.ready;
}

ItemId Holders::PresentBinding(const CopyView& aView, const CreatedContainers& aCreated)
{
    const bool playing = m_session.AcceptingInput();
    // A late actor blocks only its own list. Preserve store and buyback order for each binding.
    std::set<SubjectId> waiting;
    for (auto it = m_bindings.begin(); it != m_bindings.end(); ++it)
    {
        if (!TryBinding(playing, !waiting.insert(it->move.stack.item.alias).second))
            continue;
        const auto target = it->holder.birth == ActionId{} ? LocalTarget(it->holder, aView)
                                                           : aCreated.Resolve(it->holder);
        if (!target)
            continue;
        const auto edit = BindingEdit(it->move);
        const auto after = m_pPort->Change(*target, edit);
        const auto bound = BoundResult(it->move, after);
        if (!bound)
            return {};
        // Only a wait before submission can retry the move. The bag reports the actual result.
        m_bindings.erase(it);
        return *bound;
    }
    return {};
}

ItemId Holders::BetweenFrames(GameLoop aLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                              HostHolders* apHost, const CreatedContainers& aCreated, uint64_t aNow)
{
    if (!m_pPort)
        return {};
    Send(aView, aSources, aCreated);
    if (apHost)
    {
        for (const auto id : m_births)
            apHost->Created(aLoop, id, aCreated.here(id));
        m_births.clear();
        apHost->Refresh(aLoop, m_changed);
    }
    else
        Present(aView, aCreated);
    const auto finish = FinishMenu(m_inputs.size());
    if (finish.showGift)
        ShowGift(aView, aSources, aNow);
    m_changed.clear();
    for (const auto earned : m_earned)
        m_pPort->EarnSpeech(earned);
    m_earned.clear();
    // A notification can trigger another callback. Read each refusal immediately before use.
    for (const auto notice : finish.notices)
    {
        auto& pending = notice == MenuNotice::Barter ? m_shopRefusal : m_refusal;
        if (const auto reason = std::exchange(pending, {}))
            m_pPort->Notify(notice == MenuNotice::Barter ? BarterRefusal(*reason) : HolderRefusal(*reason));
    }
    return PresentBinding(aView, aCreated);
}
} // namespace Coop
