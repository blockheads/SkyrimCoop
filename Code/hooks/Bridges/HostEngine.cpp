#include <Combat/Traps.h>
#include <combat/TrapRules.h>
#include <ConsoleHook.h>
#include <core/CreatedIds.h>
#include <core/World.h>
#include <FarAnimations.h>
#include <Bridges/PlacedByGame.h>
#include <Bridges/HostEngine.h>
#include <Papyrus/GlobalCall.h>
#include <Papyrus/GuestScripts.h>
#include <PlayerHands.h>
#include <StealthEye.h>
#include <scripts/SystemQuests.h>
#include <core/MainLoopTasks.h>
#include <AI/FollowerTargets.h>

#include <items/ContainerItems.h>
#include <items/LooseItems.h>
#include <physics/IBodyBridge.h>
#include <AiStateEvents.h>
#include <EffectEvents.h>
#include <FactionEvents.h>
#include <PlayerEvents.h>
#include <ReferenceEvents.h>
#include <ActorValueEvents.h>
#include <QuestEvents.h>
#include <GlobalEvents.h>
#include <scripts/StoryEventRules.h>
#include <Misc/StoryEvents.h>
#include <ContainerEvents.h>

#include <Bridges/BridgeTrail.h>
#include <core/FormIds.h>
#include <core/ItemIds.h>

#include <Forms/FormChanges.h>
#include <Forms/BGSLocation.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWeather.h>
#include <world/FormChangeRows.h>
#include <ReferenceStates.h>
#include <world/WorldStateLog.h>
#include <TES.h>
#include <SaveLoad.h>
#include <Sky/Sky.h>
#include <Actor.h>
#include <Forms/MagicItem.h>
#include <Magic/EffectItem.h>
#include <Magic/MagicTarget.h>
#include <Messages/MagicMessages.h>
#include <ActorExtension.h>
#include <ExtraData/ExtraDataList.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <TimeManager.h>
#include <Utils.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <mutex>
#include <utility>
#include <RTTI.h>
#include <WorldCalls.h>
#include <TimeCalls.h>
#include <MagicCalls.h>
#include <ItemCalls.h>
#include <Intercepts/Pickup.h>
#include <core/SessionIds.h>

static_assert(QuestState::kFlags == (TESQuest::Enabled | TESQuest::Completed | TESQuest::Failed | TESQuest::StageWait));

namespace
{
// A role's fill as a guest can make it (QuestAliasFill): acCreated, the created references that went out.
QuestAliasFill ReadAliasFill(uint32_t aAliasId, const TESObjectREFR* apRef,
                             const std::unordered_map<uint32_t, uint32_t>& acCreated, std::unordered_set<uint32_t>& aPendingActors) noexcept
{
    QuestAliasFill fill{aAliasId};
    if (!apRef)
        return fill;
    if (apRef->IsTemporary())
    {
        if (Cast<Actor>(const_cast<TESObjectREFR*>(apRef)))
        {
            if (const auto cActor = Utils::GetSessionIdByFormId(apRef->formID))
            {
                fill.ActorId = *cActor;
                return fill;
            }
            aPendingActors.insert(apRef->formID);
        }
        fill.HostOnly = !acCreated.count(apRef->formID);
        fill.Ref = CreatedId(apRef->formID);
        return fill;
    }
    const TESObjectCELL* pCell = apRef->GetParentCellEx();
    const auto cRef = ToSession(apRef->formID);
    if (!cRef)
        return fill;
    fill.Ref = *cRef;
    if (!pCell)
        return fill;
    int32_t x = 0;
    int32_t y = 0;
    const bool cOutdoors = pCell->worldspace && pCell->GetGrid(x, y);
    fill.Cell = ToSession(cOutdoors ? pCell->worldspace->formID : pCell->formID).value_or(GameId{});
    fill.GridX = static_cast<int16_t>(x);
    fill.GridY = static_cast<int16_t>(y);
    return fill;
}

QuestState ReadQuest(TESQuest& aQuest, const GameId& acId, const std::unordered_map<uint32_t, uint32_t>& acCreated, std::unordered_set<uint32_t>& aPendingActors) noexcept
{
    QuestState quest{acId, static_cast<uint16_t>(aQuest.flags & QuestState::kFlags), aQuest.currentStage};
    for (const TESQuest::Stage* pStage : aQuest.stages)
        if (pStage && pStage->IsDone())
            quest.DoneStages.push_back(pStage->stageIndex);
    std::ranges::sort(quest.DoneStages);
    for (const TESQuest::Objective* pObjective : aQuest.objectives)
        if (pObjective && pObjective->state)
            quest.Objectives.push_back({pObjective->index, pObjective->state});
    // A stopped quest has its aliases cleared (25049): only a running or starting one's are read.
    if (aQuest.IsStopped())
    {
        QuestEvents::Changes().Track(aQuest.formID, {});
        return quest;
    }
    std::set<uint32_t> references;
    for (const BGSBaseAlias* pAlias : aQuest.aliases)
    {
        if (!pAlias)
            continue;
        if (aQuest.GetRefAlias(pAlias->aliasId))
        {
            const auto* pRef = aQuest.GetAliasedRef(pAlias->aliasId);
            if (pRef)
                references.insert(pRef->formID);
            quest.Aliases.push_back(ReadAliasFill(pAlias->aliasId, pRef, acCreated, aPendingActors));
            continue;
        }
        QuestLocationFill& fill = quest.Locations.emplace_back(QuestLocationFill{pAlias->aliasId});
        if (const BGSLocation* pLocation = aQuest.GetAliasedLocation(pAlias->aliasId))
            fill.Location = ToSession(pLocation->formID).value_or(GameId{});
    }
    QuestEvents::Changes().Track(aQuest.formID, references);
    return quest;
}

// What the engine did to references since the last update, filled on its threads (the change funnel and the
// created-reference hook); one HostEngine at a time. The lock is a leaf.
struct EngineLog
{
    struct Taken
    {
        std::vector<uint32_t> Created;          // in order
        std::unordered_map<uint32_t, uint32_t> Changed;   // form id: change flags, merged
        std::unordered_set<uint32_t> Removed;             // records that lost flags
    };

    void Created(uint32_t aFormId) noexcept
    {
        std::scoped_lock _(m_lock);
        m_taken.Created.push_back(aFormId);
    }

    void Changed(uint32_t aFormId, uint32_t aFlags, bool aRemoved) noexcept
    {
        std::scoped_lock _(m_lock);
        m_taken.Changed[aFormId] |= aFlags;
        if (aRemoved)
            m_taken.Removed.insert(aFormId);
    }

    Taken Take() noexcept
    {
        std::scoped_lock _(m_lock);
        return std::exchange(m_taken, {});
    }

private:
    std::mutex m_lock;
    Taken m_taken;
};

EngineLog s_log;

void OnCreated(uint32_t aFormId) noexcept
{
    if (!WorldCalls::ExplosionPlaces()) // its explosion's copy places it on every game
        s_log.Created(aFormId);
}

static_assert(FormChangeRows::cReferenceOwnership == TESObjectREFR::CHANGE_REFR_EXTRA_OWNERSHIP);

FormChangeRows::Form FormOf(const TESForm& acForm) noexcept
{
    return FormChangeRows::OfFormType(static_cast<uint8_t>(acForm.formType));
}

// An actor's rows its change record holds (FormChangeRows: its owner).
uint32_t ActorRows(const TESObjectREFR& acActor) noexcept
{
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    return pSaveLoad && acActor.formType == FormType::Character
               ? FormChangeRows::Sent(FormChangeRows::Form::kActor, pSaveLoad->ChangeFlags(acActor, FormChangeRows::cReferenceOwnership), 0)
               : 0;
}

// A cell's or an actor's owner (the party's house or horse): the owner's form, none as base id 0 (ReferenceStates'
// owner row).
ObjectChange OwnerRow(const GameId& acId, const TESForm* apOwner) noexcept
{
    return {.Type = ObjectChange::Kind::kOwner, .Object = acId, .Item = apOwner ? ToSession(apOwner->formID).value_or(GameId{}) : GameId{}};
}

// A world reference's, a cell's or an actor's recorded change (FormChangeRows; not a load's forced one). Removed:
// the record lost the flags (a state back to its default, or the engine dropping changes on a long wait).
void OnFormChange(const TESForm& acForm, uint32_t aFlags, bool aForced, bool aRecorded) noexcept
{
    const FormChangeRows::Form cForm = FormOf(acForm);
    const uint32_t cFlags = FormChangeRows::Sent(cForm, aFlags, ReferenceStates::SentFlags());
    if (!cFlags || !aRecorded || aForced)
        return;
    const BGSSaveLoadGame* pSaveLoad = BGSSaveLoadGame::Get();
    s_log.Changed(acForm.formID, cFlags, pSaveLoad && !pSaveLoad->HasChange(acForm, cFlags));
    if (cForm == FormChangeRows::Form::kReference && (cFlags & TESObjectREFR::CHANGE_REFR_MOVE))
        PlacedByGame::Mark(acForm.formID);
}

// A cell's flags a save keeps (FormChangeRows: a shop its owner opened).
ObjectChange CellFlagsRow(const GameId& acId, const TESObjectCELL& acCell) noexcept
{
    return {.Type = ObjectChange::Kind::kCellFlags, .Object = acId, .Value = acCell.GetSavedFlags()};
}

// A world object the host's game made (not an actor, a projectile or an explosion), as the guests make theirs: an
// item with its count and extra data (a drop), a script's hazard (an explosion's is each game's: OnCreated).
std::optional<ObjectChange> ReadCreate(TESObjectREFR& aRef) noexcept
{
    if ((aRef.formType != FormType::Reference && aRef.formType != FormType::PlacedHazard) || aRef.IsDeleted() || !aRef.baseForm || !Cast<TESBoundObject>(aRef.baseForm))
        return std::nullopt;
    const auto cObject = ToSessionOrCreated(aRef.formID);
    const auto cItem = ItemId(aRef.baseForm->formID);
    const auto cPlacement = ReadPlacement(aRef);
    if (!cObject || !cItem || !cPlacement)
        return std::nullopt;
    ObjectChange change{ObjectChange::Kind::kCreate, *cObject};
    change.Item = *cItem;
    change.Data = Wire::ToBytes(*cPlacement);
    if (const auto cLoose = ReadLooseItem(aRef); cLoose && (cLoose->Count != 1 || cLoose->ContainsExtraData()))
        change.Stacks.push_back(*cLoose);
    return change;
}

// The rows the host's record holds: a guest's record is made the same.
ObjectChange ReadRecord(const TESObjectREFR& acRef, const GameId& acId) noexcept
{
    ObjectChange record{ObjectChange::Kind::kRecord, acId};
    record.Value = ReferenceStates::RecordedRows(acRef);
    return record;
}

// A reference by its session id; one this game created by its 0xFF id.
TESObjectREFR* SharedReference(const GameId& acObject) noexcept
{
    const uint32_t cFormId = acObject.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acObject.BaseId : ToGame(acObject);
    return Cast<TESObjectREFR>(TESForm::GetById(cFormId));
}
} // namespace

HostEngine::HostEngine(IBodyBridge& aBodies) noexcept
    : m_bodyBridge(aBodies)
{
    // The bodies of the references the guests have (IBodyBridge: a guest's player's hand on them).
    m_bodyBridge.SetReferences([this](const GameId& acId) {
        const uint32_t cFormId = acId.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acId.BaseId : ToGame(acId);
        return cFormId && IsShared(cFormId) ? cFormId : 0u;
    }, [this](uint32_t aFormId) { return IsShared(aFormId) ? ToSessionOrCreated(aFormId) : std::nullopt; });
    // The host's player's pushes and hits take bodies too (HostBodies).
    PlayerHands::Watch(true);
    if (!FormChanges::Watch(&OnFormChange))
        spdlog::error("{}: no slot left to watch the change funnel, the references' state stays here", __FUNCTION__);
    FollowerTargets::Start();
    ContainerEvents::Start();
    AiStateEvents::Start();
    EffectEvents::Start();
    PlayerEvents::Start();
    FactionEvents::Start();
    ReferenceEvents::Start();
    ActorValueEvents::Start();
    QuestEvents::Start();
    GlobalEvents::Start();
    WorldCalls::WatchCreated(&OnCreated);
}

HostEngine::~HostEngine() noexcept
{
    m_bodyBridge.SetReferences({}, {});
    PlayerHands::Watch(false);
    m_bodyBridge.ForgetAll();
    WorldCalls::WatchCreated(nullptr);
    FormChanges::Unwatch(&OnFormChange);
    s_log.Take();
    PlacedByGame::ClearAll();
    FollowerTargets::Stop();
    ContainerEvents::Stop();
    AiStateEvents::Stop();
    EffectEvents::Stop();
    PlayerEvents::Stop();
    FactionEvents::Stop();
    ReferenceEvents::Stop();
    ActorValueEvents::Stop();
    QuestEvents::Stop();
    GlobalEvents::Stop();
}

std::optional<HostSky> HostEngine::ReadWeather() const noexcept
{
    const Sky* pSky = Sky::Get();
    const TESWeather* pWeather = pSky ? pSky->GetWeather() : nullptr;
    if (!pWeather || pWeather->formID == Sky::kWorldMapWeather)
        return std::nullopt;
    const auto cWeather = ToSession(pWeather->formID);
    if (!cWeather)
        return std::nullopt;
    const TESRegion* pRegion = Sky::PlayerWeatherRegion();
    // Forced: a script's or the console's, overriding, or set and the region not read since (weather.md).
    const bool cForced = pSky->pOverrideWeather || (Sky::s_pSetWeather == pWeather && !pRegion);
    return HostSky{.Weather = *cWeather, .Forced = cForced,
                   .Region = pRegion ? ToSession(pRegion->formID).value_or(GameId{}) : GameId{}};
}

std::optional<GameId> HostEngine::RegionWeather(const GameId& acRegion) const noexcept
{
    auto* pRegion = Cast<TESRegion>(TESForm::GetById(ToGame(acRegion)));
    const Sky* pSky = Sky::Get();
    if (!pRegion || !pSky)
        return std::nullopt;
    // Set on each change of the shown weather (26231); none yet since the load: as that change would.
    if (!pRegion->pCurrentWeather && pSky->GetWeather())
        pRegion->SetCurrentWeather(pSky->GetWeather());
    return pRegion->pCurrentWeather ? ToSession(pRegion->pCurrentWeather->formID) : std::nullopt;
}

std::optional<DetectionRules::EyeReading> HostEngine::ReadEye(uint32_t aSessionId) const noexcept
{
    auto* pCopy = Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(aSessionId)));
    if (!pCopy || !pCopy->currentProcess || !pCopy->GetNiNode() || !ExtensionOf(*pCopy)->IsCopy())
        return std::nullopt;
    return StealthEye::Read(*pCopy);
}

std::vector<HostGlobal> HostEngine::ReadGlobals() const noexcept
{
    std::vector<HostGlobal> globals;
    const auto* pData = ModManager::Get();
    if (!pData)
        return globals;
    globals.reserve(pData->globals.length);
    for (const TESGlobal* pGlobal : pData->globals)
    {
        // A system quest's is each player's own (docs/design/system-quests.md).
        if (!pGlobal || pGlobal->IsConstant() || SystemQuests::IsGlobal(pGlobal->formID))
            continue;
        if (const auto cId = ToSession(pGlobal->formID))
            globals.push_back({*cId, pGlobal->f, TimeData::IsCalendarGlobal(pGlobal->formID)});
    }
    return globals;
}

std::vector<HostGlobal> HostEngine::TakeGlobalChanges() const noexcept
{
    std::vector<HostGlobal> globals;
    for (const uint32_t cId : GlobalEvents::Take())
        if (const auto* pGlobal = Cast<TESGlobal>(TESForm::GetById(cId)); pGlobal && !pGlobal->IsConstant() && !SystemQuests::IsGlobal(cId))
            if (const auto cSessionId = ToSession(cId))
                globals.push_back({*cSessionId, pGlobal->f, TimeData::IsCalendarGlobal(cId)});
    return globals;
}

std::vector<QuestState> HostEngine::ReadQuests() const noexcept
{
    std::vector<QuestState> quests;
    const auto* pData = ModManager::Get();
    if (!pData)
        return quests;
    quests.reserve(pData->quests.length);
    for (TESQuest* pQuest : pData->quests)
    {
        // A system quest's instance is each player's own.
        if (const auto cId = pQuest && !SystemQuests::Is(pQuest->formID) ? ToSession(pQuest->formID) : std::nullopt)
            quests.push_back(ReadQuest(*pQuest, *cId, m_created, m_pendingActorAliases));
    }
    return quests;
}

std::vector<QuestState> HostEngine::TakeQuestChanges() const noexcept
{
    std::erase_if(m_pendingActorAliases, [](uint32_t aRef) {
        if (Utils::GetSessionIdByFormId(aRef))
        {
            QuestEvents::Changes().Reference(aRef);
            return true;
        }
        return TESForm::GetById(aRef) == nullptr;
    });
    std::vector<QuestState> quests;
    for (const uint32_t cId : QuestEvents::Changes().Take())
        if (auto* pQuest = !SystemQuests::Is(cId) ? Cast<TESQuest>(TESForm::GetById(cId)) : nullptr)
            if (const auto cSessionId = ToSession(cId))
                quests.push_back(ReadQuest(*pQuest, *cSessionId, m_created, m_pendingActorAliases));
    return quests;
}

void HostEngine::SetHour(float aHours) noexcept
{
    BridgeTrail::Record("SetHour", 0);
    TimeData* pTime = TimeData::Get();
    if (!pTime || !pTime->GameHour)
        return;
    TimeCalls::Advance(*pTime, std::fmod(aHours - pTime->GameHour->f + 24.f, 24.f));
}

void HostEngine::RecordActivation(uint32_t aObjectFormId, uint32_t aActivatorFormId, uint8_t aOpenState) noexcept
{
    const auto cObject = ToSessionOrCreated(aObjectFormId);
    const auto cActivator = ToSessionOrCreated(aActivatorFormId);
    if (!cObject || !cActivator)
        return;
    ObjectChange event{ObjectChange::Kind::kActivate, *cObject};
    event.OpenState = aOpenState;
    event.Activator = *cActivator;
    m_events.push_back(std::move(event));
}

void HostEngine::RecordAnimation(uint32_t aObjectFormId, const std::string& acAnimation, const std::string& acEvent, uint32_t aPullerFormId) noexcept
{
    const auto cObject = ToSessionOrCreated(aObjectFormId);
    if (!cObject)
        return;
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aObjectFormId));
    const bool cHas3D = pObject && pObject->GetNiNode();
    if (cHas3D)
        FarAnimations::Hold(*pObject); // its script may wait for the clip, out of this game's sight
    std::pair last{acAnimation, acEvent};
    const auto cNow = std::chrono::steady_clock::now();
    const auto cLast = m_unseenAnimations.find(aObjectFormId);
    const bool cSame = cLast != m_unseenAnimations.end() && cLast->second.Played == last;
    const auto cSince = cSame ? std::chrono::duration_cast<std::chrono::milliseconds>(cNow - cLast->second.At) : std::chrono::milliseconds{};
    if (!TrapRules::SendsAnimation(cHas3D, cSame, cSince))
        return;
    if (cHas3D)
        m_unseenAnimations.erase(aObjectFormId);
    else
        m_unseenAnimations[aObjectFormId] = {std::move(last), cNow};
    ObjectChange event{ObjectChange::Kind::kAnimation, *cObject};
    event.Animation = acAnimation;
    event.Event = acEvent;
    event.Value = aPullerFormId ? Utils::GetSessionIdByFormId(aPullerFormId).value_or(0) : 0;
    m_events.push_back(std::move(event));
}

void HostEngine::RecordItems(uint32_t aObjectFormId, uint32_t aItemFormId) noexcept
{
    // A created container's guest twin has its own ids for its entries: its whole contents.
    if (IsCreatedForm(aObjectFormId))
    {
        if (auto contents = IsShared(aObjectFormId) ? ReadContents(CreatedId(aObjectFormId)) : std::nullopt)
            m_events.push_back(std::move(*contents));
        return;
    }
    if (auto change = ReadContainerItems(aObjectFormId, aItemFormId))
        m_events.push_back(std::move(*change));
}

std::optional<ObjectChange> HostEngine::ReadContents(const GameId& acObject) const noexcept
{
    const uint32_t cFormId = acObject.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acObject.BaseId : 0;
    auto* pObject = cFormId && IsShared(cFormId) ? Cast<TESObjectREFR>(TESForm::GetById(cFormId)) : nullptr;
    if (!pObject || pObject->IsDeleted() || pObject->formType != FormType::Reference || !pObject->GetContainer())
        return std::nullopt;
    pObject->InitInventoryIfRequired();
    return ReadContainerContents(*pObject);
}

void HostEngine::Activate(const GameId& acObject, uint32_t aNpcId, uint32_t aActivatorId) noexcept
{
    const uint32_t cObjectId = aNpcId ? Utils::GetFormIdBySessionId(aNpcId) : ToGame(acObject);
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    auto* pActor = Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(aActivatorId)));
    auto* pNpc = aNpcId ? Cast<Actor>(pObject) : nullptr;
    if (!pObject || !pActor || (aNpcId && (!pNpc || ExtensionOf(*pNpc)->IsCopy())))
    {
        spdlog::warn("HostEngine: a guest's activation of {:X} by {:X} not run: not here", cObjectId, aActivatorId);
        return;
    }
    // A load door takes a copy through it (TESObjectDOOR::Activate 17922 moves an NPC): its player's game does.
    if (pObject->baseForm && pObject->baseForm->formType == FormType::Door && pObject->extraData.Contains(ExtraDataType::Teleport))
    {
        spdlog::info("Load door {:X} not replayed: its player's own game takes it through", cObjectId);
        return;
    }
    BridgeTrail::Record("HostEngine::Activate", cObjectId, pActor->formID);
    // A lever furniture moves only for this game's player (TESFurniture::Activate 17420): its pull, picked first.
    const std::string cPull = pObject->PickActivatorFurnitureEvent(*pActor, false);
    WorldCalls::Activate(*pObject, pActor, 0, nullptr, 1, 0);
    if (cPull.empty())
        return;
    BSFixedString event(cPull.c_str());
    pObject->SendAnimationEvent(&event);
    event.Release();
    RecordAnimation(cObjectId, {}, cPull, pActor->formID);
    spdlog::info("HostEngine: {:X} pulled by {:X}'s copy: '{}'", cObjectId, pActor->formID, cPull);
}

void HostEngine::Summon(const CopyActor& acCaster, const SummonRequest& acSummon) noexcept
{
    const GameId& acSpell = acSummon.SpellId;
    auto* pCopy = Cast<Actor>(TESForm::GetById(acCaster.FormId()));
    auto* pSpell = Cast<MagicItem>(TESForm::GetById(ToGame(acSpell)));
    EffectItem* pEffect = pSpell ? pSpell->GetEffect(ToGame(acSummon.EffectId)) : nullptr;
    if (!pCopy || !ExtensionOf(*pCopy)->IsOtherPlayer() || !pEffect || !pEffect->IsSummonEffect())
    {
        spdlog::warn("HostEngine: a guest's summon {:X} on {:X} not made: no such copy or summon effect", acSpell.LogFormat(), acCaster.FormId());
        return;
    }
    // As an owner applies a request (MagicTarget::AddTarget, past our hook): Update 34992 makes it, commanded by the copy.
    MagicTarget::AddTargetData data{};
    data.pCaster = pCopy;
    data.pSpell = pSpell;
    data.pEffectItem = pEffect;
    data.fMagnitude = acSummon.Magnitude;
    data.fUnkFloat1 = 1.0f;
    data.eCastingSource = MagicSystem::CastingSource::CASTING_SOURCE_COUNT;
    data.ExplosionLocation.x = acSummon.Location[0];
    data.ExplosionLocation.y = acSummon.Location[1];
    data.ExplosionLocation.z = acSummon.Location[2];
    data.bDualCast = acSummon.DualCast;
    spdlog::info("HostEngine: a guest's summon {:X} made by its copy {:X}", pSpell->formID, pCopy->formID);
    MagicCalls::AddTarget(pCopy->magicTarget, data, false, false);
}

void HostEngine::TouchTrap(const Payloads::TrapContact& acContact) noexcept
{
    const uint32_t cTrap = acContact.Trap.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acContact.Trap.BaseId : ToGame(acContact.Trap);
    auto* pTrap = Cast<TESObjectREFR>(TESForm::GetById(cTrap));
    auto* pCopy = Cast<Actor>(TESForm::GetById(Utils::GetFormIdBySessionId(acContact.TargetId)));
    if (pTrap && pCopy && ExtensionOf(*pCopy) && ExtensionOf(*pCopy)->IsCopy())
        Traps::RaiseContact(*pTrap, *pCopy, acContact);
}

void HostEngine::SetLock(const GameId& acObject, bool aLocked, uint8_t aLockLevel) noexcept
{
    // Goes out from the funnel, as any of the host's lock changes.
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(ToGame(acObject)));
    if (pObject && WorldCalls::SetLockState(*pObject, aLocked, aLockLevel))
        spdlog::info("HostEngine: took a guest's lock {:X} {} at {}", acObject.LogFormat(), aLocked ? "locked" : "unlocked", aLockLevel);
    else
        spdlog::warn("HostEngine: a guest's lock {:X}: no such object here", acObject.LogFormat());
}

void HostEngine::RaiseStoryEvent(const StoryEvent& acEvent) noexcept
{
    const uint32_t cFormId = Utils::GetFormIdBySessionId(acEvent.Character);
    auto* pCharacter = cFormId ? Cast<Actor>(TESForm::GetById(cFormId)) : nullptr;
    if (!pCharacter)
    {
        spdlog::warn("HostEngine: a guest's story event for character {:X}: no such character here", acEvent.Character);
        return;
    }
    const std::string cType = StoryEventRules::TypeName(acEvent.Type);
    if (const uint32_t cId = StoryEvents::Raise(acEvent, *pCharacter))
        spdlog::info("HostEngine: story event {} ({}) raised for {:X}", cId, cType, pCharacter->formID);
    else
        spdlog::warn("HostEngine: a guest's story event {}: no such type here, or its members do not fit it", cType);
}

void HostEngine::SetItems(const ObjectChange& acItems) noexcept
{
    const uint32_t cObjectId = ToGame(acItems.Object);
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cObjectId));
    if (pObject && ApplyContainerItems(*pObject, acItems))
    {
        spdlog::info("HostEngine: took a guest's items {:X} holds {} of {:X} ({} with extra data)", acItems.Object.LogFormat(), acItems.Value,
                     acItems.Item.LogFormat(), acItems.Stacks.size());
        RecordItems(cObjectId, ItemForm(acItems.Item));
    }
    else
        spdlog::warn("HostEngine: a guest's items {:X} holds {} of {:X}: no such container or item here", acItems.Object.LogFormat(),
                     acItems.Value, acItems.Item.LogFormat());
}

std::optional<ObjectChange> HostEngine::ReadObjectState(const GameId& acObject, ObjectChange::Kind aKind) const noexcept
{
    const auto* pObject = SharedReference(acObject);
    return pObject ? ReferenceStates::ReadRow(*pObject, acObject, aKind) : std::nullopt;
}

void HostEngine::SetObjectState(const ObjectChange& acState) noexcept
{
    // Goes out from the funnel, as any of the host's changes (a destructible's damage records its game-only extra).
    auto* pObject = SharedReference(acState.Object);
    if (pObject && ReferenceStates::Apply(*pObject, acState))
        spdlog::info("HostEngine: took a guest's {}", WorldStateLog::Describe(acState));
    else
        spdlog::warn("HostEngine: a guest's {}: no such object here", WorldStateLog::Describe(acState));
}

std::optional<GameId> HostEngine::CreateItem(const Inventory::Entry& acItem, const ObjectChange::Placement& acPlacement) noexcept
{
    if (!IsPlacementLoaded(acPlacement))
        return std::nullopt;
    const TESObjectREFR* pMade = MakeLooseItem(acItem.BaseId, &acItem, acPlacement);
    if (!pMade)
        return GameId{};
    // Made past our watch of the engine's creations: it goes out with them.
    OnCreated(pMade->formID);
    return CreatedId(pMade->formID);
}

std::optional<Inventory::Entry> HostEngine::TakeItem(const GameId& acObject) noexcept
{
    // Not IsShared: a drop made for a guest this frame goes out with the next update, and may be asked for first.
    const uint32_t cFormId = acObject.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acObject.BaseId : 0;
    auto* pObject = cFormId ? Cast<TESObjectREFR>(TESForm::GetById(cFormId)) : nullptr;
    if (!pObject || pObject->IsDeleted() || pObject->IsDisabled())
        return std::nullopt;
    auto item = ReadLooseItem(*pObject);
    if (!item)
        return std::nullopt;
    // Gone as ReferenceStates' deletion does it; TakeDeletedCreated sends the deletion.
    pObject->DisableImpl();
    pObject->SetDelete(true);
    return item;
}

bool HostEngine::TakeQuestObject(const GameId& acObject) noexcept
{
    const uint32_t cFormId = acObject.ModId == ObjectChange::kCreatedModId ? 0xFF000000 | acObject.BaseId : 0;
    auto* pObject = cFormId ? Cast<TESObjectREFR>(TESForm::GetById(cFormId)) : nullptr;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    ExtraDataList* pExtra = pObject ? pObject->GetExtraDataList() : nullptr;
    if (!pPlayer || !pExtra || pObject->IsDeleted() || pObject->IsDisabled() || !ItemCalls::HeldForParty(*pExtra))
        return false;
    Hooks::GrantedPickup(*pPlayer, *pObject, 1);
    return true;
}

std::vector<ObjectChange> HostEngine::TakeObjectChanges() noexcept
{
    auto [created, changed, removed] = s_log.Take();
    std::vector<ObjectChange> changes;
    TakeDeletedCreated(changes);
    // Created next: the changes after refer to them.
    for (const uint32_t cFormId : created)
    {
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
        if (auto create = pObject ? ReadCreate(*pObject) : std::nullopt)
        {
            // An id still out: its old reference was deleted and the id used again since the last update.
            if (m_created.count(cFormId))
                changes.push_back(ReferenceStates::Deleted(create->Object));
            m_created[cFormId] = pObject->baseForm->formID;
            QuestEvents::Changes().Reference(cFormId);
            m_bodies.Forget(cFormId); // an id used before: the old one's rest is not this one's
            changes.push_back(std::move(*create));
        }
    }
    // Then the states, each as it is now.
    for (const auto& [cFormId, cFlags] : changed)
    {
        PlacedByGame::Clear(cFormId); // read below, where the game put it
        if (const auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(cFormId)))
        {
            if (const auto cId = ToSession(cFormId))
            {
                if (cFlags & FormChangeRows::cCellOwnership)
                    changes.push_back(OwnerRow(*cId, pCell->GetOwner()));
                if (cFlags & FormChangeRows::cCellFlags)
                    changes.push_back(CellFlagsRow(*cId, *pCell));
            }
            continue;
        }
        const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
        const auto cId = pObject && IsShared(cFormId) ? ToSessionOrCreated(cFormId) : std::nullopt;
        if (!cId)
            continue;
        if (pObject->formType == FormType::Character)
        {
            changes.push_back(OwnerRow(*cId, pObject->GetOwner()));
            continue;
        }
        const GameId& id = *cId;
        // A physics move goes out once it rests (m_bodies), its flight as body frames (HostPhysics). A graph's live changes
        // are the animations scripts play (relayed as events); its state goes with a cell's.
        if (cFlags & TESObjectREFR::CHANGE_REFR_MOVE)
        {
            m_placed.emplace_back(id, glm::vec3(pObject->position.x, pObject->position.y, pObject->position.z));
        }
        constexpr uint32_t cNotLive = TESObjectREFR::CHANGE_REFR_HAVOK_MOVE | TESObjectREFR::CHANGE_REFR_ANIMATION;
        ReferenceStates::Read(*pObject, id, cFlags & ~cNotLive, changes);
    }
    for (const uint32_t cFormId : m_bodies.TakeRested())
        if (const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId)))
            if (const auto cId = IsShared(cFormId) ? ToSessionOrCreated(cFormId) : std::nullopt)
                ReferenceStates::Read(*pObject, *cId, TESObjectREFR::CHANGE_REFR_MOVE, changes);
    // Records that lost rows: the guests drop theirs too.
    for (const uint32_t cFormId : removed)
        if (const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId)); pObject && pObject->formType == FormType::Reference)
            if (const auto cId = IsShared(cFormId) ? ToSessionOrCreated(cFormId) : std::nullopt)
                changes.push_back(ReadRecord(*pObject, *cId));
    // Events last: an object a script enabled and then animated is enabled for the animation.
    changes.insert(changes.end(), std::make_move_iterator(m_events.begin()), std::make_move_iterator(m_events.end()));
    m_events.clear();
    return changes;
}

bool HostEngine::IsShared(uint32_t aFormId) const noexcept
{
    return aFormId < 0xFF000000 || m_created.count(aFormId);
}

void HostEngine::TakeDeletedCreated(std::vector<ObjectChange>& aChanges) noexcept
{
    for (auto it = m_created.begin(); it != m_created.end();)
    {
        const auto [cFormId, cBaseId] = *it;
        const auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
        if (pRef && !pRef->IsDeleted() && pRef->baseForm && pRef->baseForm->formID == cBaseId)
        {
            ++it;
            continue;
        }
        aChanges.push_back(ReferenceStates::Deleted(CreatedId(cFormId)));
        m_bodies.Forget(cFormId);
        QuestEvents::Changes().Reference(it->first);
        it = m_created.erase(it);
    }
}

std::optional<std::vector<ObjectChange>> HostEngine::ReadCellState(const GameId& acCell,
                                                                             const std::vector<ChangedReference>& acChanged) const noexcept
{
    auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(ToGame(acCell)));
    if (!pCell || !pCell->IsFullyLoaded())
        return std::nullopt;
    std::unordered_map<uint32_t, uint32_t> guestRows;
    for (const auto& cRef : acChanged)
        if (const uint32_t cFormId = ToGame(cRef.Id))
            guestRows[cFormId] |= cRef.Flags;
    std::vector<ObjectChange> changes;
    // The cell's own flags, always: a guest's that differ go back to the host's (its owner's door unlocked or not).
    if (const auto cId = ToSession(pCell->formID))
        changes.push_back(CellFlagsRow(*cId, *pCell));
    const auto cReferences = pCell->GetReferences();
    // The host's created ones there first, so the guest makes its own, with their rows.
    for (TESObjectREFR* pRef : cReferences)
    {
        if (!pRef->IsTemporary() || !IsShared(pRef->formID))
            continue;
        if (auto create = ReadCreate(*pRef))
        {
            const GameId cId = create->Object;
            changes.push_back(std::move(*create));
            ReferenceStates::Read(*pRef, cId, ReferenceStates::RecordedRows(*pRef), changes, true);
        }
    }
    // Then the rows this game or the guest changed, and the host's record of them.
    for (const TESObjectREFR* pRef : cReferences)
    {
        const auto cGuest = guestRows.find(pRef->formID);
        const bool cGuestChanged = cGuest != guestRows.end() && pRef->formType == FormType::Reference;
        const uint32_t cRows = ReferenceStates::ChangedRows(*pRef) | ReferenceStates::LinkedLockRows(*pRef) |
                               (cGuestChanged ? cGuest->second & ReferenceStates::RowFlags() : 0);
        const auto cId = cRows ? ToSessionOrCreated(pRef->formID) : std::nullopt;
        if (!cId)
            continue;
        ReferenceStates::Read(*pRef, *cId, cRows, changes, true);
        changes.push_back(ReadRecord(*pRef, *cId));
    }
    // An actor's owner (the party's horse): its other states are its owner's game's.
    for (const TESObjectREFR* pRef : cReferences)
        if (ActorRows(*pRef))
            if (const auto cId = ToSession(pRef->formID))
                changes.push_back(OwnerRow(*cId, pRef->GetOwner()));
    // Containers last: the host's roll of their leveled entries, then all they hold.
    for (TESObjectREFR* pRef : cReferences)
    {
        if (pRef->formType != FormType::Reference || pRef->IsTemporary() || !pRef->GetContainer())
            continue;
        pRef->InitInventoryIfRequired();
        if (auto contents = ReadContainerContents(*pRef))
            changes.push_back(std::move(*contents));
    }
    return changes;
}

void HostEngine::AdvanceTime(float aHours) noexcept
{
    // The host may already be loading after following the guest. Run calendar work outside its VM update job.
    MainLoopTasks::Queue([aHours] {
        if (auto* pTime = TimeData::Get())
            TimeCalls::Advance(*pTime, aHours);
    });
}

std::optional<std::vector<Followers::State>> HostEngine::ReadFollowers() const noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(0x750BA));
    if (!pQuest)
        return std::nullopt;
    std::vector<Followers::State> followers;
    for (const uint32_t alias : {0u, 1u})
        if (const auto* pActor = Cast<Actor>(pQuest->GetAliasedRef(alias)))
        {
            Followers::State state;
            state.Reference = pActor->formID;
            state.Session = Utils::GetSessionIdByFormId(pActor->formID).value_or(0);
            state.At.Position = {pActor->position.x, pActor->position.y, pActor->position.z};
            const auto* pCell = pActor->GetParentCellEx();
            state.At.Cell = pCell ? pCell->formID : 0;
            state.At.World = pCell && pCell->worldspace ? pCell->worldspace->formID : 0;
            state.Waiting = pActor->GetActorValue(95) != 0.f;
            state.Dead = pActor->IsDead();
            followers.push_back(state);
        }
    return followers;
}

std::vector<Followers::Order> HostEngine::TakeFollowerOrders() const noexcept { return FollowerTargets::TakeOrders(); }
void HostEngine::SetFollowerTargets(const std::vector<Followers::Target>& acTargets) const noexcept { FollowerTargets::Set(acTargets); }

std::vector<std::pair<GameId, glm::vec3>> HostEngine::TakePlaced() noexcept
{
    return std::exchange(m_placed, {});
}

bool HostEngine::RunFor(const CopyActor& acGuest, const LocalCall& acCall, std::function<void(LocalValue)> aOnReturn) noexcept
{
    if (!GlobalCall::IsAllowedRoutedCall(acCall))
    {
        spdlog::warn("HostEngine: refused non-engine native {}.{} from guest {:X}", acCall.Class, acCall.Function, acGuest.FormId());
        return false;
    }
    const GuestScripts::ScopedCause cCause(acGuest.FormId()); // the call runs for that guest (rule 2)
    return GlobalCall::QueueCall(acCall, std::move(aOnReturn));
}

void HostEngine::RunConsoleOnTarget(uint32_t aTargetActorId, const GameId& acTargetObject, const std::string& acLine) noexcept
{
    uint32_t targetFormId = 0;
    if (aTargetActorId)
    {
        targetFormId = Utils::GetFormIdBySessionId(aTargetActorId);
        if (!targetFormId)
            return;
    }
    else if (acTargetObject != GameId{})
    {
        targetFormId = acTargetObject.ModId == ObjectChange::kCreatedModId
                           ? World::Get().ctx().at<CreatedIds>().ToGame(acTargetObject)
                           : ToGame(acTargetObject);
        if (!targetFormId)
            return;
    }
    ConsoleHook::QueueHostCommand(acLine, targetFormId);
}
