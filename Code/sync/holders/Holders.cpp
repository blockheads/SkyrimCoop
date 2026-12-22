#include <Messages/CopyMessages.h>
#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <holders/Holders.h>
#include <holders/HostHolders.h>
#include <holders/rules/Transfer.h>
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

void Holders::Rolled(uint32_t aForm)
{
    if (m_pPort && aForm)
        m_rolls.insert(aForm);
}

void Holders::RequestList(ActorLife aViewer, const std::optional<HolderTarget>& aTarget,
                          std::shared_ptr<HolderList> aList, bool aBarter)
{
    const bool closing = m_open.has_value();
    if (m_open && m_open->id.life == LifeId{})
        m_replicas.erase(m_open->id);
    if (m_took && aTarget && aTarget->id != m_took->id)
        m_took.reset();
    if (aTarget)
        m_rolled.erase(aTarget->id); // Opening reads the host's list.
    CloseMenu();
    if (closing || aTarget)
    {
        HolderRequest open{aViewer, aTarget ? aTarget->id : HolderId{}, ++m_press};
        if (aTarget && aBarter)
        {
            open.barter.emplace();
            m_opening = open.press;
        }
        else if (aTarget && aList)
            m_pendingList = open.press;
        m_session.Send(MessageFrom<RequestHolder>(open));
    }
    m_open = aTarget;
    m_list = std::move(aList);
}

void Holders::RefuseList(Reason aReason)
{
    if (m_list && m_list->gift && m_gift && m_list->gift == m_gift->offer.ticket)
        m_gift->step = GiftStep::StockRefused;
    else
        m_refusal = aReason;
}

void Holders::InterruptMenus(GameLoop, ActorLife aViewer)
{
    m_inputs.clear();
    m_speech.clear(); // Accepted replies have already moved their practice to m_earned.
    m_took.reset();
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
    if (const auto* body = MessageAs<NotifyPlayerLife>(aNotice); body && aView.local != *body)
    {
        if (std::ranges::any_of(m_inputs, [](const HolderInput& aInput) { return aInput.move || aInput.unreadable; }))
            m_refusal = Reason::Ineligible;
        m_inputs.clear();
        CloseMenu();
    }
    if (const auto* refusal = MessageAs<NotifyUnavailable>(aNotice); refusal && FromHolderMenu(*refusal, m_open))
        RefuseList(refusal->reason);
    if (const auto* gone = MessageAs<NotifyRetireActor>(aNotice))
    {
        const HolderId id{gone->actor, gone->life};
        m_replicas.erase(id);
        std::erase_if(m_bindings, [id](const auto& aRow) { return aRow.holder == id; });
        if (m_open && m_open->id == id)
            CloseMenu();
    }
    if (const auto* object = MessageAs<NotifyObjectState>(aNotice); m_pPort && object && object->id.birth != ActionId{})
    {
        const bool gone = (object->fields & ObjectFlags) && object->state.flags.deleted;
        // A saved chest comes with its contents. Seed only a new roll and retire its watch on deletion.
        if (aView.here == aView.host && (gone || (!object->snap && (object->fields & ObjectCreate))))
            m_births.insert(object->id);
        if (gone)
        {
            const HolderId id{SubjectId{object->id.form}, {}, object->id.birth};
            m_replicas.erase(id);
            std::erase_if(m_bindings, [id](const auto& aRow) { return aRow.holder == id; });
            if (m_open && m_open->id == id)
            {
                m_refusal = Reason::Gone;
                CloseMenu();
            }
        }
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
    const auto* roll = MessageAs<NotifyHolderRoll>(aNotice);
    if (roll && ValidContents(*roll) && roll->holder.life == LifeId{} && roll->holder.birth == ActionId{})
        m_rolled.insert(roll->holder);
    else
        roll = nullptr;
    const HolderContents* contents = roll;
    if (!contents)
        contents = MessageAs<NotifyHolderContents>(aNotice);
    if (contents && ValidContents(*contents))
    {
        if (!roll && !ShowContents(contents->holder, m_open, aView, m_took))
            return;
        auto& row = m_replicas[contents->holder];
        // A reopen after a local reset can reuse the same revision.
        if (contents->revision >= row.contents.revision)
        {
            row.contents = *contents;
            row.dirty = true;
            if (m_list && m_open && m_open->id == contents->holder)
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
            if (target && (target->form != input.menu.form || target->handle != input.menu.handle))
                target.reset();
        }
        if (input.unreadable)
            m_refusal = Reason::TransferFailed;
        else if (input.move)
        {
            if (target && !input.barter && IsGift(input.move->action))
            {
                HolderRequest press{aView.local, target->id, ++m_press, input.move};
                if (m_gift)
                    press.gift = m_gift->offer.ticket;
                m_session.Send(MessageFrom<RequestHolder>(press));
            }
            else if (!target || !SameMenu(*target, m_open) || input.barter.has_value() != (m_opening != 0))
                m_refusal = Reason::Gone;
            else if (input.barter && m_revision == ActionId{})
                m_shopRefusal = Reason::StaleOffer;
            else
            {
                HolderRequest press{aView.local, target->id, ++m_press, input.move, input.barter};
                if (!press.barter && target->id.life == LifeId{} && target->id.birth == ActionId{})
                    m_took = *target;
                if (press.barter)
                {
                    press.barter->revision = m_revision;
                    m_speech.emplace(press.press, input.speech);
                }
                m_session.Send(MessageFrom<RequestHolder>(press));
            }
        }
        else
        {
            // Recheck the local menu on open. Take All can then send every row under that same registration.
            if (target)
            {
                const auto current = m_pPort->Read(*target);
                if (!current)
                    return;
                if (current->handle != target->handle)
                    target.reset();
            }
            RequestList(aView.local, target, input.list, input.barter.has_value());
            if (m_list && !m_open)
                m_refusal = Reason::Gone;
        }
        m_inputs.pop_front();
    }
}

void Holders::Present(const CopyView& aView, const CreatedContainers& aCreated)
{
    for (auto& [id, row] : m_replicas)
    {
        if (!Visible(id, aView))
            continue;
        // The chest pressed on after its menu closed: only the same reference takes its result.
        const bool placed = id.life == LifeId{} && id.birth == ActionId{} && !m_chest && !(m_open && m_open->id == id);
        const bool took = placed && m_took && m_took->id == id;
        // The host's roll of a placed chest this game shows closed: its own reference, by form.
        const bool rolled = placed && !took && m_rolled.contains(id);
        auto target = id.life == LifeId{} ? (m_chest ? m_chest : (took ? m_took : m_open)) : LocalTarget(id, aView);
        if (rolled)
        {
            target = LocalTarget(id, aView);
            const auto here = target ? m_pPort->Read(*target) : std::nullopt;
            if (!here || !here->handle)
            {
                row.dirty = true; // Its cell is not loaded here yet.
                continue;
            }
        }
        if (id.birth != ActionId{})
            target = aCreated.Resolve(id);
        if (target && !row.dirty && row.binding == target->copy && !m_changed.contains(target->form))
            continue;
        const bool listed = m_list && m_open && m_open->id == id;
        // The shared contents can arrive before the host has even seen our opening.
        if (listed && m_pendingList)
            continue;
        if (listed)
            m_list->ready = false;
        if (!target)
        {
            if (listed)
                row.dirty = true;
            continue;
        }
        row.binding = target->copy;
        Reconcile(row, *target, listed, took);
        if (!row.dirty) // Contents installed by any route answer the roll.
            m_rolled.erase(id);
    }
    // Keep an open menu current. A bystander's copy needs only the pending native edit.
    std::erase_if(m_replicas, [&](const auto& aRow) {
        return !Visible(aRow.first, aView) ||
               (!aRow.second.dirty && (aRow.first.life != LifeId{} || aRow.first.birth != ActionId{}) &&
                (!m_open || m_open->id != aRow.first));
    });
}

void Holders::Reconcile(Replica& aRow, HolderTarget aTarget, bool aListed, bool aSameReference)
{
    auto seen = aTarget.id.birth == ActionId{} ? m_pPort->Read(aTarget) : m_pPort->PrepareHolder(aTarget);
    aRow.dirty = !seen;
    if (!seen)
        return;
    if (aSameReference && seen->handle != aTarget.handle)
        return;
    aTarget.handle = seen->handle;
    if (!aTarget.handle || (aListed && !SameMenu(aTarget, m_open)))
    {
        if (aListed)
            RefuseList(Reason::Gone);
        return;
    }

    // Yield between batches. Waiting for a reader or making progress costs no mismatch attempts.
    unsigned edits = 0;
    while (const auto edit = NextHolderEdit(*seen, aRow.contents.items))
    {
        if (aListed && edit == m_submitted)
            break;
        if (++edits > 32)
        {
            aRow.dirty = true;
            return;
        }
        auto after = m_pPort->Change(aTarget, *edit);
        if (!after)
        {
            aRow.dirty = true;
            return;
        }
        if (after->handle != aTarget.handle)
        {
            if (aListed)
                RefuseList(Reason::Gone);
            return;
        }
        const bool moved = ObservedMove(*edit, *seen, *after) != 0;
        const bool changed = !after->attempted && after->items != seen->items;
        seen = std::move(after);
        if (!moved)
        {
            // A submitted call with no visible effect may still arrive. Only retry unsubmitted edits.
            if (aListed && seen->attempted)
                m_submitted = edit;
            aRow.dirty = changed;
            break;
        }
    }
    if (aListed)
        CheckList(aRow, aTarget, *seen);
}

void Holders::CheckList(Replica& aRow, const HolderTarget& aTarget, const HolderRead& aSeen)
{
    aRow.dirty = false;
    auto mismatch = FirstLootMismatch(aSeen.items, aRow.contents.items);
    if (!mismatch)
    {
        m_unmatched = 0;
        m_submitted.reset();
        m_list->ready = true;
        return;
    }
    constexpr unsigned kChecks = 8;
    const bool reported = m_unmatched == kChecks;
    if (!reported && ++m_unmatched < kChecks)
    {
        aRow.dirty = true;
        return;
    }

    // A refresh closes the gate again, even if the same discrepancy was already reported.
    mismatch->canSubmit = CanSubmitUnmatched(aTarget.id, aSeen.dead);
    if (!reported)
    {
        m_pPort->UnmatchedLoot(aTarget, *mismatch);
        if (!mismatch->canSubmit)
            RefuseList(Reason::Gone);
    }
    m_list->ready = mismatch->canSubmit;
}

ItemId Holders::PresentBinding(const CopyView& aView, const CreatedContainers& aCreated)
{
    if (m_bindings.empty() || !m_session.AcceptingInput())
        return {};
    // A late actor blocks only its own list. Preserve store and buyback order for each binding.
    std::set<SubjectId> waiting;
    for (auto it = m_bindings.begin(); it != m_bindings.end(); ++it)
    {
        if (!waiting.insert(it->move.stack.item.alias).second)
            continue;
        const auto target = it->holder.birth == ActionId{} ? LocalTarget(it->holder, aView)
                                                           : aCreated.Resolve(it->holder);
        if (!target)
            continue;
        const auto edit = BindingEdit(it->move);
        const auto after = m_pPort->Change(*target, edit);
        if (!after)
            return {};
        // Only a wait before submission can retry the move. The bag reports the actual result.
        m_bindings.erase(it);
        return edit.item.base;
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
        for (const auto form : m_rolls)
            apHost->Rolled(aLoop, form);
        apHost->Refresh(aLoop, m_changed);
    }
    else
        Present(aView, aCreated);
    if (m_inputs.empty())
        ShowGift(aView, aSources, aNow);
    m_changed.clear();
    m_rolls.clear();
    for (const auto earned : m_earned)
        m_pPort->EarnSpeech(earned);
    m_earned.clear();
    if (const auto reason = std::exchange(m_shopRefusal, {}))
        m_pPort->Notify(BarterRefusal(*reason));
    // One message for a whole batch of refused Take All rows.
    if (const auto reason = std::exchange(m_refusal, {}))
        m_pPort->Notify(HolderRefusal(*reason));
    return PresentBinding(aView, aCreated);
}
} // namespace Coop
