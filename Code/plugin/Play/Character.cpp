#include <Intercepts/DragonSouls.h>
#include <Play/Character.h>
#include <PlayerCharacter.h>
#include <adapters/Saves/Knowledge.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Saves/Talents.h>
#include <join/rules/Personal.h>
#include <join/rules/Talents.h>

namespace Coop::Runtime
{
namespace
{
constexpr Native::PersonalChecks kChecks{Personal::Running, Personal::CanCarry, Personal::FinishCast, Personal::Resume};
} // namespace

std::optional<CharacterSheet> ReadSheet()
{
    auto* player = PlayerCharacter::Get();
    CharacterSheet seen;
    if (!player || !Native::ReadKnowledge(seen))
        return {};
    auto personal = Native::ReadPersonal(*player, kChecks);
    if (!personal)
        return {};
    auto carried = Personal::Capture(std::move(*personal));
    if (!carried)
        return {};
    seen.personal = std::move(*carried);
    auto sheet = Native::ReadTalents(*player, std::move(seen));
    return sheet ? CaptureTalents(std::move(*sheet)) : std::nullopt;
}

std::optional<ShoutLists> PlayerState::SetBase(const CharacterSheet& aSheet)
{
    auto* player = PlayerCharacter::Get();
    return player ? Native::ApplyBase(*player, aSheet) : std::nullopt;
}

bool PlayerState::SetSkills(const CharacterSheet& aSheet)
{
    const DragonSouls::ScopedSilence restoring;
    auto* player = PlayerCharacter::Get();
    return player && Native::ApplySkills(*player, aSheet);
}

bool PlayerState::AddShouts(std::span<const uint32_t> aShouts)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::AddShouts(*player, aShouts);
}

bool PlayerState::Learned(CharacterSheet& aSheet)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::ReadLearned(*player, aSheet);
}

bool PlayerState::SetLearned(const TalentChanges& aChanges)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::ApplyWords(*player, aChanges.lockWords, aChanges.unlockWords) &&
           Native::ApplyPerks(*player, aChanges.removePerks, aChanges.setPerks) &&
           Native::ApplySpells(*player, aChanges.removeSpells, aChanges.addSpells);
}

bool PlayerState::Knowledge(CharacterSheet& aSheet)
{
    return Native::ReadKnowledge(aSheet);
}

bool PlayerState::SetKnowledge(const KnowledgeChanges& aChanges)
{
    return Native::ApplyKnowledge(aChanges.ingredients, aChanges.forgetEnchantments, aChanges.learnEnchantments);
}

std::array<uint32_t, 3> PlayerState::HeldMagic()
{
    const auto* player = PlayerCharacter::Get();
    return player ? Native::HeldMagic(*player) : std::array<uint32_t, 3>{};
}

bool PlayerState::SelectMagic(const Personal::Selection& aSelection)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::SelectMagic(*player, aSelection.slot, aSelection.form);
}

bool PlayerState::Favorites(std::span<const Favorite> aItems)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::RestoreFavorites(*player, aItems);
}

bool PlayerState::Globals(const PersonalState& aState)
{
    const auto* player = PlayerCharacter::Get();
    return player && Native::RestoreGlobals(*player, aState);
}

bool PlayerState::Effects(const Personal::Restore& aPlan)
{
    auto* player = PlayerCharacter::Get();
    return player && Native::RestoreEffects(*player, aPlan.casts, aPlan.elapsed, kChecks);
}

std::optional<PersonalCondition> PlayerState::Condition()
{
    const auto* player = PlayerCharacter::Get();
    return player ? Native::ReadPersonalCondition(*player) : std::nullopt;
}

bool PlayerState::Finish(const PersonalState& aState, const Personal::Adjustments& aDeltas)
{
    auto* player = PlayerCharacter::Get();
    if (!player || !Native::RestoreCondition(*player, aState, aDeltas.damage, aDeltas.firstPerson))
        return false;
    player->QueueUpdate();
    return true;
}
} // namespace Coop::Runtime
