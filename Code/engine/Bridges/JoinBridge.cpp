#include <join/GameLoadFailedEvent.h>
#include <chrono>
#include <core/World.h>
#include <Bridges/JoinBridge.h>
#include <CreationStart.h>
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>

#include <Breadcrumbs.h>
#include <core/FormIds.h>
#include <Forms/BGSPerk.h>
#include <Forms/SpellItem.h>
#include <Forms/TESNPC.h>
#include <Forms/TESRace.h>
#include <Forms/TESShout.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <FormState.h>
#include <CheckedPlacement.h>
#include <Havok/Raycast.h>
#include <Structs/GridCellCoords.h>
#include <Interface/UI.h>
#include <Misc/TintMask.h>
#include <PlayerCharacter.h>
#include <PlayerSaveState.h>
#include <RTTI.h>
#include <SaveLoadManager.h>
#include <Utils.h>
#include <core/MainLoopTasks.h>
#include <scripts/SystemQuests.h>
#include <Structs/SystemQuestState.h>
#include <DragonSouls.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <core/ItemIds.h>
#include <items/Overrides.h>
#include <items/PartyItems.h>

#include <fstream>
#include <random>

namespace
{
constexpr uint32_t kFactions = 1u << 6;
constexpr uint32_t kStamina = 26;
constexpr uint32_t kFirstSkill = 6;
constexpr uint32_t kCarryWeight = 32;
constexpr uint32_t kDragonSouls = 133;
// Health, magicka, stamina and carry weight: their permanent values too (a reward's ModActorValue raises them).
constexpr uint32_t kPermanentValues[] = {24, 25, kStamina, kCarryWeight};

// The shouts on a player's base (its TESSpellList, the record's base section).
std::vector<TESShout*> ShoutsOf(const TESNPC& acBase) noexcept
{
    const auto* cpLists = acBase.spellList.lists;
    if (!cpLists || !cpLists->shouts)
        return {};
    std::vector<TESShout*> shouts;
    for (uint32_t i = 0; i < cpLists->shoultCount; ++i)
        if (cpLists->shouts[i])
            shouts.push_back(cpLists->shouts[i]);
    return shouts;
}

std::optional<std::string> ReadFile(const std::filesystem::path& acPath) noexcept
{
    std::ifstream file(acPath, std::ios::binary | std::ios::ate);
    if (!file)
        return std::nullopt;
    const auto cSize = file.tellg();
    if (cSize < 0 || cSize > SaveTransfer::kMaxSave)
        return std::nullopt;
    std::string data(static_cast<size_t>(cSize), '\0');
    file.seekg(0);
    if (!file.read(data.data(), static_cast<std::streamsize>(data.size())))
        return std::nullopt;
    return data;
}

bool WriteFile(const std::filesystem::path& acPath, const std::string& acData) noexcept
{
    std::ofstream file(acPath, std::ios::binary | std::ios::trunc);
    file.write(acData.data(), static_cast<std::streamsize>(acData.size()));
    return static_cast<bool>(file);
}

TESNPC* PlayerBase(PlayerCharacter* apPlayer) noexcept
{
    return apPlayer ? Cast<TESNPC>(apPlayer->baseForm) : nullptr;
}

// The record's ids, for this game.
template <class T> T* FormOf(const GameId& acId) noexcept
{
    return Cast<T>(TESForm::GetById(ToGame(acId)));
}

// A stack the player's own record keeps (PartyItems::OwnItem): its form's type decides a key.
bool IsOwn(const Inventory::Entry& acEntry) noexcept
{
    const TESForm* cpForm = TESForm::GetById(ItemForm(acEntry.BaseId));
    return PartyItems::OwnItem(acEntry, cpForm ? static_cast<uint8_t>(cpForm->formType) : 0);
}

// The record's items over the save's player's: own stacks swapped, the world's kept (inventory-changes.md,
// "What a join's inventory apply leaves on the player").
void ApplyItems(PlayerCharacter& aPlayer, const PlayerRecord& acRecord) noexcept
{
    {
        ScopedInventoryOverride inventory;
        ScopedEquipOverride equip;
        for (Inventory::Entry entry : aPlayer.GetActorInventory().Entries)
        {
            auto* pObject = Cast<TESBoundObject>(TESForm::GetById(ItemForm(entry.BaseId)));
            if (!pObject || entry.Count <= 0)
                continue;
            if (IsOwn(entry))
            {
                entry.Count = -entry.Count;
                aPlayer.AddOrRemoveItem(entry, true);
            }
            else if (entry.IsWorn())
            {
                TESForm* pSlot = entry.ExtraWornLeft ? DefaultObjectManager::Get().leftEquipSlot : nullptr;
                EquipManager::Get()->UnEquip(&aPlayer, pObject, aPlayer.FindCarriedStack(*pObject, entry), 1, pSlot, false, true, false, false, nullptr);
            }
        }
        // An older record may still hold the world's stacks: the save's are the ones this world has.
        for (const Inventory::Entry& cEntry : acRecord.Items.Entries)
            if (cEntry.Count > 0 && IsOwn(cEntry))
                aPlayer.AddOrRemoveItem(cEntry, true);
    }
    aPlayer.SetMagicEquipment(acRecord.Items.CurrentMagicEquipment);
    // The same world stack (its name, a [Q] tag) in the same hand; a plain stack of that base is not it. 38894.
    const Inventory cCarried = aPlayer.GetActorInventory();
    for (const PlayerRecord::Worn& cWorn : acRecord.WornParty)
    {
        const Inventory::Entry cStack{.BaseId = cWorn.Base, .Count = 1, .ExtraName = cWorn.Name};
        auto* pObject = Cast<TESBoundObject>(TESForm::GetById(ItemForm(cWorn.Base)));
        ExtraDataList* pList = pObject ? aPlayer.FindCarriedStack(*pObject, cStack) : nullptr;
        const bool cUnnamed = cWorn.Name.empty() && std::ranges::any_of(cCarried.Entries, [&](const Inventory::Entry& acEntry) {
            return acEntry.BaseId == cWorn.Base && acEntry.Count > 0 && acEntry.ExtraName.empty() && !IsOwn(acEntry);
        });
        if (!pObject || (!pList && !cUnnamed))
            continue;
        TESForm* pSlot = cWorn.Left ? DefaultObjectManager::Get().leftEquipSlot : nullptr;
        EquipManager::Get()->Equip(&aPlayer, pObject, pList, 1, pSlot, false, false, true, false);
    }
}

// The record's place in this game: outdoors its worldspace's cell at its position, indoors its cell.
TESObjectCELL* PlaceCell(const PlayerRecord& acRecord) noexcept
{
    if (acRecord.WorldSpace)
    {
        TESWorldSpace* pWorldSpace = FormOf<TESWorldSpace>(acRecord.WorldSpace);
        const auto cCoordinates = GridCellCoords::CalculateGridCellCoords(acRecord.Position[0], acRecord.Position[1]);
        return pWorldSpace ? pWorldSpace->LoadCell(cCoordinates.X, cCoordinates.Y) : nullptr;
    }
    return acRecord.Cell ? FormOf<TESObjectCELL>(acRecord.Cell) : nullptr;
}
} // namespace

bool JoinBridge::BeginCharacterCreation() noexcept { return CreationStart::Begin(); }
void JoinBridge::CancelCharacterCreation() noexcept { CreationStart::Cancel(); }
IJoinBridge::Creation JoinBridge::PollCharacterCreation() noexcept { return CreationStart::Poll(); }

bool JoinBridge::IsAtMainMenu() const noexcept
{
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen("Main Menu");
}

void JoinBridge::ReturnToMainMenu() noexcept
{
    MainLoopTasks::Queue([] {
        POINTER_SKYRIMSE(void(), s_quit, 55490); // papyrus::Game::QuitToMainMenu, no arguments read
        s_quit();
    });
}

// Kept beside the saves: My Games/Skyrim Special Edition/SkyrimCoop/player_id.
std::string JoinBridge::PlayerId() noexcept
{
    if (!m_playerId.empty())
        return m_playerId;
    const auto cSaves = BGSSaveLoadManager::SaveFilePath("player").parent_path();
    const auto cPath = cSaves.parent_path() / "SkyrimCoop" / "player_id";
    if (auto id = ReadFile(cPath); id && id->size() == 19 && id->starts_with("id:"))
        return m_playerId = *id;
    std::random_device random;
    const uint64_t cValue = (static_cast<uint64_t>(random()) << 32) | random();
    std::string id = std::format("id:{:016x}", cValue);
    std::error_code error;
    std::filesystem::create_directories(cPath.parent_path(), error);
    if (!WriteFile(cPath, id))
        spdlog::warn("JoinBridge: could not keep the player id in {}", cPath.string());
    return m_playerId = id;
}

namespace
{
// On the main thread between frames: the save and its two files.
std::optional<IJoinBridge::SaveFiles> MakeSave(const std::string& acName) noexcept
{
    const auto cStarted = std::chrono::steady_clock::now();
    BGSSaveLoadManager* pManager = BGSSaveLoadManager::Get();
    const auto cGame = BGSSaveLoadManager::SaveFilePath(acName.c_str());
    if (!pManager || cGame.empty() || !pManager->Save(acName.c_str()))
        return std::nullopt;
    auto coSave = cGame;
    coSave.replace_extension(".skse");
    auto game = ReadFile(cGame);
    auto files = game ? std::optional<IJoinBridge::SaveFiles>({std::move(*game), ReadFile(coSave).value_or("")}) : std::nullopt;
    // Not one of the host's own saves: gone from its list once read.
    std::error_code error;
    std::filesystem::remove(cGame, error);
    std::filesystem::remove(coSave, error);
    if (files)
        spdlog::info("JoinBridge: saved {} ({} and {} bytes) in {:.1f} ms", acName, files->Game.size(), files->CoSave.size(),
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cStarted).count());
    return files;
}
} // namespace

std::optional<IJoinBridge::SaveFiles> JoinBridge::SaveNow(const std::string& acName) noexcept
{
    std::scoped_lock lock(m_pSave->Lock);
    if (m_pSave->Done)
    {
        m_pSave->Done = false;
        return std::exchange(m_pSave->Files, std::nullopt);
    }
    if (!m_pSave->Pending)
    {
        m_pSave->Pending = true;
        MainLoopTasks::Queue([pSave = m_pSave, cName = acName] {
            auto files = MakeSave(cName);
            std::scoped_lock saveLock(pSave->Lock);
            pSave->Files = std::move(files);
            pSave->Pending = false;
            pSave->Done = true;
        });
    }
    return std::nullopt;
}

bool JoinBridge::WriteAndLoad(const std::string& acName, const SaveFiles& acFiles) noexcept
{
    const auto cGame = BGSSaveLoadManager::SaveFilePath(acName.c_str());
    if (cGame.empty())
        return false;
    auto coSave = cGame;
    coSave.replace_extension(".skse");
    std::error_code error;
    std::filesystem::create_directories(cGame.parent_path(), error);
    if (!WriteFile(cGame, acFiles.Game) || !WriteFile(coSave, acFiles.CoSave))
    {
        spdlog::error("JoinBridge: could not write {}", cGame.string());
        return false;
    }
    MainLoopTasks::Queue([cName = acName, cPath = cGame.string()] {
        BGSSaveLoadManager* pManager = BGSSaveLoadManager::Get();
        spdlog::info("JoinBridge: loading {}", cPath);
        if (!pManager || !pManager->Load(cName.c_str()))
        {
            spdlog::error("JoinBridge: the engine did not load {}", cPath);
            World::Runner().Trigger(GameLoadFailedEvent{cName});
        }
    });
    return true;
}

PlayerRecord JoinBridge::ReadPlayer() const noexcept
{
    PlayerRecord record;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pBase = PlayerBase(pPlayer);
    if (!pBase)
        return record;

    record.Name = pBase->GetName();
    record.Level = pPlayer->GetLevel();
    record.BaseFlags = kBaseFlags;
    if (!FormState::Save(*pBase, kBaseFlags, record.Base))
        spdlog::warn("JoinBridge: the player's base was not readable (a save or load runs)");
    record.Weight = pBase->weight;

    for (const TintMask* cpTint : pPlayer->baseTints)
    {
        if (!cpTint)
            continue;
        const char* cpTexture = cpTint->texture ? cpTint->texture->name.AsAscii() : nullptr;
        record.FaceTints.Entries.push_back({cpTexture ? cpTexture : "", cpTint->alpha, cpTint->color, cpTint->type});
    }

    if (const Skills* cpSkills = pPlayer->pSkills ? *pPlayer->pSkills : nullptr)
    {
        record.LevelExperience = cpSkills->xp;
        record.LevelThreshold = cpSkills->levelThreshold;
        for (size_t i = 0; i < PlayerRecord::kSkillCount; ++i)
        {
            const auto& cSkill = cpSkills->skills[i];
            record.Skills[i] = {cSkill.level, cSkill.xp, cSkill.levelThreshold, cpSkills->legendaryLevels[i]};
        }
    }
    record.PerkPoints = pPlayer->perkPoints;
    record.Perks = World::Get().GetActorBridge().GetPlayerPerks().Ranks;
    for (uint32_t i = 0; i < pPlayer->addedSpells.size; ++i)
        if (const SpellItem* cpSpell = pPlayer->addedSpells.Get(i))
            if (const auto cId = ToSession(cpSpell->formID))
                record.Spells.push_back(*cId);

    ActorValueOwner& values = EngineVirtual(pPlayer->actorValueOwner);
    for (uint32_t i = kFirstSkill; i <= kStamina; ++i)
        record.Values.push_back({static_cast<uint8_t>(i), values.GetBaseValue(i)});
    record.Values.push_back({static_cast<uint8_t>(kCarryWeight), values.GetBaseValue(kCarryWeight)});
    for (const uint32_t cIndex : kPermanentValues)
        record.PermanentValues.push_back({static_cast<uint8_t>(cIndex), values.GetPermanentValue(cIndex)});
    // Its own souls and the words it unlocked (docs/design/dragonborn.md): the save's are another player's.
    record.Values.push_back({static_cast<uint8_t>(kDragonSouls), values.GetValue(kDragonSouls)});
    if (const TESNPC* cpBase = PlayerBase(pPlayer))
        for (const TESShout* cpShout : ShoutsOf(*cpBase))
            for (const TESShout::Variation& cVariation : cpShout->variations)
                if (cVariation.word && (cVariation.word->flags & TESForm::UNLOCKED))
                    if (const auto cId = ToSession(cVariation.word->formID))
                        record.Words.push_back(*cId);

    // Its own stacks; the world's it wears, to wear again over another save's (PartyItems::OwnItem).
    record.Items = pPlayer->GetActorInventory();
    for (const Inventory::Entry& cEntry : record.Items.Entries)
        if (cEntry.IsWorn() && !IsOwn(cEntry))
            record.WornParty.push_back({cEntry.BaseId, cEntry.ExtraName, cEntry.ExtraWornLeft});
    record.Items.RemoveByFilter([](const Inventory::Entry& acEntry) { return !IsOwn(acEntry); });
    record.Recipes = World::Get().GetRecipes().Of(record.Items);
    // Its own system quests' instances (docs/design/system-quests.md): the save's are the host's player's.
    if (SystemQuests::Any())
        record.Extras[SystemQuestState::kExtra] = SystemQuests::ReadState();
    // What its save would keep of it beside the character: favorites, damage, effects, cooldowns, trainings, view.
    record.Own = PlayerSaveState::Read(*pPlayer);
    return record;
}

void JoinBridge::ApplyPlayer(const PlayerRecord& acRecord) noexcept
{
    Breadcrumbs::Record("JoinBridge::ApplyPlayer", acRecord.Level);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pBase = PlayerBase(pPlayer);
    if (!pBase)
        return;

    // The save's shouts are the party's words' (docs/design/dragonborn.md): the record's base brings only its own.
    const std::vector<TESShout*> cPartyShouts = ShoutsOf(*pBase);
    // The base first: name, race, sex, face, level, base spells and shouts; recorded as changed for saves and copies.
    const uint32_t cFlags = acRecord.BaseFlags & ~kFactions;
    if (!acRecord.Base.empty() && FormState::Load(*pBase, cFlags, acRecord.Base))
        pBase->MarkChanged(cFlags);
    else
        spdlog::warn("JoinBridge: the record's base did not load ({} bytes)", acRecord.Base.size());
    pBase->weight = acRecord.Weight; // the body follows on QueueUpdate below
    if (TESRace* pRace = pBase->raceForm.race; pRace && pRace != pPlayer->race)
        pPlayer->SwitchRace(pRace, true);

    // The masks of the record's race and sex (the save's player had its own), then the record's colours on them.
    pPlayer->RebuildTintMasks();
    for (const Tints::Entry& cTint : acRecord.FaceTints.Entries)
        for (TintMask* pTint : pPlayer->baseTints)
        {
            const char* cpTexture = pTint && pTint->texture ? pTint->texture->name.AsAscii() : nullptr;
            if (cpTexture && cTint.Name == cpTexture) // by texture: masks loaded from a save have no type
            {
                pTint->color = cTint.Color;
                pTint->alpha = cTint.Alpha;
            }
        }

    if (Skills* pSkills = pPlayer->pSkills ? *pPlayer->pSkills : nullptr)
    {
        pSkills->xp = acRecord.LevelExperience;
        pSkills->levelThreshold = acRecord.LevelThreshold;
        for (size_t i = 0; i < PlayerRecord::kSkillCount; ++i)
        {
            const auto& cSkill = acRecord.Skills[i];
            pSkills->skills[i] = {cSkill.Level, cSkill.Experience, cSkill.Threshold};
            pSkills->legendaryLevels[i] = cSkill.Legendary;
        }
    }
    ActorValueOwner& values = EngineVirtual(pPlayer->actorValueOwner);
    for (const PlayerRecord::Value& cValue : acRecord.Values)
        if ((cValue.Index >= kFirstSkill && cValue.Index <= kStamina) || cValue.Index == kCarryWeight)
            values.SetBaseValue(cValue.Index, cValue.Base);
    {
        // Its own souls and unlocked words, with no HUD or DragonSoulsGained: nothing was gained.
        const DragonSouls::ScopedSilence cSilence;
        for (const PlayerRecord::Value& cValue : acRecord.Values)
            if (cValue.Index == kDragonSouls)
                pPlayer->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, kDragonSouls, cValue.Base);
        // TESForm::SetUnlocked (14640): the host's purchased flags came with its save, not this character.
        for (TESShout* pShout : cPartyShouts)
            for (const TESShout::Variation& cVariation : pShout->variations)
                if (cVariation.word && (cVariation.word->flags & TESForm::UNLOCKED))
                {
                    cVariation.word->flags &= ~TESForm::UNLOCKED;
                    cVariation.word->MarkChanged(1);
                }
        for (const GameId& cWord : acRecord.Words)
            if (TESForm* pWord = TESForm::GetById(ToGame(cWord)); pWord && pWord->formType == FormType::WordOfPower)
                pPlayer->UnlockWord(pWord);
        for (TESShout* pShout : cPartyShouts)
            pPlayer->AddShout(pShout);
    }
    for (const PlayerRecord::Value& cValue : acRecord.PermanentValues)
        if (std::ranges::find(kPermanentValues, cValue.Index) != std::end(kPermanentValues))
            pPlayer->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, cValue.Index, cValue.Base);
    pPlayer->perkPoints = acRecord.PerkPoints;

    // Perks and added spells: the save's player's go, the record's come (a perk's removal is queued, so shared ones stay).
    std::vector<BGSPerk*> drop;
    for (const PlayerCharacter::PerkRank* cpPerk : pPlayer->perkRanks)
        if (cpPerk && cpPerk->perk)
        {
            const auto cId = ToSession(cpPerk->perk->formID);
            if (std::ranges::none_of(acRecord.Perks, [&](const PlayerRecord::Perk& acPerk) { return cId && acPerk.Id == *cId; }))
                drop.push_back(cpPerk->perk);
        }
    for (BGSPerk* pPerk : drop)
        pPlayer->RemovePerk(pPerk);
    // One the player kept at that rank is not added again (AddPerk appends another entry, as the record reads it).
    const auto cHas = [pPlayer](const BGSPerk* apPerk, uint8_t aRank) {
        for (const PlayerCharacter::PerkRank* cpPerk : pPlayer->perkRanks)
            if (cpPerk && cpPerk->perk == apPerk && cpPerk->rank >= aRank)
                return true;
        return false;
    };
    for (const PlayerRecord::Perk& cPerk : acRecord.Perks)
        if (BGSPerk* pPerk = FormOf<BGSPerk>(cPerk.Id); pPerk && !cHas(pPerk, cPerk.Rank))
            pPlayer->AddPerk(pPerk, cPerk.Rank);

    std::vector<SpellItem*> unlearn;
    for (uint32_t i = 0; i < pPlayer->addedSpells.size; ++i)
        if (SpellItem* pSpell = pPlayer->addedSpells.Get(i))
            if (const auto cId = ToSession(pSpell->formID); !cId || std::ranges::find(acRecord.Spells, *cId) == acRecord.Spells.end())
                unlearn.push_back(pSpell);
    for (SpellItem* pSpell : unlearn)
        pPlayer->RemoveSpell(pSpell);
    for (const GameId& cId : acRecord.Spells)
        pPlayer->AddSpell(FormOf<SpellItem>(cId));

    // Its player-made potions are made here from their recipes (ItemIds).
    for (const Recipe& cRecipe : acRecord.Recipes)
        World::Get().GetRecipes().Learn(cRecipe);
    ApplyItems(*pPlayer, acRecord);
    const auto cQuests = acRecord.Extras.find(SystemQuestState::kExtra);
    SystemQuests::ApplyState(cQuests != acRecord.Extras.end() ? cQuests->second : std::string{});
    // Its own favorites and the rest over the save's player's (player-save-state.md), after its items are on.
    PlayerSaveState::Apply(*pPlayer, acRecord.Own);
    // The head again from the base's face and the tints (DoReset3D).
    pPlayer->QueueUpdate();
    // Where the host's save left this character; the save's player stands where the host's did.
    if (TESObjectCELL* pCell = PlaceCell(acRecord))
    {
        NiPoint3 position;
        position.x = acRecord.Position[0];
        position.y = acRecord.Position[1];
        position.z = acRecord.Position[2];
        pPlayer->MoveTo(pCell, position);
    }
    spdlog::info("JoinBridge: the player is {} now (level {}, {} perks, {} spells added, {} items)", acRecord.Name, acRecord.Level,
                 acRecord.Perks.size(), acRecord.Spells.size(), acRecord.Items.Entries.size());
}

void JoinBridge::SetCharacter(uint32_t aCharacterId) noexcept
{
    if (BGSSaveLoadManager* pManager = BGSSaveLoadManager::Get())
        pManager->SetCurrentCharacter(aCharacterId);
}

uint32_t JoinBridge::CurrentCharacter() const noexcept
{
    const auto* pManager = BGSSaveLoadManager::Get();
    return pManager ? pManager->currentCharacterId : 0;
}

void JoinBridge::LimitSaveList(SaveList::Limit aLimit) noexcept
{
    BGSSaveLoadManager::LimitSaveList(aLimit);
}

namespace
{
std::filesystem::path CharacterFolder() noexcept
{
    return BGSSaveLoadManager::SaveFilePath("x").parent_path().parent_path() / "SkyrimCoop" / "characters";
}
} // namespace

std::vector<std::string> JoinBridge::ReadCharacters() noexcept
{
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code error;
    for (const auto& cEntry : std::filesystem::directory_iterator(CharacterFolder(), error))
        if (const auto cWritten = cEntry.last_write_time(error); !error && cEntry.path().extension() == ".rec")
            found.emplace_back(cWritten, cEntry.path());
    std::ranges::sort(found, std::greater{});
    std::vector<std::string> characters;
    for (const auto& [cWritten, cPath] : found)
        if (auto data = ReadFile(cPath))
            characters.push_back(std::move(*data));
    return characters;
}

void JoinBridge::WriteCharacter(uint64_t aId, const std::string& acData) noexcept
{
    const auto cPath = CharacterFolder() / std::format("{:016x}.rec", aId);
    auto written = cPath;
    written.replace_extension(".tmp");
    std::error_code error;
    std::filesystem::create_directories(cPath.parent_path(), error);
    // Whole or not at all: a crash mid-write leaves the last one.
    if (!WriteFile(written, acData) || (std::filesystem::rename(written, cPath, error), error))
        spdlog::warn("JoinBridge: could not keep the character in {}", cPath.string());
}

void JoinBridge::DeleteSave(const std::string& acName) noexcept
{
    auto game = BGSSaveLoadManager::SaveFilePath(acName.c_str());
    if (game.empty())
        return;
    std::error_code error;
    if (std::filesystem::remove(game, error))
        spdlog::info("JoinBridge: deleted {}", game.string());
    game.replace_extension(".skse");
    std::filesystem::remove(game, error);
}

std::optional<IJoinBridge::SaveFiles> JoinBridge::ReadSave(const std::string& acName) noexcept
{
    const auto cGame = BGSSaveLoadManager::SaveFilePath(acName.c_str());
    auto game = ReadFile(cGame);
    if (!game)
        return std::nullopt;
    auto coSave = cGame;
    coSave.replace_extension(".skse");
    return SaveFiles{std::move(*game), ReadFile(coSave).value_or("")};
}

bool JoinBridge::PlaceBesideHost() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->parentCell->IsFullyLoaded())
        return false;
    const glm::vec3 cAnchor(pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);
    const auto cSpot = CheckedPlacement::Beside(cAnchor, [](const glm::vec3& acFrom, const glm::vec3& acTo)
        -> std::optional<CheckedPlacement::Hit> {
        const float cFrom[3]{acFrom.x, acFrom.y, acFrom.z};
        const float cTo[3]{acTo.x, acTo.y, acTo.z};
        const auto cHit = GameRaycast::CastRay(cFrom, cTo);
        if (!cHit) return std::nullopt;
        return CheckedPlacement::Hit{cHit->Hit, {cHit->Point[0], cHit->Point[1], cHit->Point[2]},
                                    {cHit->Normal[0], cHit->Normal[1], cHit->Normal[2]}};
    });
    if (!cSpot)
        return false;
    pPlayer->SetPosition(NiPoint3(*cSpot), true);
    return true;
}
