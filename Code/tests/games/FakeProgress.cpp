#include <core/CharacterRecords.h>
#include <core/MenuEvent.h>
#include <join/PlayerEffectRules.h>
#include <CheckedPlacement.h>
#include <core/PlayerDeathEvent.h>
#include "FakeEngine.h"
#include "FakeDialogue.h"
#include <actorstate/FactionsChangeEvent.h>
#include <core/PlayerTravelQueuedEvent.h>
#include <scripts/StoryEvents.h>

#include <items/ContainerChangeEvent.h>
#include <core/DifficultyChangeEvent.h>
#include <items/PartyItems.h>
#include <world/ActivateEvent.h>
#include <combat/AddTargetEvent.h>
#include <actorstate/AiStateChangeEvent.h>
#include <magic/EffectVisualsChangeEvent.h>
#include <items/EquipmentChangeEvent.h>
#include <actorstate/HealthChangeEvent.h>
#include <characters/ActorValueChangeEvent.h>
#include <characters/ActorDeathChangeEvent.h>
#include <characters/ReferenceLoadedEvent.h>
#include <actorstate/DeathActions.h>
#include <combat/HitEvent.h>
#include <magic/ProjectileLaunchedEvent.h>
#include <magic/SpellCastEvent.h>
#include <items/InventoryChangeEvent.h>
#include <world/LockChangeEvent.h>
#include <items/LooseItemEvents.h>
#include <scripts/CallEndedEvent.h>
#include <scripts/RoutedCallEvent.h>
#include <core/PlayerProgressEvent.h>
#include <core/EngineNames.h>
#include <travel/RemoveWaypointEvent.h>
#include <travel/SetWaypointEvent.h>
#include <time/TimeScaleEvent.h>
#include <core/GridCells.h>
#include <scripts/PartyNatives.h>
#include <scripts/SystemQuests.h>
#include <scripts/SystemQuestLearnedEvent.h>
#include <core/ScriptValues.h>
#include <array>
#include <ranges>
#include <cstdio>
#include <items/Overrides.h>
#include <join/GameLoadedEvent.h>
#include <core/MenuEvent.h>
#include <join/PlayerEffectRules.h>
#include <core/PlayerFormChangeEvent.h>
#include <join/SaveService.h>
#include <Wire/Buffer.h>
#include <core/World.h>
#include <core/FormIds.h>

using namespace PartyRules;

namespace
{
// The skills' actor values from 6 on, as Papyrus names them (ActorValueInfo).
constexpr std::array<std::string_view, 18> kSkills{
    "OneHanded",  "TwoHanded",  "Marksman",    "Block",    "Smithing",    "HeavyArmor",
    "LightArmor", "Pickpocket", "Lockpicking", "Sneak",    "Alchemy",     "Speechcraft",
    "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration", "Enchanting"};
constexpr std::array<std::pair<std::string_view, int32_t>, 4> kStats{{{"Health", 24}, {"Magicka", 25}, {"Stamina", 26}, {"CarryWeight", 32}}};

template <class T> T ArgumentOf(const LocalCall& acCall, size_t aIndex, const T& aDefault = {})
{
    const auto* pValue = aIndex < acCall.Arguments.size() ? std::get_if<T>(&acCall.Arguments[aIndex]) : nullptr;
    return pValue ? *pValue : aDefault;
}

int32_t SkillOf(const LocalCall& acCall)
{
    const auto cName = ArgumentOf<std::string>(acCall, 0);
    const auto cIt = std::ranges::find_if(kSkills, [&](std::string_view aSkill) { return SameName(cName, aSkill); });
    return cIt == kSkills.end() ? -1 : 6 + static_cast<int32_t>(cIt - kSkills.begin());
}
} // namespace

void FakeEngine::TakeProgress(const LocalCall& acCall, uint32_t aActor)
{
    const auto cIs = [&](std::string_view aFunction) { return SameName(acCall.Function, aFunction); };
    const uint32_t cForm = ArgumentOf<LocalForm>(acCall, 0).FormId;
    const bool cPlayer = aActor == kPlayer;
    if (cIs("TeachWord") || cIs("UnlockWord"))
    {
        if (cIs("TeachWord"))
            ++WordsLearnedShown;
        WordsKnown.insert(cForm);
        if (cIs("UnlockWord"))
            WordsUnlocked.insert(cForm);
        return;
    }
    if (cIs("SetRace"))
    {
        if (cPlayer)
            PlayerSwitchesRace(cForm);
        else
            Npcs[Actors.at(aActor).Base].Race = cForm;
        return;
    }
    if (cIs("AddToFaction") || cIs("SetFactionRank") || cIs("RemoveFromFaction"))
    {
        if (cIs("RemoveFromFaction"))
            Factions[aActor].erase(cForm);
        else
            Factions[aActor][cForm] = ArgumentOf<int32_t>(acCall, 1);
        // FactionEvents' hooks on 37686/37688/37677: the engine raises nothing itself.
        World::Get().GetRunner().Trigger(FactionsChangeEvent{aActor});
    }
    else if (cIs("AddSpell"))
        AddedSpells[aActor].insert(cForm);
    else if (cIs("RemoveSpell"))
        AddedSpells[aActor].erase(cForm);
    else if (cIs("ModActorValue") && SameName(ArgumentOf<std::string>(acCall, 0), "DragonSouls"))
    {
        const float cAmount = ArgumentOf<float>(acCall, 1);
        Souls[aActor] += cAmount;
        if (cPlayer && cAmount > 0.f)
            ++SoulsAbsorbedShown;
    }
    else if (cPlayer)
    {
        RewardCalls.push_back(acCall);
        if (cIs("AdvanceSkill"))
            RewardExperience[SkillOf(acCall)] += ArgumentOf<float>(acCall, 1) * RewardMultiplier;
        else if (cIs("IncrementSkill") || cIs("IncrementSkillBy"))
            RewardLevels[SkillOf(acCall)] += cIs("IncrementSkill") ? 1u : static_cast<uint32_t>(ArgumentOf<int32_t>(acCall, 1));
        else if (cIs("AddPerkPoints"))
            RewardPoints += ArgumentOf<int32_t>(acCall, 0);
        else if (cIs("AddPerk"))
        {
            RewardPerks.insert(cForm);
            const auto cId = SessionIdOf(cForm);
            if (std::ranges::none_of(Player.Perks, [&](const auto& cPerk) { return cPerk.Id == cId; }))
                Player.Perks.push_back({cId, 1});
        }
        else if (cIs("RemovePerk"))
        {
            RewardPerks.erase(cForm);
            std::erase_if(Player.Perks, [&](const auto& cPerk) { return cPerk.Id == SessionIdOf(cForm); });
        }
        else if (cIs("ModActorValue"))
            for (const auto& [cName, cValue] : kStats)
                if (SameName(ArgumentOf<std::string>(acCall, 0), cName))
                    RewardStats[cValue] += ArgumentOf<float>(acCall, 1);
    }
}

void FakeEngine::TeachesWord(uint32_t aWord, uint32_t aCause)
{
    RunScript({.Class = "Game", .Function = "TeachWord", .Arguments = {LocalForm{aWord}}}, aCause);
}

void FakeEngine::UnlocksWord(uint32_t aWord, uint32_t aCause)
{
    RunScript({.Class = "Game", .Function = "UnlockWord", .Arguments = {LocalForm{aWord}}}, aCause);
}

// The engine's own, in the Magic menu: no script, so this player's own.
void FakeEngine::SpendsSoul(uint32_t aWord)
{
    if (Souls[kPlayer] < 1.f || !WordsKnown.contains(aWord) || !WordsUnlocked.insert(aWord).second)
        return;
    Souls[kPlayer] -= 1.f;
}

void FakeEngine::ModifiesSouls(uint32_t aActor, float aAmount, uint32_t aCause)
{
    RunScript({.Class = "Actor", .Function = "ModActorValue", .Self = LocalForm{aActor}, .Arguments = {std::string("DragonSouls"), aAmount}},
              aCause);
}

void FakeEngine::SetsFaction(uint32_t aActor, uint32_t aFaction, int32_t aRank, uint32_t aCause, bool aStory, uint32_t aQuest)
{
    LocalCall call{.Class = "Actor", .Function = aRank < 0 ? "RemoveFromFaction" : "SetFactionRank", .Self = LocalForm{aActor},
                   .Arguments = {LocalForm{aFaction}}};
    if (aRank >= 0)
        call.Arguments.emplace_back(aRank);
    RunScript(call, aCause, aStory, BodyQuests.contains(aQuest));
}

Perks FakeEngine::GetPlayerPerks() const noexcept
{
    Perks perks{Player.Perks};
    if (const auto it = AddedSpells.find(kPlayer); it != AddedSpells.end())
        for (const uint32_t cSpell : it->second)
            if (const auto cId = ToSession(cSpell))
                perks.Spells.push_back(*cId);
    return perks;
}

void FakeEngine::SetCopyPerks(const CopyActor& acCopy, const Perks& acPerks) noexcept
{
    ActorPerks[acCopy.FormId()] = acPerks.Ranks;
    auto& spells = AddedSpells[acCopy.FormId()];
    spells.clear();
    for (const GameId& cId : acPerks.Spells)
        spells.insert(ToGame(cId));
}

void FakeEngine::AddsSpell(uint32_t aActor, uint32_t aSpell, bool aAdded, uint32_t aCause, bool aStory, uint32_t aQuest)
{
    RunScript({.Class = "Actor", .Function = aAdded ? "AddSpell" : "RemoveSpell", .Self = LocalForm{aActor}, .Arguments = {LocalForm{aSpell}}},
              aCause, aStory, BodyQuests.contains(aQuest));
}

bool FakeEngine::OwnItem(const Inventory::Entry& acEntry) const noexcept
{
    return PartyItems::OwnItem(acEntry, GetFormType(::ItemForm(acEntry.BaseId)));
}

PlayerRecord FakeEngine::ReadPlayer() const noexcept
{
    PlayerRecord record = Player;
    // As JoinBridge: the engine's own state of its player (PlayerSaveState::Read).
    record.Own = Own;
    if (!TimedEffects.empty())
    {
        record.Own.Present = true;
        record.Own.Effects.clear();
        for (const TimedEffect& cEffect : TimedEffects)
        {
            const auto& cForm = Spell(cEffect.Spell);
            if (!PlayerEffectRules::ShouldCarryTimedEffect(cForm.Archetype, cForm.CastType, cForm.DeliveryType))
                continue;
            if (const auto cId = ToSession(cEffect.Spell))
                record.Own.Effects.push_back({*cId, cEffect.Index, cEffect.Elapsed, cEffect.Duration});
        }
    }
    if (record.Name.empty()) record.Name = Name;
    const Actor& cPlayer = Actors.at(kPlayer);
    // As JoinBridge: what the player carries, from its inventory, its own stacks only and the world's it wears; no place.
    // Its souls and the words it unlocked.
    record.Items = cPlayer.Items;
    record.Items.CurrentMagicEquipment = HeldMagic(kPlayer);
    record.WornParty.clear();
    for (const auto& cEntry : record.Items.Entries)
        if (cEntry.IsWorn() && !OwnItem(cEntry))
            record.WornParty.push_back({cEntry.BaseId, cEntry.ExtraName, cEntry.ExtraWornLeft});
    std::erase_if(record.Items.Entries, [this](const Inventory::Entry& acEntry) { return !OwnItem(acEntry); });
    record.Recipes = World::Get().GetRecipes().Of(record.Items);
    std::erase_if(record.Values, [](const PlayerRecord::Value& acValue) { return acValue.Index == 133; });
    record.Values.push_back({133, Souls.contains(kPlayer) ? Souls.at(kPlayer) : 0.f});
    for (const auto& [cIndex, cValue] : RewardStats)
    {
        std::erase_if(record.PermanentValues, [&](const PlayerRecord::Value& acValue) { return acValue.Index == cIndex; });
        record.PermanentValues.push_back({static_cast<uint8_t>(cIndex), cValue});
    }
    record.Words.clear();
    for (const uint32_t cWord : WordsUnlocked)
        record.Words.push_back(GameId(0, cWord));
    if (const auto cSpells = AddedSpells.find(kPlayer); cSpells != AddedSpells.end())
        for (const uint32_t cSpell : cSpells->second)
            if (std::ranges::find(record.Spells, GameId(0, cSpell)) == record.Spells.end())
                record.Spells.push_back(GameId(0, cSpell));
    // As JoinBridge: its own system quests' instances.
    record.Extras.erase(SystemQuestState::kExtra);
    if (SystemQuestList.Any())
        record.Extras[SystemQuestState::kExtra] = ReadSystemQuests();
    return record;
}

void FakeEngine::CastSpellImmediate(uint32_t aSpell) noexcept
{
    const auto& cForm = Spell(aSpell);
    PlayerCasters[3] = aSpell;
    if ((cForm.DeliveryType == 4 && !AimingFloor) || MissImmediateCast)
        return;
    PlayerCasters[3] = 0;
    TimedEffects.push_back({aSpell, 0, 0.f, 60.f});
    if (cForm.Summons)
        Casts.push_back({kPlayer, aSpell, 3, kPlayer});
}

void FakeEngine::FinishCast() noexcept
{
    PlayerCasters[3] = 0;
}

void FakeEngine::ApplyPlayer(const PlayerRecord& acRecord) noexcept
{
    Actor& cPlayer = Actors.at(kPlayer);
    Player = acRecord;
    Player.Account.clear();
    Player.CharacterId = 0;
    Player.LastWorld.clear();
    Player.WornParty.clear();
    Player.Own = {};
    Player.Items = {};
    // SetActorInventory's RemoveAllItems: every stack's ExtraHotkey goes with the save's player's items.
    Own.FavoriteItems.clear();
    // As JoinBridge: the record's own state over the save's player's (PlayerSaveState::Apply), none from an old record.
    if (acRecord.Own.Present)
    {
        Own = acRecord.Own;
        Own.Effects.clear();
        TimedEffects.clear();
        for (const PlayerOwnState::Effect& cEffect : acRecord.Own.Effects)
        {
            const uint32_t cSpell = ToGame(cEffect.Spell);
            const auto& cForm = Spell(cSpell);
            if (!PlayerEffectRules::ShouldCarryTimedEffect(cForm.Archetype, cForm.CastType, cForm.DeliveryType))
                continue;
            PlayerEffectRules::CastAndFinishIfStuck(
                [&] { CastSpellImmediate(cSpell); },
                [&] { return PlayerCasters[3] != 0; },
                [&] { FinishCast(); });
            if (!TimedEffects.empty() && TimedEffects.back().Spell == cSpell)
            {
                TimedEffects.back().Index = cEffect.Index;
                TimedEffects.back().Elapsed = cEffect.Elapsed;
                TimedEffects.back().Duration = cEffect.Duration;
                Own.Effects.push_back(cEffect);
            }
        }
    }
    for (const Recipe& cRecipe : acRecord.Recipes)
        World::Get().GetRecipes().Learn(cRecipe);
    // As JoinBridge's ApplyItems: everything the save's player had equipped comes off (Actor::UnEquipAll), its own
    // stacks go, the record's own come with what they wear, then the world's stacks it wore go on again.
    std::erase_if(cPlayer.Items.Entries, [this](const Inventory::Entry& acEntry) { return OwnItem(acEntry); });
    for (auto& entry : cPlayer.Items.Entries)
        entry.ExtraWorn = entry.ExtraWornLeft = false;
    for (const auto& cEntry : acRecord.Items.Entries)
        if (cEntry.Count > 0 && OwnItem(cEntry))
            cPlayer.Items.Entries.push_back(cEntry);
    cPlayer.Items.CurrentMagicEquipment = acRecord.Items.CurrentMagicEquipment;
    for (const PlayerRecord::Worn& cWorn : acRecord.WornParty)
        for (auto& entry : cPlayer.Items.Entries)
            if (entry.BaseId == cWorn.Base && entry.ExtraName == cWorn.Name && !OwnItem(entry))
            {
                (cWorn.Left ? entry.ExtraWornLeft : entry.ExtraWorn) = true;
                break;
            }
    // The hands hold what the record wears there (a two-hander both), then its spells (SetMagicEquipment 38896).
    cPlayer.HeldWeapons[0] = cPlayer.HeldWeapons[1] = cPlayer.HeldSpells[0] = cPlayer.HeldSpells[1] = 0;
    if (ActorHas3D(kPlayer))
    {
        for (const auto& cEntry : cPlayer.Items.Entries)
        {
            const uint32_t cItem = ::ItemForm(cEntry.BaseId);
            const auto cForm = ItemForms.find(cItem);
            if (cForm == ItemForms.end() || (cForm->second.Type != kWeapon && cForm->second.Type != kLight))
                continue;
            if (cEntry.ExtraWornLeft)
                cPlayer.HeldWeapons[0] = cItem;
            if (cEntry.ExtraWorn)
            {
                cPlayer.HeldWeapons[1] = cItem;
                if (cForm->second.TwoHanded)
                    cPlayer.HeldWeapons[0] = cItem;
            }
        }
        for (const auto& [cHand, cSpell] : {std::pair{0u, acRecord.Items.CurrentMagicEquipment.LeftHandSpell},
                                            std::pair{1u, acRecord.Items.CurrentMagicEquipment.RightHandSpell}})
            if (cSpell)
                cPlayer.HeldSpells[cHand] = ::ItemForm(cSpell), cPlayer.HeldWeapons[cHand] = 0; // one object a hand
    }
    AddedSpells[kPlayer].clear();
    for (const auto& cSpell : acRecord.Spells)
        AddedSpells[kPlayer].insert(cSpell.BaseId);
    // As JoinBridge: its own souls and unlocked words, replacing the save's purchased flags with no HUD.
    for (const PlayerRecord::Value& cValue : acRecord.Values)
        if (cValue.Index == 133)
            Souls[kPlayer] = cValue.Base;
    WordsUnlocked.clear();
    for (const GameId& cWord : acRecord.Words)
        WordsUnlocked.insert(cWord.BaseId);
    RewardStats.clear();
    for (const PlayerRecord::Value& cValue : acRecord.PermanentValues)
        RewardStats[cValue.Index] = cValue.Base;
    Player.Words.clear();
    // As JoinBridge: at the record's place (kept in the host's save), else where the save put it, the host's spot.
    if (HasPlace(acRecord))
    {
        cPlayer.Cell = acRecord.Cell.BaseId;
        std::ranges::copy(acRecord.Position, cPlayer.Position);
    }
    Player.Cell = {};
    Player.WorldSpace = {};
    Player.Position = {};
    const auto cQuests = acRecord.Extras.find(SystemQuestState::kExtra);
    ApplySystemQuests(cQuests != acRecord.Extras.end() ? cQuests->second : std::string{});
    Player.Extras.erase(SystemQuestState::kExtra);
}

std::optional<IJoinBridge::SaveFiles> FakeEngine::SaveNow(const std::string& acName) noexcept
{
    if (MadeSave)
        return *std::exchange(MadeSave, std::nullopt);
    if (!PendingSave)
        PendingSave = acName;
    return std::nullopt;
}

bool FakeEngine::WriteAndLoad(const std::string& acName, const SaveFiles& acFiles) noexcept
{
    WritesSaveFile(acName, acFiles);
    if (FailsCoSaveWrite)
        return false;
    PendingLoad = {acName, acFiles};
    return true;
}

// The save's game file is the player's record; its co-save the records SaveService writes.
