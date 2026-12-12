#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Take.h>
#include <utility>

namespace Coop
{
void Inventory::EditAliases()
{
    std::erase_if(m_edits, [&](const AliasEdit& edit) {
        // An earlier take may still be waiting for the source to load or a reader to leave.
        if (m_mirrors.contains(edit.before.alias))
            return false;
        auto* port = m_port.Aliases();
        if (!port)
            return true;
        const auto bag = m_port.ReadStacks(edit.before.base);
        if (!bag)
            return false;
        if (const auto matched = MatchAliasEdit(*bag, edit))
        {
            const auto result = port->EditAlias(*matched);
            if (result == AliasAccess::ReadersBusy)
                return false;
            if (result == AliasAccess::Observed)
                StackChanged(edit.before.base);
        }
        return true;
    });
}

AliasObservation Inventory::PickUpAlias(const AliasWork& aWork)
{
    const auto& move = aWork.move;
    if (!move.placed)
        return {move, AliasAccess::Cancelled};
    const auto& stack = *move.placed;
    const auto id = move.list.source;
    if (aWork.operation == AliasOperation::Move)
    {
        const auto before = m_port.ReadStacks(stack.item.base);
        if (!before)
            return {move, AliasAccess::ReadersBusy};
        if (BoundCount(*before, stack.item))
            return {move, AliasAccess::Cancelled};

        if (auto* grips = m_port.Grips())
        {
            if (!grips->Free(id))
                return {move, AliasAccess::Cancelled};
            if (const auto held = grips->Hand(); held && held->object == id)
                grips->ReleaseGrip(*held);
        }
        const auto current = m_port.Observe(id);
        if (!current.inWorld)
            return {move, AliasAccess::Unloaded};
        if (current.held == id || DecidePickup(stack, current, 0) != PickupStep::Collect ||
            !m_port.PickUp(id, stack, 0))
            return {move, AliasAccess::Cancelled};
    }

    // The original may equip or rename the stack. Only the same binding at its destination counts.
    const auto bag = m_port.ReadStacks(stack.item.base);
    if (!bag)
    {
        // If the call opened a menu, the next operation must be an inspection, never another pickup.
        return {move, aWork.operation == AliasOperation::Move ? AliasAccess::Observed : AliasAccess::ReadersBusy};
    }
    const auto source = m_port.Observe(id);
    return {move, AliasAccess::Observed, source.inWorld, BoundCount(*bag, stack.item) >= stack.count};
}

AliasObservation Inventory::Transfer(const AliasWork& aWork)
{
    const auto& move = aWork.move;
    auto* aliases = m_port.Aliases();
    if (!move.placed && !aliases)
        return {move, AliasAccess::Cancelled};
    if (aWork.operation == AliasOperation::Move)
        m_echo = Amount{StackKey{move.list.item}, 1};
    const auto result = move.placed ? PickUpAlias(aWork) : aliases->Transfer(aWork);
    m_echo.reset();
    if (result.access == AliasAccess::Observed)
        StackChanged(move.list.item);
    return result;
}

void Inventory::Mirror(const AliasStack& aList, std::optional<Quantity> aPlaced)
{
    AliasMove move{.actor = m_actor, .list = aList, .target = m_actor, .placed = std::move(aPlaced)};
    m_mirrors.try_emplace(aList.stack, MirrorMove{std::move(move)});
}

void Inventory::MirrorAliases()
{
    for (auto it = m_mirrors.begin(); it != m_mirrors.end();)
    {
        const auto current = it++;
        auto& mirror = current->second;
        if (mirror.step != AliasStep::Ready)
            continue;
        const AliasWork work{mirror.move};
        const auto result = Transfer(work);
        mirror.step = ResolveAlias(&work, result, true);
        // Only an unissued operation may wait to run. A guest reports what its own bag actually holds.
        if (mirror.step != AliasStep::WaitForReaders && mirror.step != AliasStep::WaitForHolders)
            m_mirrors.erase(current);
    }
}
} // namespace Coop
