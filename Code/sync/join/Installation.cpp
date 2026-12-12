#include <join/Installation.h>
#include <join/rules/Equipment.h>
#include <join/rules/Personal.h>
#include <join/rules/Talents.h>

namespace Coop
{
namespace
{
bool InstallTalents(CharacterPort& aPlayer, const CharacterSheet& aSheet)
{
    if (!CanApplyTalents(aSheet))
        return false;
    auto shouts = aPlayer.SetBase(aSheet);
    if (!shouts || !aPlayer.SetSkills(aSheet) || !aPlayer.AddShouts(MissingShouts(shouts->party, shouts->character)))
        return false;
    // Inspect the base after race and shout changes. A difference from the host's old base is stale now.
    CharacterSheet current;
    if (!aPlayer.Learned(current) || !aPlayer.SetLearned(DecideTalents(current, aSheet, shouts->learnedWords)))
        return false;
    return aPlayer.Knowledge(current) && aPlayer.SetKnowledge(DecideKnowledge(current, aSheet));
}

bool RestorePersonal(CharacterPort& aPlayer, const PersonalState& aState, const Bag& aCarried)
{
    const auto plan = Personal::Plan(aState, aCarried, aPlayer.HeldMagic());
    if (!plan)
        return false;
    for (const auto& selection : plan->selections)
        if (!aPlayer.SelectMagic(selection))
            return false;
    if (!aPlayer.Favorites(plan->favorites) || !aPlayer.Globals(aState) || !aPlayer.Effects(*plan))
        return false;
    const auto after = aPlayer.Condition();
    if (!after)
        return false;
    const auto changes = Personal::AfterEffects(aState, after->damage, after->firstPerson);
    return changes && aPlayer.Finish(aState, *changes);
}
} // namespace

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
        if (m_selected.sheet && !InstallTalents(aPort.Player(), *m_selected.sheet))
        {
            m_step = Step::Failed;
            return {};
        }
        m_step = Step::Dress;
    }
    if (m_step == Step::Dress)
        return Dress(aPort);
    if (m_step == Step::Personal)
    {
        const auto now = aPort.Equipment();
        if (now.access == EquipmentAccess::Busy)
            return {};
        m_step = now.access == EquipmentAccess::Observed &&
                         RestorePersonal(aPort.Player(), m_selected.sheet->personal, now.bag)
                     ? Step::Finished
                     : Step::Failed;
    }
    return {};
}

void Installation::InventorySettled()
{
    if (m_step == Step::Inventory)
        m_step = m_selected.sheet ? Step::Personal : Step::Finished;
}
} // namespace Coop
