#pragma once

// SaveLoad: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>

#include <Primitives.h>
#include <SaveLoadManager.h>

struct AlchemyItem;
struct BGSCreatedObjectManager;
struct BGSDynamicPersistenceManager;
struct BGSLoadFormBuffer;
struct BGSSaveFormBuffer;
struct BGSSaveLoadGame;
struct BGSSaveLoadManager;
struct EffectItem;
struct EnchantmentItem;
struct GameplaySaveEntry;
struct GFxMovie;
struct TESForm;
struct TESObjectREFR;
struct UISaveLoadManager;

ENGINE_SIGNATURE(15328, void(BGSDynamicPersistenceManager*, void* apList, TESForm*, GameArray<uint32_t>*)); // BGSDynamicPersistenceManager::PromoteList
ENGINE_SIGNATURE(15330, bool(BGSDynamicPersistenceManager*, TESObjectREFR*, TESForm*)); // BGSDynamicPersistenceManager::PromoteReference
ENGINE_SIGNATURE(15331, bool(BGSDynamicPersistenceManager*, TESObjectREFR*, TESForm*, bool)); // BGSDynamicPersistenceManager::DemoteReference
ENGINE_SIGNATURE(19378, bool(BGSSaveLoadGame*, bool)); // BGSSaveLoadGame::SetThreadLoading
ENGINE_SIGNATURE(35511, bool(void*, uint32_t, uint32_t)); // BGSSaveLoadGame::RemoveChangeFlags
ENGINE_SIGNATURE(35533, bool(GameplaySaveEntry*)); // Journal overwrite, including conditional deletion
ENGINE_SIGNATURE(35577, bool(const BGSSaveLoadGame*, const TESForm*, uint32_t)); // BGSSaveLoadGame::GetChange
ENGINE_SIGNATURE(35593, bool(const BGSSaveLoadGame*, uint32_t)); // BGSSaveLoadGame::IsFormIDInUse
ENGINE_SIGNATURE(35639, bool(uint32_t, BGSSaveFormBuffer*)); // BGSSaveLoadManager::SaveGlobalData
ENGINE_SIGNATURE(35642, bool(uint32_t, BGSLoadFormBuffer*)); // BGSSaveLoadManager::LoadGlobalData
ENGINE_SIGNATURE(35724, BGSSaveLoadFile**(BGSSaveLoadManager*, BGSSaveLoadFile**, const char*, bool, int32_t)); // BGSSaveLoadManager::CreateSaveFile
ENGINE_SIGNATURE(35727, bool(BGSSaveLoadManager* apManager, int32_t aDevice, uint32_t aOutputStats, const char* apName)); // BGSSaveLoadManager::Save_Impl
ENGINE_SIGNATURE(35728, bool(BGSSaveLoadManager*, const char*, int32_t, uint32_t, bool)); // BGSSaveLoadManager::Load_Impl
ENGINE_SIGNATURE(35734, bool(BGSSaveLoadManager*)); // BGSSaveLoadManager::CanSaveGame, includes UI eligibility
ENGINE_SIGNATURE(35740, uint8_t(void*)); // BGSSaveLoadManager::GetCurrentChangeFormVersion
ENGINE_SIGNATURE(35746, void(BGSSaveLoadManager*, GameArray<GameplaySaveEntry*>*)); // BGSSaveLoadManager::sub_35746
ENGINE_SIGNATURE(35751, void(BGSSaveLoadManager*, const uint32_t*)); // BGSSaveLoadManager__SetCurrentCharacter
ENGINE_SIGNATURE(35757, void(BGSSaveLoadManager*)); // BGSSaveLoadManager::GenerateCharacterID
ENGINE_SIGNATURE(35760, void(BGSSaveLoadManager*)); // BGSSaveLoadManager::PopulateSaveList
ENGINE_SIGNATURE(35769, void(BGSSaveLoadManager*, uint32_t)); // BGSSaveLoadManager::QueueSaveLoadRequest
ENGINE_SIGNATURE(35779, uint64_t(BGSSaveLoadManager*, uint32_t)); // BGSSaveLoadManager__PrepareForLoad
ENGINE_SIGNATURE(35984, void*(uint32_t*)); // BGSLoadFormData::Ctor
ENGINE_SIGNATURE(35993, BGSLoadFormBuffer*(BGSLoadFormBuffer*)); // BGSLoadGameBuffer::Ctor
ENGINE_SIGNATURE(35999, uint64_t(void*)); // BGSLoadGameBuffer::GetVersion
ENGINE_SIGNATURE(36000, bool(BGSLoadFormBuffer*, uint32_t&)); // BGSLoadGameBuffer::ReadFormID
ENGINE_SIGNATURE(36035, BGSSaveFormBuffer*(BGSSaveFormBuffer*)); // BGSSaveFormBuffer::Ctor
ENGINE_SIGNATURE(36037, void(BGSSaveFormBuffer*, uint64_t, uint32_t, uint32_t, uint8_t)); // BGSSaveFormBuffer::SetHeader
ENGINE_SIGNATURE(36044, void(BGSSaveFormBuffer*)); // BGSSaveGameBuffer::Dtor
ENGINE_SIGNATURE(36047, void(BGSSaveFormBuffer*, uint64_t)); // BGSSaveGameBuffer::sub_36047
ENGINE_SIGNATURE(36048, void(BGSSaveFormBuffer*, TESForm*)); // BGSSaveGameBuffer::WriteFormID
ENGINE_SIGNATURE(36056, void(BGSSaveFormBuffer*, uint32_t)); // BGSSaveGameBuffer::Reserve
ENGINE_SIGNATURE(36165, EnchantmentItem*(BGSCreatedObjectManager*, GameArray<EffectItem>*)); // BGSCreatedObjectManager::AddWeaponEnchantment
ENGINE_SIGNATURE(36166, EnchantmentItem*(BGSCreatedObjectManager*, GameArray<EffectItem>*)); // BGSCreatedObjectManager::AddArmorEnchantment
ENGINE_SIGNATURE(36167, void(BGSCreatedObjectManager*, AlchemyItem**, GameArray<EffectItem>*)); // BGSCreatedObjectManager::AddPotion
ENGINE_SIGNATURE(36168, void(BGSCreatedObjectManager*, AlchemyItem**, GameArray<EffectItem>*)); // BGSCreatedObjectManager::AddPoison
ENGINE_SIGNATURE(36169, void(BGSCreatedObjectManager*, EnchantmentItem*, bool aWeapon)); // DestroyEnchantment
ENGINE_SIGNATURE(36171, void(BGSCreatedObjectManager*, TESForm*)); // BGSCreatedObjectManager::DecrementRef
ENGINE_SIGNATURE(442580, bool(BGSSaveLoadManager*, BGSSaveLoadFile**, int32_t, uint8_t, uint8_t, uint32_t)); // LoadGame_HookTarget_Enter, outside SKSE's call
ENGINE_SIGNATURE(52893, void(UISaveLoadManager*, GFxMovie**)); // Prepare the Journal's row objects
ENGINE_SIGNATURE(52928, void(GFxMovie**, bool aFirst, uint32_t aFilled, uint32_t aTotal)); // onSaveLoadBatchComplete
ENGINE_SIGNATURE(109278, void*()); // BSWin32SaveDataSystemUtility::GetSingleton
ENGINE_SIGNATURE(109357, int(void*, const char*, char*, bool, bool)); // BSWin32SaveDataSystemUtility::PrepareFileSavePath
