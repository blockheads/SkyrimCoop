#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
void Inventory::EditAliases()
{
    std::erase_if(m_edits, [&](const AliasEdit& edit) {
        // An earlier take may still be waiting for the source to load or a reader to leave.
        auto* port = m_port.Aliases();
        const auto start = BeginAliasEdit(m_mirrors.contains(edit.before.alias), port != nullptr);
        if (start != AliasEditStep::Read || !port)
            return start == AliasEditStep::Done;
        const auto bag = m_port.ReadStacks(edit.before.base);
        if (!bag)
            return false;
        if (const auto matched = MatchAliasEdit(*bag, edit))
        {
            const auto result = AfterAliasEdit(port->EditAlias(*matched));
            if (result == AliasEditStep::Wait)
                return false;
            if (result == AliasEditStep::Refresh)
                StackChanged(edit.before.base);
        }
        return true;
    });
}

AliasObservation Inventory::PickUpAlias(const AliasWork& aWork)
{
    const auto& move = aWork.move;
    const auto& stack = move.stack;
    const auto id = move.list.source;
    if (aWork.operation == AliasOperation::Move)
    {
        const auto before = m_port.ReadStacks(stack.item.base);
        if (const auto blocked = StartAliasPickup(move, before))
            return {move, *blocked};
        if (auto* grips = m_port.Grips())
        {
            if (!grips->Free(id))
                return {move, AliasAccess::Cancelled};
            if (const auto held = grips->Hand(); held && ReleaseAliasGrip(id, held))
                grips->ReleaseGrip(*held);
        }
        const auto current = m_port.Observe(id);
        if (const auto blocked = CheckAliasPickup(move, current))
            return {move, *blocked};
        if (!m_port.PickUp(id, stack, 0))
            return {move, AliasAccess::Cancelled};
    }

    // The original may equip or rename the stack. Only the same binding at its destination counts.
    const auto bag = m_port.ReadStacks(stack.item.base);
    const auto source = bag ? m_port.Observe(id).inWorld : std::nullopt;
    return InspectAlias(aWork, bag, source);
}

AliasObservation Inventory::Transfer(const AliasWork& aWork)
{
    const auto& move = aWork.move;
    if (aWork.operation == AliasOperation::Move)
        m_echo = Amount{StackKey{move.stack.item.base}, 1};
    const auto result = PickUpAlias(aWork);
    m_echo.reset();
    if (result.access == AliasAccess::Observed)
        StackChanged(move.stack.item.base);
    return result;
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
