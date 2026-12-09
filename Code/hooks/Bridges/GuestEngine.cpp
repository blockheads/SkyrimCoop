#include <StealthEye.h>
#include <Bridges/GuestEngine.h>
#include <atomic>
#include <core/CreatedIds.h>
#include <core/World.h>
#include <GuestNpcs.h>
#include <scripts/QuestStarts.h>

#include <physics/IBodyBridge.h>
#include <Bridges/ReferenceBodies.h>

#include <items/ContainerItems.h>
#include <items/LooseItems.h>
#include <PlayerHands.h>
#include <AiStateEvents.h>
#include <EffectEvents.h>
#include <FactionEvents.h>
#include <PlayerEvents.h>
#include <ReferenceEvents.h>
#include <ActorValueEvents.h>
#include <ContainerEvents.h>

#include <Bridges/BridgeTrail.h>
#include <items/Overrides.h>
#include <ReferenceStates.h>
#include <core/FormIds.h>
#include <core/SessionIds.h>

#include <ExtraData/ExtraContainerChanges.h>
#include <Forms/BGSLocation.h>
#include <Forms/TESGlobal.h>
#include <world/FormChangeRows.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWeather.h>
#include <Misc/BGSStoryManager.h>
#include <Misc/StoryEvents.h>
#include <scripts/SystemQuests.h>
#include <Papyrus/GlobalCall.h>
#include <Papyrus/GuestScripts.h>
#include <scripts/PartyRules.h>
#include <Papyrus/WorldEvents.h>
#include <Utils.h>
#include <TES.h>
#include <Sky/Sky.h>
#include <Actor.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <TimeManager.h>
#include <WorldCalls.h>
#include <TimeCalls.h>
#include <CharacterCalls.h>
#include <ScriptCalls.h>
#include <ItemCalls.h>

namespace
{
// Running or starting.
constexpr uint16_t kStartedQuestFlags = QuestStarts::cStartedFlags;

// The quest's flags under aMask set to aFlags', the change recorded.
void SetQuestFlags(TESQuest& aQuest, uint16_t aMask, uint16_t aFlags) noexcept
{
    const uint16_t cFlags = (aQuest.flags & ~aMask) | (aFlags & aMask);
    if (cFlags == aQuest.flags)
        return;
    aQuest.flags = cFlags;
    aQuest.MarkChanged(TESQuest::kChangeQuestFlags);
}

// Every role emptied, as the engine's stop does (25049).
void ClearFills(TESQuest& aQuest) noexcept
{
    for (BGSBaseAlias* pAlias : aQuest.aliases)
    {
        if (!pAlias)
            continue;
        const uint32_t cId = pAlias->aliasId;
        if (aQuest.GetRefAlias(cId))
        {
            if (aQuest.GetAliasedRef(cId))
                aQuest.ClearRefAlias(pAlias);
        }
        else if (aQuest.GetAliasedLocation(cId))
            aQuest.ClearLocationAlias(pAlias);
    }
}

void ApplyStages(TESQuest& aQuest, const QuestState& acQuest, bool aAsLoad) noexcept
{
    bool changed = false;
    for (const uint16_t cIndex : acQuest.DoneStages)
    {
        TESQuest::Stage* pStage = aQuest.GetStage(cIndex);
        if (!pStage || pStage->IsDone())
            continue;
        // Live: the engine's SetStage (journal, completion, events), the fragment the host's game ran left out.
        if (!aAsLoad && ScriptCalls::SetStageWithoutFragments(aQuest, cIndex))
            continue;
        pStage->SetDone(true);
        changed = true;
    }
    for (TESQuest::Stage* pStage : aQuest.stages)
        if (pStage && pStage->IsDone() && !std::ranges::binary_search(acQuest.DoneStages, pStage->stageIndex))
        {
            pStage->SetDone(false);
            changed = true;
        }
    if (aQuest.currentStage != acQuest.CurrentStage)
    {
        aQuest.currentStage = acQuest.CurrentStage;
        changed = true;
    }
    if (changed)
        aQuest.MarkChanged(TESQuest::kChangeStages);
}

void ApplyObjectives(TESQuest& aQuest, const QuestState& acQuest, bool aAsLoad) noexcept
{
    bool changed = false;
    for (TESQuest::Objective* pObjective : aQuest.objectives)
    {
        if (!pObjective)
            continue;
        // Hidden ones are not sent.
        const auto cSent = std::ranges::find(acQuest.Objectives, pObjective->index, &QuestObjective::Index);
        const uint8_t cWanted = cSent != acQuest.Objectives.end() ? cSent->State : 0;
        if (pObjective->state == cWanted)
            continue;
        if (aAsLoad)
        {
            pObjective->state = cWanted;
            changed = true;
        }
        else
            pObjective->SetState(cWanted);
    }
    if (changed)
        aQuest.MarkChanged(TESQuest::kChangeObjectives);
}

TESObjectREFR* FindReference(const GameId& acId) noexcept
{
    return Cast<TESObjectREFR>(TESForm::GetById(ToGame(acId)));
}

// Toggled only from the state the host's door was in before: one already where it went is left.
bool ActivateDoor(TESObjectREFR& aDoor, const ObjectChange& acChange) noexcept
{
    auto* pActivator = FindReference(acChange.Activator);
    if (!pActivator)
        return false;
    if (aDoor.GetOpenState() == static_cast<TESObjectREFR::OpenState>(acChange.OpenState))
        WorldCalls::Activate(aDoor, pActivator, 0, nullptr, 1, 0);
    return true;
}

// As the host's script played it (false: the graph is still in a clip and refuses it): the event PlayAnimation (56205) and PlayAnimationAndWait (56206) send the graph.
bool PlayAnimation(TESObjectREFR& aObject, const ObjectChange& acChange) noexcept
{
    BSFixedString event(acChange.Animation.empty() ? acChange.Event.c_str() : acChange.Animation.c_str());
    const bool cTaken = aObject.SendAnimationEvent(&event);
    if (cTaken)
        spdlog::debug("GuestEngine: {:X} plays {}", aObject.formID, event.AsAscii());
    return cTaken;
}


// The references this game's engine created since it joined (13723, the engine's threads): never a save's.
std::mutex s_madeHereLock;
std::unordered_set<uint32_t> s_madeHere;

void OnMadeHere(uint32_t aFormId) noexcept
{
    std::scoped_lock _{s_madeHereLock};
    s_madeHere.insert(aFormId);
}

bool MadeHere(uint32_t aFormId) noexcept
{
    std::scoped_lock _{s_madeHereLock};
    return s_madeHere.contains(aFormId);
}

// Its NPCs shown before the session (the host's save loads before the guest connects, join-flow.md) lose their 3D.
void HideHeldNpcs() noexcept
{
    ProcessLists* pLists = ProcessLists::Get();
    if (!pLists)
        return;
    std::vector<uint32_t> shown;
    for (auto* pHandles : {&pLists->highActorHandleArray, &pLists->middleHighActorHandleArray})
        for (uint32_t i = 0; i < pHandles->length; ++i)
            if (const auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle((*pHandles)[i])))
                shown.push_back(pActor->formID);
    // Not while walking the lists: a reload takes the actor out of them.
    for (const uint32_t cFormId : shown)
        if (auto* pActor = Cast<Actor>(TESForm::GetById(cFormId)))
            CharacterCalls::ApplyHeld3D(*pActor);
}

std::atomic<bool> s_decidesWorld{true};
} // namespace

GuestEngine::GuestEngine(IBodyBridge& aBodies) noexcept
    : m_bodyBridge(aBodies)
    , m_moving(m_reads, false)
{
    m_bodyBridge.SetReferences([this](const GameId& acId) {
        const TESObjectREFR* pObject = FindReference(acId);
        return pObject ? pObject->formID : 0u;
    }, [this](uint32_t aFormId) {
        const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
        return pObject ? HostIdOf(*pObject) : std::nullopt;
    });
    ItemCalls::SetPickUpGate([this](TESObjectREFR& aObject) { return IsPartyItem(aObject); });
    ContainerEvents::Start();
    PlayerHands::Watch(true);
    AiStateEvents::Start();
    EffectEvents::Start();
    PlayerEvents::Start();
    FactionEvents::Start();
    ReferenceEvents::Start();
    ActorValueEvents::Start();
    {
        std::scoped_lock _{s_madeHereLock};
        s_madeHere.clear();
    }
    WorldCalls::WatchCreated(&OnMadeHere);
}

GuestEngine::~GuestEngine() noexcept
{
    m_bodyBridge.SetReferences({}, {});
    ItemCalls::SetPickUpGate({});
    // The host's created objects go with the session: a next one makes them again.
    World::Get().ctx().at<CreatedIds>().Clear();
    WorldCalls::WatchCreated(nullptr);
    for (const auto& [cHostId, cHandle] : m_created)
        if (TESObjectREFR* pMade = TESObjectREFR::GetByHandle(cHandle); pMade && !pMade->IsDeleted())
        {
            pMade->DisableImpl();
            pMade->SetDelete(true);
        }
    ContainerEvents::Stop();
    PlayerHands::Watch(false);
    AiStateEvents::Stop();
    EffectEvents::Stop();
    PlayerEvents::Stop();
    FactionEvents::Stop();
    ReferenceEvents::Stop();
    ActorValueEvents::Stop();
}

void GuestEngine::SetCalendar(const TimeModel& acTime) noexcept
{
    TimeData* pTime = TimeData::Get();
    if (!pTime || !pTime->GameYear || !pTime->GameMonth || !pTime->GameDay || !pTime->GameHour || !pTime->GameDaysPassed || !pTime->TimeScale)
        return;
    pTime->TimeScale->f = acTime.TimeScale;
    pTime->GameYear->f = static_cast<float>(acTime.Year);
    pTime->GameMonth->f = static_cast<float>(acTime.Month);
    pTime->GameDay->f = static_cast<float>(acTime.Day);
    pTime->GameHour->f = acTime.Time;
    // Whole days in rawDaysPassed, the day's part from the hour: as Calendar::Update writes them.
    pTime->rawDaysPassed = static_cast<float>(acTime.DaysPassed);
    pTime->GameDaysPassed->f = pTime->rawDaysPassed + acTime.Time / 24.f;
}

bool GuestEngine::HoldWeather(const GameId& acWeather) noexcept
{
    TESWeather* pWeather = Cast<TESWeather>(TESForm::GetById(ToGame(acWeather)));
    Sky* pSky = Sky::Get();
    if (!pWeather || !pSky)
        return pWeather != nullptr;
    // The game changes its weather in many places (no single SetWeather): hold it as the forced one, faded into.
    const TESWeather* pShown = pSky->GetWeather();
    if (pSky->pOverrideWeather != pWeather && !(pShown && pShown->formID == Sky::kWorldMapWeather))
    {
        BridgeTrail::Record("HoldWeather", pWeather->formID);
        spdlog::info("HoldWeather: {:X} again (showing {:X}, fading out {:X}, forced {:X})", pWeather->formID,
                     pShown ? pShown->formID : 0, pSky->pLastWeather ? pSky->pLastWeather->formID : 0,
                     pSky->pOverrideWeather ? pSky->pOverrideWeather->formID : 0);
        TimeCalls::FadeTo(*pSky, pWeather, true);
    }
    // Held, it never ages out (Sky's UpdateWeather hook; dropped mid-fade, where 26231 starts no change, set again here).
    Sky::s_pHeldWeather = pWeather;
    return true;
}

void GuestEngine::ReleaseWeather() noexcept
{
    BridgeTrail::Record("ReleaseWeather", 0);
    Sky::s_pHeldWeather = nullptr;
    if (Sky* pSky = Sky::Get())
        pSky->ReleaseWeatherOverride();
}

GameId GuestEngine::ReadWeatherRegion() const noexcept
{
    const TESRegion* pRegion = Sky::PlayerWeatherRegion();
    return pRegion ? ToSession(pRegion->formID).value_or(GameId{}) : GameId{};
}

void GuestEngine::HoldEye(const DetectionRules::EyeReading& acReading) noexcept
{
    StealthEye::Hold(acReading);
}

void GuestEngine::ReleaseEye() noexcept
{
    StealthEye::Hold(std::nullopt);
}

bool GuestEngine::RunPlayerNative(const Payloads::RoutedCall& acCall, std::function<void(LocalValue)> aOnReturn) noexcept
{
    const auto cCall = Utils::ToLocalCall(acCall.Call);
    if (!cCall || !GlobalCall::IsAllowedRoutedCall(*cCall))
    {
        if (cCall)
            spdlog::warn("GuestEngine: refused non-engine native {}.{} from host", cCall->Class, cCall->Function);
        return false;
    }
    // Untagged, a screen call is the story's and goes back out (HookCallQueued tags it).
    const GuestScripts::ScopedCause cOwnPlayer(PartyRules::kRoutedCallCause);
    return GlobalCall::QueueCall(*cCall, std::move(aOnReturn));
}

bool GuestEngine::RunScenePackage(const GameId& acPackage) noexcept
{
    auto* pPackage = Cast<TESPackage>(TESForm::GetById(ToGame(acPackage)));
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPackage || !pPlayer)
        return false;
    pPlayer->SetAIDriven(true);
    pPlayer->PutOwnerPackage(pPackage);
    return true;
}

void GuestEngine::EndScenePackage() noexcept
{
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        pPlayer->SetAIDriven(false);
}

bool GuestEngine::SetGlobal(const GlobalValue& acGlobal) noexcept
{
    auto* pGlobal = Cast<TESGlobal>(TESForm::GetById(ToGame(acGlobal.Id)));
    if (!pGlobal || pGlobal->IsConstant() || SystemQuests::IsGlobal(pGlobal->formID))
        return false;
    pGlobal->f = acGlobal.Value;
    return true;
}

void GuestEngine::ApplyQuest(const QuestState& acQuest, bool aAsLoad) noexcept
{
    // A system quest's instance is this player's own (docs/design/system-quests.md).
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(ToGame(acQuest.Id)));
    if (!pQuest || SystemQuests::Is(pQuest->formID))
        return;
    TESQuest& quest = *pQuest;

    // Running or starting first, without this game's own start: no alias rolls, no start-up stage of its own. Its
    // dialogue lines are read in as its start reads them (a quest's lines exist only once it starts).
    if (acQuest.Flags & kStartedQuestFlags)
    {
        const uint16_t cWas = quest.flags;
        SetQuestFlags(quest, kStartedQuestFlags, acQuest.Flags);
        if (QuestStarts::LoadsDialogue(cWas, quest.flags))
            quest.LoadDialogue();
    }
    if (ApplyFills(quest, acQuest))
        m_pendingAliases.erase(quest.formID);
    else
        m_pendingAliases[quest.formID] = acQuest;
    ApplyStages(quest, acQuest, aAsLoad);
    ApplyObjectives(quest, acQuest, aAsLoad);

    if (aAsLoad)
    {
        SetQuestFlags(quest, QuestState::kFlags, acQuest.Flags);
        return;
    }
    // Live: completed and failed through the engine's calls (journal, HUD), then stopped if the host's is.
    const auto cDiffers = [&](uint16_t aFlag) { return (acQuest.Flags & aFlag) != (quest.flags & aFlag); };
    if (cDiffers(TESQuest::Completed))
        quest.SetCompleted(acQuest.Flags & TESQuest::Completed);
    if (cDiffers(TESQuest::Failed))
        quest.SetFailed(acQuest.Flags & TESQuest::Failed);
    SetQuestFlags(quest, kStartedQuestFlags, acQuest.Flags);
}

bool GuestEngine::DecidesWorld() noexcept
{
    return s_decidesWorld.load(std::memory_order_relaxed);
}

bool GuestEngine::ResolveConsoleTarget(TESObjectREFR* apTarget, uint32_t& aActorId, GameId& aObjectId) noexcept
{
    aActorId = 0;
    aObjectId = GameId{};
    if (!apTarget)
        return true;
    if (Cast<Actor>(apTarget))
    {
        const auto cActorId = Utils::GetSessionIdByFormId(apTarget->formID);
        if (!cActorId)
            return false;
        aActorId = *cActorId;
        return true;
    }
    if (const auto cObjectId = ToSession(apTarget->formID))
    {
        aObjectId = *cObjectId;
        return true;
    }
    if (const auto cCreated = World::Get().ctx().at<CreatedIds>().ToSession(apTarget->formID))
    {
        aObjectId = *cCreated;
        return true;
    }
    return false;
}

void GuestEngine::SetDecidesWorld(bool aOn) noexcept
{
    s_decidesWorld.store(aOn, std::memory_order_relaxed);
    ScriptCalls::SetPicksQuests(aOn);
    WorldEvents::SetDelivered(aOn);
    ItemCalls::SetRollsWorldContainers(aOn);
    ItemCalls::SetPicksLeveledBases(aOn);
    ItemCalls::SetMovesContainerItems(aOn);
    StoryEvents::SetSends(!aOn);
    GuestNpcs::SetHolding(!aOn);
    if (!aOn)
        HideHeldNpcs();
}

std::optional<StoryEvent> GuestEngine::ReadStoryEvent(const OwnStoryEvent& acEvent) const noexcept
{
    return StoryEvents::ToSend(acEvent);
}

std::optional<ObjectChange> GuestEngine::ReadContainerItems(uint32_t aObjectFormId, uint32_t aItemFormId) const noexcept
{
    return ::ReadContainerItems(aObjectFormId, aItemFormId);
}

std::optional<ObjectChange> GuestEngine::ReadObjectState(uint32_t aObjectFormId, ObjectChange::Kind aKind) const noexcept
{
    const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aObjectFormId));
    const auto cId = pObject ? HostIdOf(*pObject) : std::nullopt; // a host-created one's shared id too
    return cId ? ReferenceStates::ReadRow(*pObject, *cId, aKind) : std::nullopt;
}

TESObjectREFR* GuestEngine::FindFillReference(TESQuest& aQuest, const QuestAliasFill& acFill) const noexcept
{
    if (acFill.ActorId)
        return Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(acFill.ActorId)));
    if (TESObjectREFR* pRef = FindReference(acFill.Ref))
        return pRef;
    const uint32_t cCellId = acFill.Cell.BaseId ? ToGame(acFill.Cell) : 0;
    return cCellId ? TESObjectREFR::LoadFromPlugin(ToGame(acFill.Ref), cCellId, acFill.GridX, acFill.GridY, &aQuest) : nullptr;
}

bool GuestEngine::ApplyFills(TESQuest& aQuest, const QuestState& acQuest) const noexcept
{
    bool ready = true;
    // A stopped quest's roles are empty on the host, so none come.
    if (!(acQuest.Flags & kStartedQuestFlags))
        ClearFills(aQuest);
    for (const auto& cFill : acQuest.Aliases)
    {
        BGSBaseAlias* pAlias = aQuest.GetRefAlias(cFill.AliasId);
        if (!pAlias || cFill.HostOnly)
            continue;
        TESObjectREFR* pRef = cFill.Ref.BaseId || cFill.ActorId ? FindFillReference(aQuest, cFill) : nullptr;
        if ((cFill.Ref.BaseId || cFill.ActorId) && !pRef)
        {
            ready &= !cFill.ActorId;
            continue;
        }
        if (aQuest.GetAliasedRef(cFill.AliasId) == pRef)
            continue;
        if (pRef)
            aQuest.ForceRefIntoAlias(cFill.AliasId, pRef);
        else
            aQuest.ClearRefAlias(pAlias);
    }
    for (const auto& cFill : acQuest.Locations)
    {
        auto* pLocation = cFill.Location.BaseId ? Cast<BGSLocation>(TESForm::GetById(ToGame(cFill.Location))) : nullptr;
        BGSBaseAlias* pAlias = aQuest.GetAlias(cFill.AliasId);
        if (!pAlias || aQuest.GetAliasedLocation(cFill.AliasId) == pLocation)
            continue;
        if (pLocation)
            aQuest.ForceLocationIntoAlias(cFill.AliasId, pLocation);
        else
            aQuest.ClearLocationAlias(pAlias);
    }
    return ready;
}

void GuestEngine::RetryQuestAliases() noexcept
{
    for (auto it = m_pendingAliases.begin(); it != m_pendingAliases.end();)
    {
        auto* pQuest = Cast<TESQuest>(TESForm::GetById(it->first));
        if (!pQuest || ApplyFills(*pQuest, it->second))
            it = m_pendingAliases.erase(it);
        else
            ++it;
    }
}



TESObjectREFR* GuestEngine::FindReference(const GameId& acId) const noexcept
{
    if (acId.ModId != ObjectChange::kCreatedModId)
        return ::FindReference(acId);
    const auto it = m_created.find(acId.BaseId);
    return it != m_created.end() ? TESObjectREFR::GetByHandle(it->second) : nullptr;
}

bool GuestEngine::Create(const ObjectChange& acChange) noexcept
{
    if (const TESObjectREFR* pMade = FindReference(acChange.Object); pMade && !pMade->IsDeleted())
        return true;
    // Loaded with the host's save as this game joined: a save keeps a created reference's id (measured, summons.md).
    // Not one this game made since, or already another's copy (a later creation of the host's reusing the id).
    auto* pSaved = Cast<TESObjectREFR>(TESForm::GetById(0xFF000000 | acChange.Object.BaseId));
    const auto& createdIds = World::Get().ctx().at<CreatedIds>();
    if (pSaved && pSaved->formType != FormType::Character && !pSaved->IsDeleted() && pSaved->baseForm &&
        pSaved->baseForm->formID == ToGame(acChange.Item) && !MadeHere(pSaved->formID) && !createdIds.ToSession(pSaved->formID) &&
        !std::ranges::any_of(m_ownDrops, [pSaved](const auto& acDrop) { return TESObjectREFR::GetByHandle(acDrop.second) == pSaved; }))
    {
        m_created[acChange.Object.BaseId] = pSaved->GetHandle().handle.iBits;
        World::Get().ctx().at<CreatedIds>().Link(pSaved->formID, acChange.Object);
        return true;
    }
    ObjectChange::Placement placement;
    if (!ObjectChange::UnpackPlacement(acChange.Data, placement))
        return false;
    // An item with its count and extra data (a drop), else its base alone.
    const TESObjectREFR* pMade = MakeLooseItem(acChange.Item, acChange.Stacks.empty() ? nullptr : &acChange.Stacks[0], placement);
    if (!pMade)
        return false;
    m_created[acChange.Object.BaseId] = pMade->GetHandle().handle.iBits;
    World::Get().ctx().at<CreatedIds>().Link(pMade->formID, acChange.Object);
    return true;
}

std::optional<DropItemRequest> GuestEngine::ReadDrop(uint32_t aFormId) noexcept
{
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    const auto cItem = pObject ? ReadLooseItem(*pObject) : std::nullopt;
    const auto cPlacement = cItem ? ReadPlacement(*pObject) : std::nullopt;
    if (!cPlacement)
        return std::nullopt;
    m_ownDrops[aFormId] = pObject->GetHandle().handle.iBits;
    DropItemRequest drop;
    drop.Tag = aFormId;
    drop.Item = *cItem;
    drop.Placement = *cPlacement;
    return drop;
}

bool GuestEngine::AdoptDrop(uint32_t aTag, const GameId& acObject) noexcept
{
    const auto it = m_ownDrops.find(aTag);
    if (it == m_ownDrops.end())
        return false;
    const uint32_t cHandle = it->second;
    m_ownDrops.erase(it);
    const TESObjectREFR* pOwn = TESObjectREFR::GetByHandle(cHandle);
    if (!pOwn || pOwn->IsDeleted())
        return false;
    if (acObject == GameId{})
        return true;
    m_created[acObject.BaseId] = cHandle;
    World::Get().ctx().at<CreatedIds>().Link(pOwn->formID, acObject);
    m_adopted.push_back({.Object = acObject});
    return true;
}

std::vector<BodyKey> GuestEngine::TakeAdoptedDrops() noexcept
{
    return std::exchange(m_adopted, {});
}

bool GuestEngine::IsPartyItem(const TESObjectREFR& acObject) const noexcept
{
    if (!IsCreatedForm(acObject.formID))
        return false;
    if (m_ownDrops.contains(acObject.formID))
        return true;
    return std::ranges::any_of(m_created, [&](const auto& acCreated) { return TESObjectREFR::GetByHandle(acCreated.second) == &acObject; });
}

std::optional<PickUpRequest> GuestEngine::ReadPickUp(uint32_t aFormId) const noexcept
{
    const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    if (!pObject || !IsPartyItem(*pObject))
        return std::nullopt;
    PickUpRequest request;
    if (m_ownDrops.contains(aFormId))
        request.Tag = aFormId;
    else
        request.Object = HostIdOf(*pObject).value_or(GameId{});
    return request;
}

void GuestEngine::PickUp(const NotifyPickUp& acGrant) noexcept
{
    uint32_t handle = 0;
    if (const auto it = m_created.find(acGrant.Object.BaseId); acGrant.Object.ModId == ObjectChange::kCreatedModId && it != m_created.end())
    {
        handle = it->second;
        if (const TESObjectREFR* pTwin = TESObjectREFR::GetByHandle(handle))
            World::Get().ctx().at<CreatedIds>().Unlink(pTwin->formID);
        m_created.erase(it);
        m_taken.insert(acGrant.Object.BaseId);
    }
    if (const auto it = m_ownDrops.find(acGrant.Tag); acGrant.Tag && it != m_ownDrops.end())
    {
        handle = it->second;
        m_ownDrops.erase(it);
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    TESObjectREFR* pTwin = handle ? TESObjectREFR::GetByHandle(handle) : nullptr;
    if (pTwin && !pTwin->IsDeleted() && !pTwin->IsDisabled())
    {
        ItemCalls::PickUpGranted(*pPlayer, *pTwin, ReadLooseItem(*pTwin).value_or(acGrant.Item).Count);
        return;
    }
    // Its twin is gone here (the host's deletion came first): the item itself, as a pickup raises it.
    ItemCalls::AddOrRemoveItem(*pPlayer, acGrant.Item);
}

bool GuestEngine::HasLiveBody(const GameId& acObject) noexcept
{
    TESObjectREFR* pObject = FindReference(acObject);
    return pObject && pObject->GetNiNode() && !ReferenceBodies::ReadFrames(*pObject).empty();
}

bool GuestEngine::ApplyObjectChange(const ObjectChange& acChange, bool aLoad) noexcept
{
    // The host's change, already sent: our hooks raise no events for it, so nothing goes back.
    const ScopedHostChangeOverride _;
    if (acChange.Type == ObjectChange::Kind::kCreate)
        return Create(acChange);
    // A cell's owner (the party's house) or flags (a shop opened), FormChangeRows: every game has the cell, loaded or not.
    if (auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(ToGame(acChange.Object))))
    {
        if (acChange.Type == ObjectChange::Kind::kCellFlags)
        {
            pCell->SetSavedFlags(static_cast<uint16_t>(acChange.Value & FormChangeRows::cCellSavedFlags));
            return true;
        }
        if (acChange.Type != ObjectChange::Kind::kOwner)
            return false;
        TESForm* pOwner = acChange.Item.BaseId ? TESForm::GetById(ToGame(acChange.Item)) : nullptr;
        if (acChange.Item.BaseId && !pOwner)
            return false;
        if (pCell->GetOwner() != pOwner)
            pCell->SetOwner(pOwner);
        return true;
    }
    auto* pObject = FindReference(acChange.Object);
    // The host's deletion of one this game's player picked up: done already.
    if (!pObject && acChange.Object.ModId == ObjectChange::kCreatedModId && m_taken.erase(acChange.Object.BaseId))
        return true;
    if (!pObject)
        return false;
    // Equal graph bytes can still have stale world transforms after the native save load.
    if (aLoad && acChange.Type != ObjectChange::Kind::kGraph && ReferenceStates::Matches(*pObject, acChange))
        return true;
    switch (acChange.Type)
    {
    case ObjectChange::Kind::kMove: return PlaceAtHostRest(*pObject, acChange);
    case ObjectChange::Kind::kActivate: return ActivateDoor(*pObject, acChange);
    case ObjectChange::Kind::kAnimation: return PlayAnimation(*pObject, acChange);
    case ObjectChange::Kind::kRecord:
        ReferenceStates::RecordRows(*pObject, acChange.Value);
        return true;
    case ObjectChange::Kind::kContents: return ApplyContainerContents(*pObject, acChange);
    case ObjectChange::Kind::kItems: return ApplyContainerItems(*pObject, acChange);
    default: return ReferenceStates::Apply(*pObject, acChange);
    }
}

std::vector<uint32_t> GuestEngine::AttachedCells() const noexcept
{
    std::vector<uint32_t> cells;
    if (const TES* pTes = TES::Get())
        for (const TESObjectCELL* pCell : pTes->AttachedCells())
            if (pCell->IsFullyLoaded())
                cells.push_back(pCell->formID);
    return cells;
}

std::optional<CellStateRequest> GuestEngine::ReadCellChanges(uint32_t aCellFormId) const noexcept
{
    auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(aCellFormId));
    const auto cCell = pCell && pCell->IsValid() ? ToSession(aCellFormId) : std::nullopt;
    if (!cCell)
        return std::nullopt;
    CellStateRequest request;
    request.Cell = *cCell;
    for (const TESObjectREFR* pRef : pCell->GetReferences())
    {
        ChangedReference changed;
        changed.Flags = ReferenceStates::ChangedRows(*pRef) | ReferenceStates::LinkedLockRows(*pRef);
        if (const auto cId = changed.Flags ? ToSession(pRef->formID) : std::nullopt)
        {
            changed.Id = *cId;
            request.Changed.push_back(changed);
        }
    }
    return request;
}

bool GuestEngine::IsCellAttached(const GameId& acCell) const noexcept
{
    const auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(ToGame(acCell)));
    return pCell && pCell->IsValid();
}

bool GuestEngine::IsPlacementPending(const GameId& acObject) const noexcept
{
    return std::ranges::any_of(m_placed, [&](const auto& acPlaced) { return acPlaced.first.Object == acObject; });
}

bool GuestEngine::Adopting(const GameId& acObject) const noexcept
{
    return std::ranges::any_of(m_adopted, [&acObject](const BodyKey& acKey) { return acKey.Object == acObject; });
}
