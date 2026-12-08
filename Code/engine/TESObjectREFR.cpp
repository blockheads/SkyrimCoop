#include <BSCore/LockOrder.h>
#include <BaseChange.h>
#include <FreedWornList.h>
#include <DynamicPersistence.h>
#include <Memory.h>
#include <animation/GraphReference.h>
#include <animation/ActorStateRules.h>
#include <animation/ReplayState.h>
#include <Havok/AnimationGraphState.h>
#include <atomic>
#include <cstring>
#include <SaveLoad.h>
#include <HookSwitch.h>

#include <References.h>
#include <items/Overrides.h>
#include <ItemChanges.h>
#include <HiddenCopies.h>
#include <GuestNpcs.h>
#include <ExtraData/ExtraOwnership.h>

#include <core/World.h>
#include <physics/BodyService.h>
#include <Bridges/PapyrusService.h>
#include <world/ActivateEvent.h>
#include <Papyrus/GuestScripts.h>
#include <items/InventoryChangeEvent.h>
#include <animation/ScriptAnimationEvent.h>
#include <world/LockChangeEvent.h>
#include <world/LockRow.h>
#include <ContainerCount.h>
#include <characters/ReferenceJumpEvent.h>

#include <ExtraData/ExtraContainerChanges.h>
#include <items/ContainerTransfers.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/UI.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <ExtraData/ExtraWorn.h>
#include <ExtraData/ExtraWornLeft.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <core/ItemIds.h>
#include <EquipManager.h>
#include <DefaultObjectManager.h>
#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/hkbVariableValueSet.h>
#include <Havok/hkbStateMachine.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESObjectACTI.h>
#include <ExtraData/ExtraFlags.h>
#include <Forms/BGSAction.h>
#include <Animation/TESActionData.h>
#include <Forms/TESWorldSpace.h>

#include <Camera/PlayerCamera.h>

#include <Hooks/FunctionHook.h>

#include <Hooks/Initializer.h>

#include <RTTI.h>

#include <Utils.h>

#include <core/FormIds.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <Functions/SaveLoad.h>

TESObjectREFR* TESObjectREFR::GetByHandle(uint32_t aHandle) noexcept
{
    TESObjectREFR* pResult = nullptr;


    ENGINE_FUNCTION(s_getRefrByHandle, 17201);

    s_getRefrByHandle.Get()(aHandle, pResult);

    if (pResult)
        pResult->handleRefObject.DecRefHandle();

    return pResult;
}

uint32_t TESObjectREFR::ActorIdByHandle(uint32_t aHandle) noexcept
{
    ENGINE_FUNCTION(s_getRefrByHandle, 17201);
    TESObjectREFR* pRef = nullptr;
    s_getRefrByHandle.Get()(aHandle, pRef);
    if (!pRef)
        return 0;
    const Actor* pActor = Cast<Actor>(pRef);
    const uint32_t cId = pActor ? pActor->formID : 0;
    pRef->handleRefObject.DecRefHandle(); // the lookup's reference, held through the read
    return cId;
}

BSPointerHandle<TESObjectREFR> TESObjectREFR::GetHandle() const noexcept
{
    ENGINE_FUNCTION(s_getHandle, 19846);

    BSPointerHandle<TESObjectREFR> result{};
    s_getHandle(this, &result);

    return result;
}

uint32_t* TESObjectREFR::GetNullHandle() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_nullHandle, 400312);

    return s_nullHandle.Get();
}

TESObjectREFR* TESObjectREFR::LoadFromPlugin(uint32_t aRefId, uint32_t aCellId, int16_t aGridX, int16_t aGridY, TESForm* apOwner) noexcept
{
    // An entry of the promote list (BGSLocation 18359's unique references): the grid packs x high, y low.
    struct Entry
    {
        uint32_t RefId;
        uint32_t CellId;
        uint32_t Grid;
    };
    static_assert(sizeof(Entry) == 12);
    ENGINE_FUNCTION(promoteList, 15328);

    if (auto* pLoaded = Cast<TESObjectREFR>(TESForm::GetById(aRefId)))
        return pLoaded;
    BGSDynamicPersistenceManager* pManager = BGSDynamicPersistenceManager::Get();
    if (!pManager || !aCellId)
        return nullptr;
    Entry entry{aRefId, aCellId, (static_cast<uint32_t>(static_cast<uint16_t>(aGridX)) << 16) | static_cast<uint16_t>(aGridY)};
    GameArray<Entry> entries;
    entries.data = &entry;
    entries.capacity = entries.length = 1;
    GameArray<uint32_t> handles; // grown by the engine
    promoteList(pManager, &entries, apOwner, &handles);
    if (handles.data)
        Memory::Free(handles.data);
    return Cast<TESObjectREFR>(TESForm::GetById(aRefId));
}


namespace
{
// aCall with the reference's graph manager, held for it; false if it has none.
template <class T> bool WithGraphs(const TESObjectREFR& acRef, T&& aCall) noexcept
{
    return WithGraphReference<BSAnimationGraphManager>(
        [&](BSAnimationGraphManager** apManager) { return EngineVirtual(acRef.animationGraphHolder).GetBSAnimationGraph(apManager); },
        std::forward<T>(aCall));
}
} // namespace

bool TESObjectREFR::SaveGraphs(std::string& aGraphs) const noexcept
{
    aGraphs.clear();
    return WithGraphs(*this, [&aGraphs](BSAnimationGraphManager* apManager) { return AnimationGraphState::Save(apManager, aGraphs); });
}

const void* TESObjectREFR::GraphManagerKey() const noexcept
{
    const void* pKey = nullptr;
    WithGraphs(*this, [&pKey](BSAnimationGraphManager* apManager) {
        pKey = apManager;
        return true;
    });
    return pKey; // NOLINT(clang-analyzer-cplusplus.NewDelete): a key, never read
}

const void* TESObjectREFR::GraphKey(int aIndex) const noexcept
{
    const void* pKey = nullptr;
    WithGraphs(*this, [&](BSAnimationGraphManager* apManager) {
        pKey = apManager->GetGraph(aIndex);
        return true;
    });
    return pKey;
}

bool TESObjectREFR::LoadGraphs(const std::string& acGraphs) const noexcept
{
    return WithGraphs(*this, [&acGraphs](BSAnimationGraphManager* apManager) { return AnimationGraphState::Load(apManager, acGraphs); });
}

const char* TESObjectREFR::GetDisplayFullName() noexcept
{
    ENGINE_FUNCTION(s_getDisplayFullName, 19781);
    const char* cpName = s_getDisplayFullName(this);
    return cpName ? cpName : "";
}

// The actor's state flags (weapon, sitting, life state) go first: the graph and they must agree.
bool TESObjectREFR::SaveAnimationGraphState(std::string& aState) const noexcept
{
    aState.clear();
    const auto* pActor = Cast<Actor>(this);
    std::string graphs;
    if (!pActor || !SaveGraphs(graphs))
        return false;
    const uint32_t cFlags[2]{pActor->actorState.flags1, pActor->actorState.flags2};
    aState.append(reinterpret_cast<const char*>(cFlags), sizeof(cFlags));
    aState += graphs;
    return true;
}

bool TESObjectREFR::LoadAnimationGraphState(const std::string& acState) const noexcept
{
    auto* pActor = Cast<Actor>(const_cast<TESObjectREFR*>(this));
    uint32_t flags[2]{};
    if (!pActor || acState.size() < sizeof(flags))
        return false;
    std::memcpy(flags, acState.data(), sizeof(flags));
    const uint32_t cPreviousFlags1 = pActor->actorState.flags1;
    const uint32_t cPreviousFlags2 = pActor->actorState.flags2;
    const bool cLoaded = LoadGraphs(acState.substr(sizeof(flags)));
    if (cLoaded)
    {
        // A copy's part bits are its record's (ActorStateService), which can be newer than this state.
        pActor->actorState.flags1 = pActor->GetExtension()->IsCopy() ? ActorStateRules::Take(flags[0], cPreviousFlags1, ~ActorStateRules::kPartBits1) : flags[0];
        // Weapon choice has its live owner messages; a graph snapshot's transition is historical.
        pActor->actorState.flags2 = pActor->GetExtension()->IsCopy() ? ActorStateRules::FromSnapshot2(flags[1], cPreviousFlags2) : flags[1];
    }
    return cLoaded;
}

bool TESObjectREFR::LoadGraphStateFlags(const std::string& acState) const noexcept
{
    auto* pActor = Cast<Actor>(const_cast<TESObjectREFR*>(this));
    uint32_t flags[2]{};
    if (!pActor || acState.size() < sizeof(flags))
        return false;
    std::memcpy(flags, acState.data(), sizeof(flags));
    pActor->actorState.flags1 = ActorStateRules::FromSnapshot1(flags[0], pActor->actorState.flags1);
    pActor->actorState.flags2 = ActorStateRules::FromSnapshot2(flags[1], pActor->actorState.flags2);
    return true;
}

namespace
{
// The generator of the graph aIndex selects, the manager locked while aWork runs.
template <class T> void WithGraphRandom(const TESObjectREFR& acRef, int aIndex, T&& aWork) noexcept
{
    WithGraphs(acRef, [&](BSAnimationGraphManager* apManager) {
        const BSScopedLock<BSRecursiveLock> lock{apManager->lock};
        const auto* pGraph = apManager->GetGraph(aIndex);
        if (!pGraph || !pGraph->behaviorGraph || !pGraph->behaviorGraph->random)
            return false;
        std::forward<T>(aWork)(*pGraph->behaviorGraph->random);
        return true;
    });
}
} // namespace

uint32_t TESObjectREFR::GetGraphRandom() const noexcept
{
    uint32_t seed = 0;
    WithGraphRandom(*this, formID == 0x14 ? 0 : -1, [&](const hkPseudoRandomGenerator& acRandom) { seed = acRandom.current; });
    return seed;
}

void TESObjectREFR::SetGraphRandom(uint32_t aSeed) const noexcept
{
    WithGraphRandom(*this, -1, [&](hkPseudoRandomGenerator& aRandom) { aRandom.current = aSeed; });
}

TESWorldSpace* TESObjectREFR::GetWorldSpace() const noexcept
{
    const auto* pParentCell = parentCell ? parentCell : GetParentCell();
    if (pParentCell && !(pParentCell->cellFlags[0] & 1))
        return pParentCell->worldspace;

    return nullptr;
}

ExtraDataList* TESObjectREFR::GetExtraDataList() noexcept
{
    return &extraData;
}

// Delete() should only be used on temporaries
void TESObjectREFR::Delete() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Delete);

    s_pDelete(this);
}

// Skyrim: MoveTo() can fail, causing the object to be deleted
void TESObjectREFR::MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept
{
    const ScopedReferencesOverride recursionGuard;
    ENGINE_FUNCTION(s_internalMoveTo, 56626);

    // No target reference: the null handle, by reference (MoveTo_Impl 56626).
    s_internalMoveTo(const_cast<TESObjectREFR*>(this), *GetNullHandle(), apCell, apCell->worldspace, acPosition, rotation);
}

void TESObjectREFR::SetPositionOnAxis(char aAxis, float aValue) noexcept
{
    ENGINE_FUNCTION(s_setPositionOnAxis, 22053);
    s_setPositionOnAxis(this, aAxis, aValue);
}

void TESObjectREFR::SetAngleOnAxis(char aAxis, float aDegrees) noexcept
{
    ENGINE_FUNCTION(s_setAngleOnAxis, 22054);
    s_setAngleOnAxis(this, aAxis, aDegrees);
    // It sets the 3D's local rotation only: its world transforms follow, as MoveTo does (NiAVObject::Update, 70251).
    if (NiAVObject* p3D = GetNiNode())
        p3D->Update();
}

void TESObjectREFR::SetScale(float aScale) noexcept
{
    ENGINE_FUNCTION(s_setScale, 19665);
    s_setScale(this, aScale);
}

void TESObjectREFR::SetOwner(TESForm* apOwner) noexcept
{
    ENGINE_FUNCTION(s_setOwner, 20198);
    s_setOwner(this, apOwner);
}

TESForm* TESObjectREFR::GetOwner() const noexcept
{
    const auto* pOwnership = static_cast<ExtraOwnership*>(extraData.GetByType(ExtraDataType::Ownership));
    return pOwnership ? pOwnership->owner : nullptr;
}

TESForm* TESObjectREFR::GetItemsOwner() const noexcept
{
    if (formType == FormType::Character)
    {
        ENGINE_FUNCTION(s_getLeveledNpc, 11810);
        TESForm* pLeveled = s_getLeveledNpc(&extraData);
        return pLeveled ? pLeveled : baseForm;
    }
    ENGINE_FUNCTION(s_getOwner, 20194);
    return s_getOwner(this);
}

void TESObjectREFR::RecordMove(bool aMoved) noexcept
{
    if (aMoved && formType != FormType::Character)
        MarkChanged(CHANGE_REFR_MOVE);
}

Lock* TESObjectREFR::GetLock() const noexcept
{
    ENGINE_FUNCTION(realGetLock, 20223);

    return realGetLock(this);
}

Lock* TESObjectREFR::CreateLock() noexcept
{
    ENGINE_FUNCTION(realCreateLock, 20221);

    return realCreateLock(this);
}

TESObjectREFR::OpenState TESObjectREFR::GetOpenState() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(TESObjectREFR::OpenState, ObjectReference, GetOpenState);

    return s_pGetOpenState(this);
}

ExtraContainerChanges::Data* TESObjectREFR::GetContainerChanges() const noexcept
{
    ENGINE_FUNCTION(s_getContainerChangs, 16040);

    return s_getContainerChangs(this);
}

void TESObjectREFR::RemoveAllItems() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, RemoveAllItems, TESObjectREFR*, bool, bool);

    const ScopedEquipOverride equipOverride;

    s_pRemoveAllItems(this, nullptr, false, true);
}

TESContainer* TESObjectREFR::GetContainer() const noexcept
{
    ENGINE_FUNCTION(s_getContainer, 19702);

    return s_getContainer(this);
}

int64_t TESObjectREFR::GetItemCountInInventory(TESForm* apItem) const noexcept
{
    int64_t count = GetContainer()->GetItemCount(apItem);

    auto* pContainerChanges = GetContainerChanges()->entries;
    for (auto pChange : *pContainerChanges)
    {
        if (pChange && pChange->form && pChange->form->formID == apItem->formID)
        {
            count += pChange->count;
            break;
        }
    }

    return count;
}

ExtraContainerChanges::Data* TESObjectREFR::FindContainerChanges() const noexcept
{
    ENGINE_FUNCTION(s_getInventoryChanges, 16039);
    return s_getInventoryChanges(this);
}

// ContainerCount's rule (engine/ContainerCount.h), read from the changes: not 16108 (16214's entry at 0 reads as one).
std::optional<int32_t> TESObjectREFR::GetContainerCount(TESBoundObject* apItem) const noexcept
{
    const TESContainer* pContainer = GetContainer();
    if (!apItem || !pContainer)
        return std::nullopt;
    const int32_t cBase = std::abs(static_cast<int32_t>(pContainer->GetItemCount(apItem))); // 14529 returns an int
    std::optional<int32_t> entry;
    bool rolled = false;
    if (const auto* pChanges = FindContainerChanges(); pChanges && pChanges->entries)
        for (const auto* pEntry : *pChanges->entries)
            if (pEntry && pEntry->form == apItem)
            {
                entry = pEntry->count;
                if (pEntry->dataList)
                    for (const auto* pList : *pEntry->dataList)
                        rolled = rolled || (pList && pList->Contains(ExtraDataType::LeveledItem));
                break;
            }
    return ContainerCount(cBase, entry, rolled);
}

bool TESObjectREFR::SetContainerCount(TESBoundObject* apItem, int32_t aCount) noexcept
{
    const auto cHeld = GetContainerCount(apItem);
    if (!cHeld)
        return false;
    const ScopedInventoryOverride _;
    if (aCount > *cHeld)
        AddObjectToContainer(apItem, nullptr, aCount - *cHeld, nullptr);
    else if (aCount < *cHeld)
    {
        // RemoveItem (19689) removes nothing from a container with no changes yet: made first (16040).
        GetContainerChanges();
        RemoveItem(apItem, *cHeld - aCount, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    }
    return true;
}

std::vector<std::pair<TESBoundObject*, int32_t>> TESObjectREFR::GetContainerItems() const noexcept
{
    std::vector<std::pair<TESBoundObject*, int32_t>> items;
    const TESContainer* pContainer = GetContainer();
    if (!pContainer)
        return items;
    std::vector<TESBoundObject*> forms;
    for (uint32_t i = 0; i < pContainer->count; ++i)
        if (pContainer->entries[i] && pContainer->entries[i]->form && pContainer->entries[i]->form->formType != FormType::LeveledItem)
            if (auto* pItem = Cast<TESBoundObject>(pContainer->entries[i]->form))
                forms.push_back(pItem);
    if (const auto* pChanges = FindContainerChanges(); pChanges && pChanges->entries)
        for (const auto* pEntry : *pChanges->entries)
            if (pEntry && pEntry->form)
                if (auto* pItem = Cast<TESBoundObject>(pEntry->form))
                    forms.push_back(pItem);
    for (TESBoundObject* pItem : forms)
    {
        if (std::ranges::any_of(items, [pItem](const auto& acItem) { return acItem.first == pItem; }))
            continue;
        if (const auto cCount = GetContainerCount(pItem))
            items.emplace_back(pItem, *cCount);
    }
    return items;
}

uint32_t TESObjectREFR::CountLeveledEntries() const noexcept
{
    const TESContainer* pContainer = GetContainer();
    uint32_t count = 0;
    for (uint32_t i = 0; pContainer && i < pContainer->count; ++i)
        if (pContainer->entries[i] && pContainer->entries[i]->form && pContainer->entries[i]->form->formType == FormType::LeveledItem)
            ++count;
    return count;
}

bool TESObjectREFR::InitInventoryIfRequired() noexcept
{
    ENGINE_FUNCTION(s_initInventoryIfRequired, 16038);
    return s_initInventoryIfRequired(this, false);
}

void TESObjectREFR::SetBaseObject(TESBoundObject* apBase) noexcept
{
    // Actor's override (37466) also sets its race from the new NPC base.
    SetBaseForm(apBase);
    // A temporary base is never recorded, and an older record goes (BaseChange.h).
    if (apBase && RecordsBaseChange(apBase->formID))
        MarkChanged(CHANGE_REFR_BASEOBJECT);
    else
        UnsetChanged(CHANGE_REFR_BASEOBJECT);
    if (!GetNiNode() || IsDisabled())
        return;
    // The 3D is the old base's.
    Reload3D();
}

void TESObjectREFR::Reload3D() noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    const bool cRecorded = pSaveLoad && pSaveLoad->HasChange(*this, CHANGE_FORM_FLAGS);
    // The reference's own Disable (19801): Actor's (37267) only queues it, which would land after the Enable.
    ENGINE_FUNCTION(s_disable, 19801);
    s_disable(this);
    EnableImpl();
    if (!cRecorded)
        UnsetChanged(CHANGE_FORM_FLAGS);
}

TESObjectCELL* TESObjectREFR::GetParentCellEx() const noexcept
{
    return parentCell ? parentCell : GetParentCell();
}

void TESObjectREFR::GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept
{

    if (const ExtraCount* pExtraCount = Cast<ExtraCount>(apExtraDataList->GetByType(ExtraDataType::Count)))
    {
        arEntry.Count = pExtraCount->count;
    }

    if (const ExtraCharge* pExtraCharge = Cast<ExtraCharge>(apExtraDataList->GetByType(ExtraDataType::Charge)))
    {
        arEntry.ExtraCharge = pExtraCharge->fCharge;
    }

    if (const ExtraEnchantment* pExtraEnchantment = Cast<ExtraEnchantment>(apExtraDataList->GetByType(ExtraDataType::Enchantment)))
    {
        Utils::Assert(pExtraEnchantment->pEnchantment, "Null enchantment in ExtraEnchantment");

        arEntry.ExtraEnchantId = ToSessionOrCreated(pExtraEnchantment->pEnchantment->formID).value_or(GameId{});

        if (pExtraEnchantment->pEnchantment->formID & 0xFF000000)
        {
            arEntry.EnchantData.Effects = pExtraEnchantment->pEnchantment->SessionEffects().value_or(std::vector<Inventory::EffectItem>{});

            const uint32_t objectId = ToGame(arEntry.BaseId);
            const TESForm* pObject = TESForm::GetById(objectId);
            if (pObject)
                arEntry.EnchantData.IsWeapon = pObject->formType == FormType::Weapon;
        }

        arEntry.ExtraEnchantCharge = pExtraEnchantment->usCharge;
        arEntry.ExtraEnchantRemoveUnequip = pExtraEnchantment->bRemoveOnUnequip;
    }

    if (const ExtraHealth* pExtraHealth = Cast<ExtraHealth>(apExtraDataList->GetByType(ExtraDataType::Health)))
    {
        arEntry.ExtraHealth = pExtraHealth->fHealth;
    }

    if (const ExtraPoison* pExtraPoison = Cast<ExtraPoison>(apExtraDataList->GetByType(ExtraDataType::Poison)))
    {
        Utils::Assert(pExtraPoison->pPoison, "Null poison in ExtraPoison");
        if (pExtraPoison && pExtraPoison->pPoison)
        {
            arEntry.ExtraPoisonId = ItemId(pExtraPoison->pPoison->formID).value_or(GameId{});
            arEntry.ExtraPoisonCount = pExtraPoison->uiCount;
        }
    }

    if (const ExtraSoul* pExtraSoul = Cast<ExtraSoul>(apExtraDataList->GetByType(ExtraDataType::Soul)))
    {
        arEntry.ExtraSoulLevel = static_cast<int32_t>(pExtraSoul->cSoul);
    }

    // A player's name, without the temper suffix the engine appends.
    if (const auto* pText = static_cast<const ExtraTextDisplayData*>(apExtraDataList->GetByType(ExtraDataType::TextDisplayData));
        pText && pText->iOwnerInstance == ExtraTextDisplayData::kCustomName && pText->DisplayName.data)
    {
        const std::string_view cName(pText->DisplayName.data);
        arEntry.ExtraName = std::string(cName.substr(0, pText->usCustomNameLength ? pText->usCustomNameLength : cName.size()));
    }

    if (const auto* pOwnership = static_cast<const ExtraOwnership*>(apExtraDataList->GetByType(ExtraDataType::Ownership));
        pOwnership && pOwnership->owner)
        arEntry.ExtraOwner = ToSession(pOwnership->owner->formID).value_or(GameId{}); // a created owner: none

    arEntry.ExtraWorn = apExtraDataList->Contains(ExtraDataType::Worn);
    arEntry.ExtraWornLeft = apExtraDataList->Contains(ExtraDataType::WornLeft);

    arEntry.IsQuestItem = apExtraDataList->HasQuestObjectAlias();
}

ExtraDataList* TESObjectREFR::FindCarriedStack(TESBoundObject& aObject, const Inventory::Entry& acEntry) noexcept
{
    if (!acEntry.ContainsExtraData())
        return nullptr;
    const auto* pChanges = GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return nullptr;
    std::vector<ExtraDataList*> lists;
    std::vector<Inventory::Entry> stacks;
    for (const auto* pEntry : *pChanges->entries)
        if (pEntry && pEntry->form == &aObject && pEntry->dataList)
            for (ExtraDataList* pList : *pEntry->dataList)
                if (pList)
                {
                    Inventory::Entry stack{};
                    stack.BaseId = acEntry.BaseId;
                    {
                        const ScopedExtraDataOverride _;
                        GetItemFromExtraData(stack, pList);
                    }
                    lists.push_back(pList);
                    stacks.push_back(std::move(stack));
                }
    const auto cFound = ItemChanges::FindStack(stacks, acEntry);
    return cFound ? lists[*cFound] : nullptr;
}

ExtraDataList* TESObjectREFR::GetExtraDataFromItem(const Inventory::Entry& arEntry, bool aCounted) noexcept
{
    if (!arEntry.ContainsExtraData())
        return nullptr;

    ExtraDataList* pExtraDataList = ExtraDataList::New();
    SetItemExtraData(*pExtraDataList, arEntry);
    // A list stands for one item unless it holds a count: adding 2 with a list of none adds one plain.
    if (aCounted && arEntry.Count > 1)
        pExtraDataList->SetCount(static_cast<uint16_t>(std::min(arEntry.Count, 0xFFFF)));

    if (arEntry.ExtraWorn)
        pExtraDataList->SetWorn(false);
    if (arEntry.ExtraWornLeft)
        pExtraDataList->SetWorn(true);

    if (pExtraDataList->data == nullptr)
    {
        Memory::Delete(pExtraDataList->bitfield);
        Memory::Delete(pExtraDataList);
        pExtraDataList = nullptr;
    }

    return pExtraDataList;
}

void TESObjectREFR::SetItemExtraData(ExtraDataList& aList, const Inventory::Entry& acEntry) noexcept
{
    if (acEntry.ExtraCharge > 0.f)
        aList.SetChargeData(acEntry.ExtraCharge);

    if (acEntry.ExtraEnchantId)
    {
        EnchantmentItem* pEnchantment = nullptr;
        if (acEntry.ExtraEnchantId.ModId == 0xFFFFFFFF)
            pEnchantment = EnchantmentItem::Create(acEntry.EnchantData);
        else
            pEnchantment = Cast<EnchantmentItem>(TESForm::GetById(ToGame(acEntry.ExtraEnchantId)));

        Utils::Assert(pEnchantment, "No Enchantment created or found.");
        if (pEnchantment)
            aList.SetEnchantmentData(pEnchantment, acEntry.ExtraEnchantCharge, acEntry.ExtraEnchantRemoveUnequip);
    }

    // A player-made poison by its recipe (ItemIds).
    if (acEntry.ExtraPoisonId)
        if (AlchemyItem* pPoison = Cast<AlchemyItem>(TESForm::GetById(ItemForm(acEntry.ExtraPoisonId))))
            aList.SetPoison(pPoison, acEntry.ExtraPoisonCount);

    if (acEntry.ExtraHealth > 0.f)
        aList.SetHealth(acEntry.ExtraHealth);

    if (acEntry.ExtraSoulLevel > 0 && acEntry.ExtraSoulLevel <= 5)
        aList.SetSoulData(static_cast<SOUL_LEVEL>(acEntry.ExtraSoulLevel));

    if (!acEntry.ExtraName.empty())
        aList.SetCustomName(acEntry.ExtraName.c_str());

    if (acEntry.ExtraOwner != GameId{})
        if (TESForm* pOwner = TESForm::GetById(ToGame(acEntry.ExtraOwner)))
            aList.SetOwner(pOwner);
}

Inventory TESObjectREFR::GetInventory() const noexcept
{
    return GetInventory([](TESForm& /*aForm*/) { return true; });
}

Inventory TESObjectREFR::GetInventory(const std::function<bool(TESForm&)>& aFilter) const noexcept
{
    Inventory inventory{};

    if (const TESContainer* pBaseContainer = GetContainer())
    {
        for (uint32_t i = 0; i < pBaseContainer->count; i++)
        {
            const TESContainer::Entry* pGameEntry = pBaseContainer->entries[i];
            if (!pGameEntry || !pGameEntry->form)
            {
                spdlog::warn("Entry or form for inventory item is null.");
                continue;
            }

            if (!aFilter(*pGameEntry->form))
                continue;

            Inventory::Entry entry;
            entry.BaseId = ItemId(pGameEntry->form->formID).value_or(GameId{});
            entry.Count = static_cast<int32_t>(pGameEntry->count);

            inventory.Entries.push_back(std::move(entry));
        }
    }

    Inventory extraInventory{};

    auto pExtraContChangesEntries = GetContainerChanges()->entries;
    for (auto pGameEntry : *pExtraContChangesEntries)
    {
        if (!pGameEntry)
            continue;

        if (!aFilter(*pGameEntry->form))
            continue;

        Inventory::Entry entry{};
        entry.BaseId = ItemId(pGameEntry->form->formID).value_or(GameId{});
        entry.Count = pGameEntry->count;

        for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
        {
            if (!pExtraDataList)
                continue;

            Inventory::Entry innerEntry;
            innerEntry.BaseId = entry.BaseId;
            innerEntry.Count = 1;

            GetItemFromExtraData(innerEntry, pExtraDataList);

            entry.Count -= innerEntry.Count;

            extraInventory.Entries.push_back(std::move(innerEntry));
        }

        if (entry.Count != 0)
            extraInventory.Entries.push_back(std::move(entry));
    }

    Inventory minimizedExtraInventory{};

    for (const auto& entry : extraInventory.Entries)
    {
        const auto duplicate = std::find_if(minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(minimizedExtraInventory.Entries))
        {
            minimizedExtraInventory.Entries.push_back(entry);
            continue;
        }

        duplicate->Count += entry.Count;
    }

    for (auto& entry : minimizedExtraInventory.Entries)
    {
        if (entry.ContainsExtraData())
            continue;

        const auto duplicate = std::find_if(inventory.Entries.begin(), inventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(inventory.Entries))
            continue;

        entry.Count += duplicate->Count;
        duplicate->Count = 0;
    }

    inventory.Entries.insert(inventory.Entries.end(), minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end());

    std::erase_if(inventory.Entries, [](const auto& entry) { return entry.Count == 0; });

    return inventory;
}

void TESObjectREFR::SetInventory(const Inventory& aInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    const ScopedInventoryOverride _;

    RemoveAllItems();

    for (const Inventory::Entry& entry : aInventory.Entries)
    {
        if (entry.Count != 0)
            AddOrRemoveItem(entry, true);
    }
}

std::vector<uint32_t> TESObjectREFR::RemoveNonQuestItems(Inventory& aCurrentInventory) noexcept
{
    const ScopedEquipOverride equipOverride_;

    std::vector<uint32_t> questEntries{};

    for (auto& entry : aCurrentInventory.Entries)
    {
        if (entry.IsQuestItem)
        {
            const uint32_t gameId = ItemForm(entry.BaseId);
            questEntries.emplace_back(gameId);
            continue;
        }

        if (entry.Count <= 0)
            continue;

        entry.Count = -entry.Count;
        AddOrRemoveItem(entry, true);
    }

    return questEntries;
}

void TESObjectREFR::SetInventoryRetainingQuestItems(Inventory& aCurrentInventory, const Inventory& acSourceInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    const ScopedInventoryOverride _;

    // Remove all non-quest items first
    std::vector<uint32_t> questItemIds = RemoveNonQuestItems(aCurrentInventory);

    for (const auto& entry : acSourceInventory.Entries)
    {
        const uint32_t gameId = ItemForm(entry.BaseId);

        // If the item is not in the list of quest items, add it
        if (std::find(questItemIds.begin(), questItemIds.end(), gameId) == questItemIds.end() && entry.Count != 0)
            AddOrRemoveItem(entry, true);
    }
}

void TESObjectREFR::AddOrRemoveItem(const Inventory::Entry& arEntry, bool /*aIsSettingInventory*/) noexcept
{

    const uint32_t objectId = ItemForm(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (!pObject)
    {
        spdlog::warn("{}: Object to add not found, {:X}:{:X}.", __FUNCTION__, arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    // A removal names the carried stack by its own list (16059 takes from no other); an add builds one from the entry.
    ExtraDataList* pExtraDataList = arEntry.Count > 0 ? GetExtraDataFromItem(arEntry, true) : FindCarriedStack(*pObject, arEntry);
    if (arEntry.Count < 0 && arEntry.ContainsExtraData() && !pExtraDataList)
    {
        spdlog::warn("{}: {:X} carries no stack of {:X} like the one to remove", __FUNCTION__, formID, pObject->formID);
        return;
    }

    if (arEntry.Count > 0)
    {
        bool isWorn = false;
        bool isWornLeft = false;
        if (pExtraDataList)
        {
            isWorn = pExtraDataList->Contains(ExtraDataType::Worn);
            isWornLeft = pExtraDataList->Contains(ExtraDataType::WornLeft);
        }

        spdlog::debug("Adding item {:X}, count {}", pObject->formID, arEntry.Count);
        AddObjectToContainer(pObject, pExtraDataList, arEntry.Count, nullptr);

        // Not force-equipped (abForceEquip, Papyrus EquipItem's abPreventRemoval): the player could never take it off (S7).
        if (isWorn)
            EquipManager::Get()->Equip(Cast<Actor>(this), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().rightEquipSlot, false, false, false, false);
        else if (isWornLeft)
            EquipManager::Get()->Equip(Cast<Actor>(this), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().leftEquipSlot, false, false, false, false);
    }
    else if (arEntry.Count < 0)
    {
        spdlog::debug("Removing item {:X}, count {}", pObject->formID, -arEntry.Count);
        RemoveItem(pObject, -arEntry.Count, ITEM_REMOVE_REASON::kRemove, pExtraDataList, nullptr);
    }

    UpdateItemList(nullptr);
}

void TESObjectREFR::UpdateItemList(TESForm* pUnkForm) noexcept
{
    ENGINE_FUNCTION(updateItemList, 52849);
    updateItemList(this, pUnkForm);
}

bool TESObjectREFR::SetOpenState(bool aOpen, bool aSnap) noexcept
{
    ENGINE_FUNCTION(s_setOpenState, 14287);
    return s_setOpenState.Get()(this, aOpen, aSnap);
}

bool TESObjectREFR::IsAnOwner(const Actor* apActor, bool aUseFaction, bool aRequiresOwner) const noexcept
{
    ENGINE_FUNCTION(s_isAnOwner, 20210);
    return s_isAnOwner.Get()(this, apActor, aUseFaction, aRequiresOwner);
}

BGSEncounterZone* TESObjectREFR::GetLocationEncounterZone() const noexcept
{
    ENGINE_FUNCTION(s_getLocationEncounterZone, 20203);
    return s_getLocationEncounterZone.Get()(this);
}

bool TESObjectREFR::SetLockState(bool aLocked, uint8_t aLockLevel) noexcept
{
    Lock* pLock = GetLock();
    // Keep ExtraLock when carrying a nonzero lock level unlocked (Cmd_Unlock / LockpickingMenu 51968).
    if (!pLock && LockRow::NeedsExtraLock(aLocked, aLockLevel))
        pLock = CreateLock();
    if (!pLock)
        return !aLocked;
    pLock->lockLevel = aLockLevel;
    pLock->SetLock(aLocked);
    LockChange(); // AddLockChange (19512) past our hook
    return true;
}

void TESObjectREFR::EnableImpl() noexcept
{
    ENGINE_FUNCTION(s_enable, 19800);

    s_enable(this, false);
}

uint32_t TESObjectREFR::GetAnimationVariableInt(BSFixedString* apVariableName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(uint32_t, ObjectReference, GetAnimationVariableInt, BSFixedString*);

    return s_pGetAnimationVariableInt(this, apVariableName);
}

bool TESObjectREFR::SendAnimationEvent(BSFixedString* apEventName) noexcept
{
    return EngineVirtual(animationGraphHolder).SendAnimationEvent(apEventName);
}

bool TESObjectREFR::IsActivatorFurniture() const noexcept
{
    if (!baseForm || baseForm->formType != FormType::Furniture)
        return false;
    auto* pKeyword = static_cast<BGSKeyword*>(DefaultObjectManager::GetObject(DefaultObjectManager::kKeywordActivatorFurnitureNoPlayer));
    auto* pFurniture = Cast<TESObjectACTI>(baseForm);
    return pKeyword && pFurniture && EngineVirtual(pFurniture->keywordForm).Contains(pKeyword);
}

std::string TESObjectREFR::PickActivatorFurnitureEvent(Actor& aActivator, bool aDefaultProcessingOnly) noexcept
{
    const auto* pFlags = static_cast<ExtraFlags*>(extraData.GetByType(ExtraDataType::Flags));
    const bool cBlocked = !aDefaultProcessingOnly && pFlags && (pFlags->flags & ExtraFlags::kBlockActivate);
    if (!IsActivatorFurniture() || cBlocked || aActivator.actorState.GetSitSleepState())
        return {};
    ENGINE_FUNCTION(s_pickIdleForAction, 24602);
    POINTER_SKYRIMSE(void*, s_idleSelector, 400451); // the global 17420 passes to 24602

    auto* pAction = static_cast<BGSAction*>(DefaultObjectManager::GetObject(DefaultObjectManager::kActionActivate));
    if (!pAction || !*s_idleSelector.Get())
        return {};
    // As 17420: the furniture itself in the actor's slot, no target.
    TESActionData data(2, reinterpret_cast<Actor*>(this), pAction, nullptr);
    s_pickIdleForAction(*s_idleSelector.Get(), &data);
    return data.eventName.AsAscii() ? std::string(data.eventName.AsAscii()) : std::string{};
}
