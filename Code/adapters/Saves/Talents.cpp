#include <Forms/ActorValueInfo.h>
#include <Forms/BGSPerk.h>
#include <Forms/SpellItem.h>
#include <Forms/TESRace.h>
#include <Forms/TESNPC.h>
#include <Forms/TESShout.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <Utils.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Knowledge.h>
#include <adapters/Saves/Talents.h>
#include <algorithm>
#include <iterator>
#include <tuple>
#include <utility>

namespace Coop::Native
{
namespace
{
using Value = ActorValueInfo;
constexpr uint8_t kPermanent[] = {Value::kHealth, Value::kMagicka, Value::kStamina, Value::kCarryWeight};
static_assert(Skills::kTotal == std::tuple_size_v<decltype(CharacterSheet::skills)>);

TESNPC* PlayerBase(const PlayerCharacter& aPlayer)
{
    auto* base = aPlayer.baseForm;
    return base && base->formID == 7 && base->formType == FormType::Npc ? static_cast<TESNPC*>(base) : nullptr;
}

bool PluginForm(const TESForm* apForm)
{
    return apForm && apForm->formID && !apForm->IsTemporary();
}

TESForm* Form(uint32_t aId, FormType aType)
{
    auto* form = aId && aId < 0xff000000 ? TESForm::GetById(aId) : nullptr;
    return form && form->formType == aType && !form->IsDeleted() && !form->IsStillLoading() ? form : nullptr;
}

BGSPerk* Perk(uint32_t aId)
{
    auto* form = aId && aId < 0xff000000 ? TESForm::GetById(aId) : nullptr;
    return form && !form->IsDeleted() && !form->IsStillLoading() ? Cast<BGSPerk>(form) : nullptr;
}

bool HasTalentForms(const CharacterSheet& aSheet)
{
    for (const auto& [id, rank] : aSheet.perks)
        if (const auto* perk = Perk(id); !perk || !rank || rank > perk->ranks)
            return false;
    for (const auto id : aSheet.spells)
        if (!Form(id, FormType::Spell))
            return false;
    for (const auto id : aSheet.words)
        if (!Form(id, FormType::WordOfPower))
            return false;
    return true;
}

std::span<TESShout* const> Shouts(const TESNPC& aBase)
{
    const auto* lists = aBase.spellList.lists;
    if (!lists || !lists->shouts)
        return {};
    return {lists->shouts, lists->shoultCount};
}

std::vector<uint32_t> WordsWithFlag(const TESNPC& aBase, uint32_t aFlag)
{
    std::vector<uint32_t> ids;
    for (const auto* shout : Shouts(aBase))
        if (PluginForm(shout))
            for (const auto& variation : shout->variations)
                if (PluginForm(variation.word) && (variation.word->formFlags & aFlag))
                    ids.push_back(variation.word->formID);
    return ids;
}

std::vector<Tints::Entry> SavedTints(const PlayerCharacter& aPlayer)
{
    // An overlay (e.g. vampirism) supplies the displayed masks. Saves keep the player's underlying colours.
    if (!aPlayer.overlayTints)
        return ReadTints(aPlayer);
    std::vector<Tints::Entry> tints;
    for (const auto* mask : aPlayer.baseTints)
    {
        if (!mask)
            continue;
        const char* name = mask->texture ? mask->texture->name.AsAscii() : nullptr;
        tints.push_back({name ? name : "", mask->alpha, mask->color, mask->type});
    }
    return tints;
}

void ApplyTints(PlayerCharacter& aPlayer, const CharacterSheet& aSheet)
{
    // 40696 builds this race's masks. Masks from a save have no type, so match the texture.
    aPlayer.RebuildTintMasks();
    for (auto* mask : aPlayer.baseTints)
    {
        const char* name = mask && mask->texture ? mask->texture->name.AsAscii() : nullptr;
        if (!name)
            continue;
        for (const auto& tint : aSheet.tints)
            if (tint.Name == name)
            {
                mask->alpha = tint.Alpha;
                mask->color = tint.Color;
            }
    }
}
} // namespace

std::vector<uint32_t> ShoutIds(const TESNPC& aBase)
{
    std::vector<uint32_t> ids;
    for (const auto* shout : Shouts(aBase))
        if (PluginForm(shout))
            ids.push_back(shout->formID);
    return ids;
}

void ReadPerkRanks(const PlayerCharacter& aPlayer, std::map<uint32_t, uint8_t>& aPerks)
{
    aPerks.clear();
    for (const auto* entry : aPlayer.perkRanks)
        if (entry && entry->rank && PluginForm(entry->perk))
        {
            auto& rank = aPerks[entry->perk->formID];
            rank = std::max(rank, entry->rank);
        }
}
void ReadPerksAndSpells(PlayerCharacter& aPlayer, std::map<uint32_t, uint8_t>& aPerks, std::vector<uint32_t>& aSpells)
{
    ReadPerkRanks(aPlayer, aPerks);
    aSpells.clear();
    aSpells.reserve(aPlayer.addedSpells.size);
    for (uint32_t i = 0; i < aPlayer.addedSpells.size; ++i)
        if (const auto* spell = aPlayer.addedSpells.Get(i); PluginForm(spell))
            aSpells.push_back(spell->formID);
}

std::vector<uint32_t> KnownSpells(PlayerCharacter& aPlayer)
{
    std::map<uint32_t, uint8_t> perks;
    std::vector<uint32_t> known;
    ReadPerksAndSpells(aPlayer, perks, known);
    const auto* base = PlayerBase(aPlayer);
    const auto* lists = base ? base->spellList.lists : nullptr;
    for (uint32_t i = 0; lists && lists->spells && i < lists->spellCount; ++i)
        if (const auto* spell = lists->spells[i]; PluginForm(spell) && !std::ranges::contains(known, spell->formID))
            known.push_back(spell->formID);
    return known;
}

bool ReadLearned(PlayerCharacter& aPlayer, CharacterSheet& aSheet)
{
    const auto* base = PlayerBase(aPlayer);
    if (!base)
        return false;
    ReadPerksAndSpells(aPlayer, aSheet.perks, aSheet.spells);
    aSheet.words = WordsWithFlag(*base, TESForm::UNLOCKED);
    return true;
}

std::optional<CharacterSheet> ReadTalents(PlayerCharacter& aPlayer, CharacterSheet aSheet)
{
    const auto* base = PlayerBase(aPlayer);
    const auto* skills = aPlayer.pSkills ? *aPlayer.pSkills : nullptr;
    if (!base || !skills || !FormState::Save(*base, aSheet.base))
        return {};
    const char* name = base->GetName();
    aSheet.name = name ? name : "";
    aSheet.level = aPlayer.GetLevel();
    aSheet.weight = base->weight;
    aSheet.tints = SavedTints(aPlayer);
    aSheet.experience = skills->xp;
    aSheet.threshold = skills->levelThreshold;
    for (size_t i = 0; i < aSheet.skills.size(); ++i)
    {
        const auto& skill = skills->skills[i];
        aSheet.skills[i] = {skill.level, skill.xp, skill.levelThreshold, skills->legendaryLevels[i]};
    }
    aSheet.perkPoints = aPlayer.perkPoints;

    const auto& values = EngineVirtual(aPlayer.actorValueOwner);
    aSheet.values.clear();
    aSheet.permanent.clear();
    for (uint8_t id = Value::kOneHanded; id <= Value::kStamina; ++id)
        aSheet.values[id] = values.GetBaseValue(id);
    aSheet.values[Value::kCarryWeight] = values.GetBaseValue(Value::kCarryWeight);
    aSheet.values[Value::kDragonSouls] = values.GetValue(Value::kDragonSouls);
    for (const auto id : kPermanent)
        aSheet.permanent[id] = values.GetPermanentValue(id);
    if (!ReadLearned(aPlayer, aSheet))
        return {};
    return aSheet;
}

std::optional<ShoutLists> ApplyBase(PlayerCharacter& aPlayer, const CharacterSheet& aSheet)
{
    auto* base = PlayerBase(aPlayer);
    if (!base || !aPlayer.pSkills || !*aPlayer.pSkills || !HasTalentForms(aSheet) || !HasKnowledgeForms(aSheet))
    {
        spdlog::warn("Appearance refused: base {}, skills {}, talent forms {}, knowledge forms {}", base != nullptr,
                     aPlayer.pSkills && *aPlayer.pSkills, HasTalentForms(aSheet), HasKnowledgeForms(aSheet));
        return {};
    }

    ShoutLists shouts;
    shouts.party = ShoutIds(*base);
    // Teaching (22294) sets kKnown per word. Owning a shout says nothing about its next word.
    shouts.learnedWords = WordsWithFlag(*base, kPlayerKnows);
    if (!FormState::Load(*base, aSheet.base))
    {
        spdlog::warn("Appearance refused: the saved base of {} bytes did not load", aSheet.base.size());
        return {};
    }
    base->fullName.value.Set(aSheet.name.c_str());
    base->actorData.level = aSheet.level;
    base->weight = aSheet.weight;
    base->MarkChanged(FormState::kBaseFlags);
    auto* race = base->raceForm.race;
    if (!race)
    {
        spdlog::warn("Appearance refused: the loaded base has no race");
        return {};
    }
    if (race != aPlayer.race)
        aPlayer.SwitchRace(race, true);
    // 37925 can refuse a switch. Never equip the selected character on the previous race.
    if (PlayerBase(aPlayer) != base || aPlayer.race != race || base->raceForm.race != race)
    {
        spdlog::warn("Appearance refused: race {:08X} after switching to {:08X}, base kept {}",
                     aPlayer.race ? aPlayer.race->formID : 0, race->formID, PlayerBase(aPlayer) == base);
        return {};
    }
    ApplyTints(aPlayer, aSheet);
    shouts.character = ShoutIds(*base);
    return shouts;
}

bool ApplySkills(PlayerCharacter& aPlayer, const CharacterSheet& aSheet)
{
    auto* skills = aPlayer.pSkills ? *aPlayer.pSkills : nullptr;
    if (!skills)
        return false;
    skills->xp = aSheet.experience;
    skills->levelThreshold = aSheet.threshold;
    for (size_t i = 0; i < aSheet.skills.size(); ++i)
    {
        const auto& skill = aSheet.skills[i];
        skills->skills[i] = {skill.level, skill.experience, skill.threshold};
        skills->legendaryLevels[i] = skill.legendary;
    }
    auto& values = EngineVirtual(aPlayer.actorValueOwner);
    for (const auto& [id, amount] : aSheet.values)
    {
        if ((id >= Value::kOneHanded && id <= Value::kStamina) || id == Value::kCarryWeight)
            values.SetBaseValue(id, amount);
        else if (id == Value::kDragonSouls)
            aPlayer.ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, id, amount);
        else
            return false;
    }
    for (const auto& [id, amount] : aSheet.permanent)
    {
        if (std::ranges::find(kPermanent, id) == std::end(kPermanent))
            return false;
        aPlayer.ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, id, amount);
    }
    aPlayer.perkPoints = aSheet.perkPoints;
    return true;
}

bool AddShouts(PlayerCharacter& aPlayer, std::span<const uint32_t> aShouts)
{
    for (const auto id : aShouts)
    {
        auto* shout = static_cast<TESShout*>(Form(id, FormType::Shout));
        if (!shout || !aPlayer.AddShout(shout))
            return false;
    }
    return true;
}

std::string TalentName(uint32_t aForm)
{
    auto* form = TESForm::GetById(aForm);
    if (!form || form->IsDeleted() || form->IsStillLoading())
        return {};
    const auto* name = form->GetName();
    return name ? name : "";
}

bool ApplyWords(PlayerCharacter& aPlayer, std::span<const uint32_t> aLock, std::span<const uint32_t> aUnlock)
{
    ENGINE_FUNCTION(setUnlocked, 14640);
    for (const auto id : aLock)
    {
        auto* word = Form(id, FormType::WordOfPower);
        if (!word)
            return false;
        setUnlocked(word, false);
        if (word->formFlags & TESForm::UNLOCKED)
            return false;
    }
    for (const auto id : aUnlock)
    {
        auto* word = Form(id, FormType::WordOfPower);
        if (!word || !(word->formFlags & kPlayerKnows))
            return false;
        aPlayer.UnlockWord(word);
        if (!(word->formFlags & TESForm::UNLOCKED))
            return false;
    }
    return true;
}

bool ApplyPerks(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove, const std::map<uint32_t, uint8_t>& aSet)
{
    for (const auto id : aRemove)
    {
        auto* perk = Perk(id);
        if (!perk)
            return false;
        aPlayer.RemovePerk(perk);
    }
    for (const auto& [id, rank] : aSet)
    {
        auto* perk = Perk(id);
        if (!perk || !rank || rank > perk->ranks)
            return false;
        aPlayer.AddPerk(perk, rank);
    }
    return true;
}

bool ApplySpells(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove, std::span<const uint32_t> aAdd)
{
    ENGINE_FUNCTION(removeSpell, 38717);
    for (const auto id : aRemove)
    {
        auto* spell = static_cast<SpellItem*>(Form(id, FormType::Spell));
        if (!spell || !removeSpell(&aPlayer, spell))
            return false;
    }
    for (const auto id : aAdd)
    {
        auto* spell = static_cast<SpellItem*>(Form(id, FormType::Spell));
        if (!spell || !aPlayer.AddSpell(spell))
            return false;
    }
    return true;
}
} // namespace Coop::Native
