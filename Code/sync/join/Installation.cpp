#include <join/Installation.h>
#include <join/rules/Equipment.h>

namespace Coop
{
std::optional<BagInstall> Installation::Dress(SavePort& aPort)
{
    auto observation = aPort.Equipment();
    if (observation.access == EquipmentAccess::Busy)
        return {};
    if (observation.access != EquipmentAccess::Observed)
    {
        m_step = Step::Failed;
        return {};
    }
    const auto next = DecideEquipment(m_selected.bag, observation.bag, m_remaining, observation.aliases);
    EquipmentAccess result{EquipmentAccess::Unavailable};
    switch (next.action)
    {
    case EquipmentAction::Ready:
        m_step = Step::Inventory;
        return BagInstall{std::move(m_selected.bag), std::move(observation.bag)};
    case EquipmentAction::Unequip:
        result = aPort.Unequip(next.worn);
        break;
    case EquipmentAction::Supply:
        result = aPort.Supply(next.carried, next.worn);
        break;
    case EquipmentAction::Equip:
        result = aPort.Equip(next.carried, next.worn);
        break;
    case EquipmentAction::Unavailable:
        break;
    }
    if (result == EquipmentAccess::Issued)
        m_remaining = next.remaining;
    else if (result != EquipmentAccess::Busy)
        m_step = Step::Failed;
    return {};
}

std::optional<BagInstall> Installation::Apply(SavePort& aPort)
{
    if (m_step == Step::Begin)
    {
        if (m_selected.sheet && !aPort.ApplyCharacter(*m_selected.sheet))
        {
            m_step = Step::Failed;
            return {};
        }
        m_step = Step::Dress;
    }
    if (m_step == Step::Dress)
        return Dress(aPort);
    if (m_step == Step::Personal)
        m_step = aPort.ApplyPersonal(m_selected.sheet->personal) ? Step::Finished : Step::Failed;
    return {};
}

void Installation::InventorySettled()
{
    if (m_step == Step::Inventory)
        m_step = m_selected.sheet ? Step::Personal : Step::Finished;
}
} // namespace Coop
