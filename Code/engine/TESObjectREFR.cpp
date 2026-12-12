#include <DynamicPersistence.h>
#include <Memory.h>
#include <Animation/GraphReference.h>
#include <Havok/AnimationGraphState.h>
#include <atomic>
#include <cstring>
#include <SaveLoad.h>

#include <References.h>
#include <ExtraData/ExtraOwnership.h>

#include <Misc/GameVM.h>
#include <Functions/Papyrus.h>

#include <ExtraData/ExtraContainerChanges.h>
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



#include <RTTI.h>

#include <Utils.h>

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

uint32_t TESObjectREFR::FormIdByHandle(uint32_t aHandle) noexcept
{
    ENGINE_FUNCTION(s_getRefrByHandle, 17201);
    TESObjectREFR* pRef = nullptr;
    s_getRefrByHandle.Get()(aHandle, pRef);
    if (!pRef)
        return 0;
    const uint32_t id = pRef->formID;
    pRef->handleRefObject.DecRefHandle();
    return id;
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

TESObjectREFR* TESObjectREFR::LoadFromPlugin(uint32_t aRefId, uint32_t aCellId, int16_t aGridX, int16_t aGridY,
                                             TESForm* apOwner, bool* apPromoted) noexcept
{
    if (apPromoted)
        *apPromoted = false;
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
    if (apPromoted)
        *apPromoted = handles.length == 1;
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

const void* TESObjectREFR::GraphKey(int aIndex, const void** appManager) const noexcept
{
    const void* pKey = nullptr;
    WithGraphs(*this, [&](BSAnimationGraphManager* apManager) {
        if (appManager)
            *appManager = apManager;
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

bool TESObjectREFR::Delete() noexcept
{
    // The plugin can load without observing the VM's native registration. Address 56154
    // runs the same native, including the post-render DeleteFunctor, with no script stack.
    auto* vm = GameVM::Get();
    if (IsTemporary() && !IsDeleted() && vm && vm->virtualMachine)
    {
        ENGINE_FUNCTION(remove, 56154);
        return remove(vm->virtualMachine, 0, this);
    }
    return false;
}

// Skyrim: MoveTo() can fail, causing the object to be deleted
void TESObjectREFR::MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept
{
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
    ENGINE_FUNCTION(getOpenState, 56177);
    auto* vm = GameVM::Get();
    return vm && vm->virtualMachine ? static_cast<OpenState>(getOpenState(vm->virtualMachine, 0, this)) : kNone;
}

ExtraContainerChanges::Data* TESObjectREFR::GetContainerChanges() const noexcept
{
    ENGINE_FUNCTION(s_getContainerChangs, 16040);

    return s_getContainerChangs(this);
}

void TESObjectREFR::RemoveAllItems() noexcept
{
    ENGINE_FUNCTION(removeAllItems, 56215);
    auto* vm = GameVM::Get();
    if (vm && vm->virtualMachine)
        removeAllItems(vm->virtualMachine, 0, this, nullptr, false, true);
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

void TESObjectREFR::EnableImpl() noexcept
{
    ENGINE_FUNCTION(s_enable, 19800);

    s_enable(this, false);
}

uint32_t TESObjectREFR::GetAnimationVariableInt(BSFixedString* apVariableName) noexcept
{
    ENGINE_FUNCTION(getAnimationVariableInt, 56166);
    auto* vm = GameVM::Get();
    if (!vm || !vm->virtualMachine || !apVariableName)
        return 0;
    return static_cast<uint32_t>(getAnimationVariableInt(vm->virtualMachine, 0, this, *apVariableName));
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
