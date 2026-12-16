#include <format>
#include <join/Installation.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Personal.h>
#include <join/rules/Restore.h>
#include <join/rules/Talents.h>
#include <utility>

namespace Coop
{
CharacterRead ReadCharacter(CharacterPort& aPort)
{
    CharacterSheet seen;
    std::optional<PersonalState> personal;
    std::optional<CharacterSheet> sheet;
    for (const auto& [operation, failure] : CharacterReads())
    {
        switch (operation)
        {
        case CharacterReadStep::Discoveries:
            if (!aPort.Knowledge(seen))
                return {{}, failure};
            break;
        case CharacterReadStep::Personal:
            personal = aPort.ReadPersonal();
            if (!personal)
                return {{}, failure};
            break;
        case CharacterReadStep::Carry:
            if (!personal)
                return {{}, failure};
            personal = Personal::Capture(std::move(*personal));
            if (!personal)
                return {{}, failure};
            seen.personal = std::move(*personal);
            break;
        case CharacterReadStep::Talents:
            sheet = aPort.ReadTalents(std::exchange(seen, {}));
            if (!sheet)
                return {{}, failure};
            break;
        case CharacterReadStep::Validate:
            if (!sheet)
                return {{}, failure};
            sheet = CaptureTalents(std::move(*sheet));
            if (!sheet)
                return {{}, failure};
            break;
        }
    }
    return {std::move(sheet), {}};
}

namespace
{
std::string_view InstallTalents(CharacterPort& aPlayer, const CharacterSheet& aSheet, TalentChanges& aIssued)
{
    std::optional<ShoutLists> shouts;
    CharacterSheet current;
    for (const auto& [operation, failure] : TalentWrites())
    {
        bool ok{};
        switch (operation)
        {
        case TalentWrite::Validate:
            ok = CanApplyTalents(aSheet);
            break;
        case TalentWrite::Base:
            shouts = aPlayer.SetBase(aSheet);
            ok = shouts.has_value();
            break;
        case TalentWrite::Skills:
            ok = aPlayer.SetSkills(aSheet);
            break;
        case TalentWrite::Shouts:
            ok = shouts && aPlayer.AddShouts(MissingShouts(shouts->party, shouts->character));
            break;
        case TalentWrite::ReadLearned:
            ok = aPlayer.Learned(current);
            break;
        case TalentWrite::Learned:
            if (!shouts)
                return failure;
            aIssued = DecideTalents(current, aSheet, shouts->learnedWords);
            ok = aPlayer.SetLearned(aIssued);
            break;
        case TalentWrite::Discoveries:
            ok = aPlayer.Knowledge(current);
            break;
        case TalentWrite::WriteDiscoveries:
            ok = aPlayer.SetKnowledge(DecideKnowledge(current, aSheet));
            break;
        }
        if (!ok)
            return failure;
    }
    return {};
}

std::string_view RestorePersonal(CharacterPort& aPlayer, const PersonalState& aState, const Bag& aCarried)
{
    const auto plan = Personal::Plan(aState, aCarried, aPlayer.HeldMagic());
    if (!plan)
        return "The character's personal settings are invalid.";
    std::optional<PersonalCondition> condition;
    for (const auto& [operation, failure] : PersonalWrites())
    {
        bool ok{};
        switch (operation)
        {
        case PersonalWrite::Selections:
            ok = true;
            for (const auto& selection : plan->selections)
                if (!aPlayer.SelectMagic(selection))
                    return failure;
            break;
        case PersonalWrite::Favorites:
            ok = aPlayer.Favorites(plan->favorites);
            break;
        case PersonalWrite::Globals:
            ok = aPlayer.Globals(aState);
            break;
        case PersonalWrite::Effects:
            ok = aPlayer.Effects(*plan);
            break;
        case PersonalWrite::Condition:
            condition = aPlayer.Condition();
            ok = condition.has_value();
            break;
        case PersonalWrite::Finish:
            const auto changes = Personal::AfterEffects(aState, condition->damage, condition->firstPerson);
            ok = changes && aPlayer.Finish(aState, *changes);
            break;
        }
        if (!ok)
            return failure;
    }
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
    const auto read = CheckEquipment(observation.access, m_step, m_selected.sheet.has_value(), false);
    if (read.step == OutfitStep::Fail)
        Fail(read.problem);
    if (read.step != OutfitStep::Read)
        return {};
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
    const auto write = CheckEquipment(result, m_step, m_selected.sheet.has_value(), true);
    if (write.step == OutfitStep::Issued)
        m_remaining = next.remaining;
    if (write.step == OutfitStep::Fail)
        Fail(write.problem);
    return {};
}

void Installation::Place(PlacementPort* apPlacement, uint64_t aNow)
{
    if (!m_placingSince)
        m_placingSince = aNow;
    auto action = PlaceGuest(apPlacement != nullptr, m_selected.position.has_value(), m_selected.alive,
                             *m_placingSince, aNow, m_moving);
    if (action == GuestPlacementStep::Finish)
    {
        m_step = Step::Finished;
        return;
    }
    if (!apPlacement || !m_selected.position)
        return;
    if (action == GuestPlacementStep::Request)
        action = PlacementIssued(apPlacement->PlacePlayer(*m_selected.position));
    if (action == GuestPlacementStep::Finish)
        m_step = Step::Finished;
    if (action == GuestPlacementStep::Observe)
    {
        m_moving = true;
        if (PlacementConfirmed(apPlacement->ReadPlayerPlace(), *m_selected.position))
            m_step = Step::Finished;
    }
}

std::optional<BagInstall> Installation::Apply(SavePort& aPort, uint64_t aNow, PlacementPort* apPlacement)
{
    if (m_step == Step::Finished || m_step == Step::Failed)
        return {};
    const bool expired = Expired(m_started, aNow);
    if (m_step == Step::Begin)
    {
        const auto start = StartInstallation(m_step, m_selected.sheet.has_value(), expired);
        if (start.phase == Step::Failed)
        {
            Fail(start.problem);
            return {};
        }
        if (start.phase == Step::Learning && m_selected.sheet)
        {
            const auto problem = InstallTalents(aPort.Player(), *m_selected.sheet, m_issued);
            if (!problem.empty())
            {
                Fail(problem);
                return {};
            }
        }
        m_step = start.phase;
    }
    if (m_step == Step::Learning)
    {
        CharacterSheet current;
        std::optional<TalentObservation> seen;
        if (aPort.Player().Learned(current))
            seen = ObserveTalents(m_issued, current, m_learningFrames++);
        const auto learning = CheckLearning(seen, expired);
        if (const auto& timeout = learning.timeout)
        {
            const auto name = aPort.Player().TalentName(timeout->form);
            const auto label = name.empty() ? std::format("0x{:08X}", timeout->form)
                                            : std::format("{} (0x{:08X})", name, timeout->form);
            Fail(std::format("Timed out {} {}.", timeout->action, label));
        }
        else if (learning.phase == Step::Failed)
            Fail(learning.problem);
        if (learning.phase != Step::Dress)
            return {};
        m_step = learning.phase;
    }
    if (expired)
    {
        const auto timeout = InstallTimeout(m_step);
        m_step = timeout.phase;
        if (!timeout.problem.empty())
            Fail(timeout.problem);
        return {};
    }
    if (m_step == Step::Dress)
        return Dress(aPort);
    if (m_step == Step::Personal)
    {
        const auto now = aPort.Equipment();
        const auto read = CheckEquipment(now.access, m_step, m_selected.sheet.has_value(), false);
        if (read.step == OutfitStep::Wait)
            return {};
        if (read.step == OutfitStep::Fail || !m_selected.sheet)
            Fail(read.problem);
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
    m_step = AfterInventory(m_step, m_selected.sheet.has_value(), m_selected.position.has_value());
}
} // namespace Coop
