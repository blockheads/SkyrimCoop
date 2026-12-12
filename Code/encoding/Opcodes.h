#pragma once

#include <array>

// Every message, in opcode order: the opcodes are the wire's, so a new message goes at the end of its list. Each
// entry makes the opcode k<Name> and the message factories' entry (RequestMessageFactory.h, NotifyMessageFactory.h).
#define COOP_REQUESTS(X)            \
    X(AuthenticationRequest)        \
    X(AnnounceCharacterRequest)       \
    X(ReferencesMoveRequest)        \
    X(ActorValueChangesRequest)     \
    X(ActorMaxValueChangesRequest)  \
    X(HealthChangeBroadcastRequest) \
    X(ActivateRequest)              \
    X(LockChangeRequest)            \
    X(DeathStateChangeRequest)      \
    X(InventoryChangesRequest)      \
    X(InterruptCastRequest)         \
    X(AddTargetRequest)             \
    X(RemoveSpellRequest)           \
    X(ProjectileLaunchRequest)      \
    X(RespawnRequest)               \
    X(SendChatMessageRequest)       \
    X(DialogueRequest)              \
    X(SubtitleRequest)              \
    X(PlayerLevelRequest)           \
    X(SetWaypointRequest)           \
    X(RemoveWaypointRequest)        \
    X(SetTimeCommandRequest)        \
    X(RemoveCharacterRequest)       \
    X(EnterCellRequest)             \
    X(ActiveEffectsRequest)         \
    X(TimeScaleRequest)             \
    X(DialogueStartRequest)         \
    X(DialogueOpenedRequest)        \
    X(DialogueOptionsRequest)       \
    X(DialoguePickRequest)          \
    X(DialogueCloseRequest)         \
    X(DialogueJoinRequest)          \
    X(ContainerChangeRequest)       \
    X(CellStateRequest)             \
    X(DialogueStartFailedRequest)   \
    X(RoutedCallRequest)            \
    X(CallEndedRequest)             \
    X(PlayerNativeResultRequest)    \
    X(EffectFlashRequest)           \
    X(DismountRequest)              \
    X(PlayerRecordRequest)          \
    X(WaitRequest)                  \
    X(WaitWorldRequest)             \
    X(PlayerDeathRequest)           \
    X(CrimeRequest)                 \
    X(DropItemRequest)              \
    X(PickUpRequest)                \
    X(TravelTimeRequest)            \
    X(PartyTravelRequest)            \
    X(MeleeStaggerRequest)           \
    X(ContainerTransferRequest)     \
    X(StoryEventRequest)            \
    X(SystemQuestsRequest)          \
    X(RecipesRequest)              \
    X(BugReportRequest)            \
    X(DialogueHighlightRequest)    \
    X(DialogueSkipRequest) \
    X(PartySummonRequest)          \
    X(GraphOpsRequest)             \
    X(GraphSyncRequest)            \
    X(GraphSyncPointRequest)        \
    X(SaveHeldRequest)              \
    X(DevCommandRequest)            \
    X(BoardRequest)                 \
    X(UnboardRequest)               \
    X(RecordRequest)                \
    X(RecordAskRequest) \
    X(SummonRequest)                \
    X(BodyStatesRequest)            \
    X(WeatherRegionRequest)        \
    X(TrapContactRequest)          \
    X(TrapHitRequest)              \
    X(ObjectStateRequest)          \
    X(ConsoleCommandRequest) \
    X(ActorKillRequest) \
    X(MountRequest) \
    X(LockRequest) \
    X(LockEndRequest) \
    X(RequestTake) \
    X(RequestGrab) \
    X(RequestRelease) \
    X(RequestPose) \
    X(RequestAlias) \
    X(RequestTrade) \
    X(RequestAmount) \
    X(RequestActorReport) \
    X(RequestRetireActor) \
    X(RequestActorSample) \
    X(RequestMotionEdit) \
    X(RequestHandoff) \
    X(RequestGraphPoint) \
    X(RequestGraphRun) \
    X(RequestGraphRefresh) \
    X(RequestEntry) \
    X(RequestHorseReport) \
    X(RequestRide) \
    X(RequestBoardingResult) \
    X(RequestRideEnd) \
    X(RequestPair) \
    X(RequestPairStep) \
    X(RequestBlow) \
    X(RequestBodyDrag) \
    X(RequestGraphEnd) \
    X(RequestCharacterSheet) \
    X(RequestChatLine) \
    X(RequestDifficulty) \
    X(RequestHolder) \
    X(RequestStrike) \
    X(RequestFight) \
    X(RequestDialogueVote) \
    X(RequestPlayerFall) \
    X(RequestBodyEdit) \
    X(RequestBodySample) \
    X(RequestBodyRest) \
    X(RequestObjectUse) \
    X(RequestTrapTouch) \
    X(RequestHandCast) \
    X(RequestSpellFlight) \
    X(RequestSpellLanding) \
    X(RequestAuraState) \
    X(RequestEffectBurst) \
    X(RequestScriptAction) \
    X(RequestOffence) \
    X(RequestFollowerPress) \
    X(RequestExposure) \
    X(RequestSpellWeather) \
    X(RequestReportSight) \
    X(RequestMapChange) \
    X(RequestScreenAnswer) \
    X(RequestHealUse) \
    X(RequestSkillPractice) \
    X(RequestAttributes) \
    X(RequestAliasEdit) \
    X(RequestActorFactions) \
    X(RequestBeastPoints) \
    X(RequestWorldCommand) \
    X(RequestNpcMove) \
    X(RequestNpcRefresh) \
    X(RequestScriptPlace) \
    X(RequestScriptFields)

#define COOP_NOTIFICATIONS(X)      \
    X(AuthenticationResponse)      \
    X(NotifyReferencesMove)        \
    X(NotifyTimeSettings)          \
    X(NotifyCharacterSpawn)        \
    X(NotifyRemoveCharacter)       \
    X(NotifyActorValueChanges)     \
    X(NotifyActorMaxValueChanges)  \
    X(NotifyHealthChangeBroadcast) \
    X(NotifyDeathStateChange)      \
    X(NotifyInventoryChanges)      \
    X(NotifyInterruptCast)         \
    X(NotifyAddTarget)             \
    X(NotifyRemoveSpell)           \
    X(NotifyProjectileLaunch)      \
    X(NotifyMount)                 \
    X(NotifyRespawn)               \
    X(NotifyChatMessageBroadcast)  \
    X(NotifyDialogue)              \
    X(NotifySubtitle)              \
    X(NotifyPlayerLeft)            \
    X(NotifyPlayerJoined)          \
    X(NotifyPlayerLevel)           \
    X(NotifySettingsChange)        \
    X(NotifyWeatherChange)         \
    X(NotifySetWaypoint)           \
    X(NotifyRemoveWaypoint)        \
    X(NotifyActiveEffects)         \
    X(NotifyTimeScale)             \
    X(NotifyPartyTravel)           \
    X(NotifyDialogueStart)         \
    X(NotifyDialogueOpen)          \
    X(NotifyDialogueList)          \
    X(NotifyDialoguePicked)        \
    X(NotifyDialogueClosed)        \
    X(NotifyGlobals)               \
    X(NotifyQuests)                \
    X(NotifyObjectChanges)         \
    X(NotifyDialogueRefused)       \
    X(NotifyRoutedCall)            \
    X(NotifyCallEnded)             \
    X(NotifyPlayerNativeResult)    \
    X(NotifyEffectFlash)           \
    X(NotifyDismount)              \
    X(NotifySaveChunk)             \
    X(NotifyPlayerPerished)        \
    X(NotifyWaitState)             \
    X(NotifyWaitWorld)             \
    X(NotifyPartyDeath)            \
    X(NotifyPlayerRespawn)         \
    X(NotifyPartyReload)           \
    X(NotifyCrimeState)            \
    X(NotifyLockCrime)             \
    X(NotifyCrimeConfiscation)     \
    X(NotifyItemDropped)           \
    X(NotifyPickUp)                \
    X(NotifyPartyGold)             \
    X(NotifyMeleeStagger)           \
    X(NotifySystemQuests)           \
    X(NotifyRecipes)               \
    X(NotifyBugReport)             \
    X(NotifyDialogueHighlight)     \
    X(NotifyPartyItem)             \
    X(NotifyPartyItems)            \
    X(NotifyDialogueSkip) \
    X(NotifyPlayerName)            \
    X(NotifyActorName)             \
    X(NotifyPartySummon)           \
    X(NotifyGraphOps)              \
    X(NotifyGraphSync)             \
    X(NotifyGraphSyncPoint) \
    X(NotifyDialogueFace)          \
    X(NotifyDevCommand) \
    X(NotifyMountRefused)          \
    X(NotifyBoard)                 \
    X(NotifyUnboard)               \
    X(NotifyRecord)                \
    X(NotifyRecordAsk) \
    X(NotifyStealthEye) \
    X(NotifyLeash)                 \
    X(NotifyBodyStates) \
    X(NotifyTrapHit) \
    X(NotifySaveWaiting) \
    X(NotifyCharacterChoices)      \
    X(NotifyItemGift) \
    X(NotifyActorKill) \
    X(NotifyLock) \
    X(NotifyLockRefused) \
    X(NotifyLooseItem) \
    X(NotifyTaken) \
    X(NotifyUnavailable) \
    X(NotifyQuantity) \
    X(NotifyAmount) \
    X(NotifyPose) \
    X(NotifyAlias) \
    X(NotifyAliasMoved) \
    X(NotifyStock) \
    X(NotifyActorRecord) \
    X(NotifyRetireActor) \
    X(NotifyPlayerLife) \
    X(NotifyActorSample) \
    X(NotifyMotionState) \
    X(NotifyGraphPoint) \
    X(NotifyGraphRun) \
    X(NotifyGraphGap) \
    X(NotifyGraphRefresh) \
    X(NotifyEntry) \
    X(NotifyReload) \
    X(NotifyHorse) \
    X(NotifySeatOffer) \
    X(NotifyRideRefused) \
    X(NotifyPair) \
    X(NotifyPairDeath) \
    X(NotifyGraphEnd) \
    X(NotifyChatLine) \
    X(NotifyPartyMember) \
    X(NotifyDifficulty) \
    X(NotifyHolderContents) \
    X(NotifyStrike) \
    X(NotifyFight) \
    X(NotifyKillCredit) \
    X(NotifyConversation) \
    X(NotifyNpcSpeech) \
    X(NotifyPlayerFall) \
    X(NotifyRecovery) \
    X(NotifyBodyTrack) \
    X(NotifyBodySample) \
    X(NotifyBodySetting) \
    X(NotifyBodyRefused) \
    X(NotifyObjectState) \
    X(NotifyObjectClip) \
    X(NotifyHarvest) \
    X(NotifyTrapBlow) \
    X(NotifyShop) \
    X(NotifyBarter) \
    X(NotifyScriptMenu) \
    X(NotifyHandCast) \
    X(NotifySpellFlight) \
    X(NotifySpellLanding) \
    X(NotifyAuraState) \
    X(NotifyEffectBurst) \
    X(NotifyPartyCrime) \
    X(NotifyBountyLine) \
    X(NotifyLockCaught) \
    X(NotifyServedTime) \
    X(NotifyFollower) \
    X(NotifyStoryReward) \
    X(NotifyCheckSight) \
    X(NotifyMapChange) \
    X(NotifyScreenChange) \
    X(NotifyScreenQuestion) \
    X(NotifyScreenAnswer) \
    X(NotifyWorldVisual) \
    X(NotifyHealUse) \
    X(NotifyAttributes) \
    X(NotifyAliasEdit) \
    X(NotifyDress) \
    X(NotifyActorFactions) \
    X(NotifyHolderBinding) \
    X(NotifyBodyCall) \
    X(NotifyScriptPlaced)

#define COOP_OPCODE(aName) k##aName,

enum RequestOpcode : unsigned char
{
    COOP_REQUESTS(COOP_OPCODE)
    kRequestOpcodeMax
};

enum NotifyOpcode : unsigned char
{
    COOP_NOTIFICATIONS(COOP_OPCODE)
    kNotifyOpcodeMax
};

#undef COOP_OPCODE

#define COOP_OPCODE_NAME(aName) #aName,

// A message's name by its opcode, "?" past the list (bug reports' message trail).
inline const char* RequestName(unsigned aOpcode) noexcept
{
    static constexpr std::array<const char*, kRequestOpcodeMax> s_names{COOP_REQUESTS(COOP_OPCODE_NAME)};
    return aOpcode < kRequestOpcodeMax ? s_names[aOpcode] : "?";
}

inline const char* NotifyName(unsigned aOpcode) noexcept
{
    static constexpr std::array<const char*, kNotifyOpcodeMax> s_names{COOP_NOTIFICATIONS(COOP_OPCODE_NAME)};
    return aOpcode < kNotifyOpcodeMax ? s_names[aOpcode] : "?";
}

#undef COOP_OPCODE_NAME
