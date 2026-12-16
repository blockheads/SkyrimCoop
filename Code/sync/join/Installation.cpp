#include <format>
#include <join/Installation.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Personal.h>
#include <join/rules/Restore.h>
#include <join/rules/Talents.h>

namespace Coop
{
CharacterRead ReadCharacter(CharacterPort& aPort)
{
    CharacterSheet seen;
    if (!aPort.Knowledge(seen))
        return {{}, "Skyrim is still loading the character's discoveries."};
    auto personal = aPort.ReadPersonal();
    if (!personal)
        return {{}, "Skyrim could not read the character's personal settings and effects."};
    auto carried = Personal::Capture(std::move(*personal));
    if (!carried)
        return {{}, "The character's personal effects could not be saved."};
    seen.personal = std::move(*carried);
    auto native = aPort.ReadTalents(std::move(seen));
    if (!native)
        return {{}, "Skyrim could not read the character's appearance or skills."};
    auto sheet = CaptureTalents(std::move(*native));
    if (!sheet)
        return {{}, "Skyrim returned an incomplete character. Wait for loading to finish and retry."};
    return {std::move(sheet), {}};
}

namespace
{
std::string_view InstallTalents(CharacterPort& aPlayer, const CharacterSheet& aSheet, TalentChanges& aIssued)
{
    if (!CanApplyTalents(aSheet))
        return "The selected character is incomplete.";
    auto shouts = aPlayer.SetBase(aSheet);
    if (!shouts)
        return "Skyrim could not restore appearance or race.";
    if (!aPlayer.SetSkills(aSheet))
        return "Skyrim could not restore skills.";
    if (!aPlayer.AddShouts(MissingShouts(shouts->party, shouts->character)))
        return "Skyrim could not restore the party's shouts.";

    CharacterSheet current;
    if (!aPlayer.Learned(current))
        return "Skyrim could not read the new spell and perk lists.";
    aIssued = DecideTalents(current, aSheet, shouts->learnedWords);
    if (!aPlayer.SetLearned(aIssued))
        return "Skyrim could not restore words, perks or spells.";
    if (!aPlayer.Knowledge(current) || !aPlayer.SetKnowledge(DecideKnowledge(current, aSheet)))
        return "Skyrim could not restore books or crafting discoveries.";
    return {};
}

std::string_view RestorePersonal(CharacterPort& aPlayer, const PersonalState& aState, const Bag& aCarried)
{
    const auto plan = Personal::Plan(aState, aCarried, aPlayer.HeldMagic());
    if (!plan)
        return "The character's personal settings are invalid.";
    for (const auto& selection : plan->selections)
        if (!aPlayer.SelectMagic(selection))
            return "Skyrim could not equip the selected magic.";
    if (!aPlayer.Favorites(plan->favorites))
        return "Skyrim could not restore favorite items.";
    if (!aPlayer.Globals(aState))
        return "Skyrim could not restore personal controls or statistics.";
    if (!aPlayer.Effects(*plan))
        return "Skyrim could not restore active effects.";
    const auto after = aPlayer.Condition();
    if (!after)
        return "Skyrim could not read health after restoring active effects.";
    const auto changes = Personal::AfterEffects(aState, after->damage, after->firstPerson);
    if (!changes || !aPlayer.Finish(aState, *changes))
        return "Skyrim could not restore the character's condition.";
    return {};
}
} // namespace

void Installation::Fail(std::string_view aReason)
{
    m_step = Step::Failed;
    m_problem = aReason;
}

std::optional<BagInstall> Installation::Dress(SavePort& aPort)
{
    auto observation = aPort.Equipment();
    if (observation.access == EquipmentAccess::Busy)
        return {};
    if (observation.access != EquipmentAccess::Observed)
    {
        Fail("Skyrim could not read the equipped items.");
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
        Fail("Skyrim could not equip the selected outfit.");
    return {};
}

void Installation::Place(PlacementPort* apPlacement, uint64_t aNow)
{
    // Skyrim can settle the player outside the exact target or keep a cell busy. Neither loses a visit.
    constexpr uint64_t kPlacementMs = 2000;
    if (!m_placingSince)
        m_placingSince = aNow;
    if (!apPlacement || !m_selected.position || !m_selected.alive ||
        (aNow >= *m_placingSince && aNow - *m_placingSince >= kPlacementMs))
    {
        m_step = Step::Finished;
        return;
    }
    const auto& target = *m_selected.position;
    if (!m_moving)
    {
        switch (apPlacement->PlacePlayer(target))
        {
        case PlacementPort::Result::Busy:
            return;
        case PlacementPort::Result::Unavailable:
            // Keep the host's loaded spot if the saved cell is no longer safe to enter.
            m_step = Step::Finished;
            return;
        case PlacementPort::Result::Issued:
            m_moving = true;
            break;
        }
    }
    if (const auto seen = apPlacement->ReadPlayerPlace(); seen && AtSavedPosition(*seen, target))
        m_step = Step::Finished;
}

std::optional<BagInstall> Installation::Apply(SavePort& aPort, uint64_t aNow, PlacementPort* apPlacement)
{
    if (m_step == Step::Finished || m_step == Step::Failed)
        return {};
    const bool expired = Expired(m_started, aNow);
    if (m_step == Step::Begin && !expired)
    {
        if (m_selected.sheet)
        {
            const auto problem = InstallTalents(aPort.Player(), *m_selected.sheet, m_issued);
            if (!problem.empty())
            {
                Fail(problem);
                return {};
            }
        }
        m_step = m_selected.sheet ? Step::Learning : Step::Dress;
    }
    if (m_step == Step::Learning)
    {
        CharacterSheet current;
        if (!aPort.Player().Learned(current))
        {
            Fail("Skyrim could not verify the selected perks and spells.");
            return {};
        }
        const auto seen = ObserveTalents(m_issued, current, m_learningFrames++);
        if (seen.status != TalentStatus::Ready)
        {
            if (seen.status == TalentStatus::Failed || expired)
            {
                const auto name = aPort.Player().TalentName(seen.form);
                const auto label =
                    name.empty() ? std::format("0x{:08X}", seen.form) : std::format("{} (0x{:08X})", name, seen.form);
                Fail(std::format("Timed out {} {}.", seen.action, label));
            }
            return {};
        }
        m_step = Step::Dress;
    }
    if (expired)
    {
        if (m_step == Step::Inventory)
            Fail("Timed out restoring inventory counts.");
        else if (m_step == Step::Personal)
            Fail("Timed out reading the restored inventory.");
        else if (m_step == Step::Placement)
            m_step = Step::Finished;
        else
            Fail("Timed out restoring equipment.");
        return {};
    }
    if (m_step == Step::Dress)
        return Dress(aPort);
    if (m_step == Step::Personal)
    {
        const auto now = aPort.Equipment();
        if (now.access == EquipmentAccess::Busy)
            return {};
        if (!m_selected.sheet || now.access != EquipmentAccess::Observed)
            Fail("Skyrim could not read the restored inventory.");
        else if (const auto reason = RestorePersonal(aPort.Player(), m_selected.sheet->personal, now.bag);
                 !reason.empty())
            Fail(reason);
        else
            m_step = Step::Placement;
    }
    if (m_step == Step::Placement)
        Place(apPlacement, aNow);
    return {};
}

void Installation::InventorySettled()
{
    if (m_step != Step::Inventory)
        return;
    if (m_selected.sheet)
        m_step = Step::Personal;
    else
        m_step = m_selected.position ? Step::Placement : Step::Finished;
}
} // namespace Coop
