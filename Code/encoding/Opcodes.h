#pragma once

#include <array>

// Every message, in opcode order: the opcodes are the wire's, so a new message goes at the end of its list. Each
// entry makes the opcode k<Name> and the message factories' entry (RequestMessageFactory.h, NotifyMessageFactory.h).
#define COOP_REQUESTS(X)               \
    X(SetTimeCommandRequest)           \
    X(TimeScaleRequest)                \
    X(WaitRequest)                     \
    X(PartyTravelRequest)              \
    X(StoryEventRequest)               \
    X(BugReportRequest)                \
    X(SaveHeldRequest)                 \
    X(DevCommandRequest)               \
    X(WeatherRegionRequest)            \
    X(RequestTake)                     \
    X(RequestGrab)                     \
    X(RequestRelease)                  \
    X(RequestPose)                     \
    X(RequestAmount)                   \
    X(RequestActorReport)              \
    X(RequestRetireActor)              \
    X(RequestActorSample)              \
    X(RequestMotionEdit)               \
    X(RequestGraphPoint)               \
    X(RequestGraphRun)                 \
    X(RequestGraphRefresh)             \
    X(RequestEntry)                    \
    X(RequestHorseReport)              \
    X(RequestRide)                     \
    X(RequestBoardingResult)           \
    X(RequestRideEnd)                  \
    X(RequestPair)                     \
    X(RequestPairStep)                 \
    X(RequestBlow)                     \
    X(RequestGraphEnd)                 \
    X(RequestCharacterSheet)           \
    X(RequestChatLine)                 \
    X(RequestDifficulty)               \
    X(RequestHolder)                   \
    X(RequestStrike)                   \
    X(RequestFight)                    \
    X(RequestDialogueVote)             \
    X(RequestPlayerFall)               \
    X(RequestBodyEdit)                 \
    X(RequestBodySample)               \
    X(RequestBodyRest)                 \
    X(RequestObjectUse)                \
    X(RequestTrapTouch)                \
    X(RequestHandCast)                 \
    X(RequestSpellFlight)              \
    X(RequestSpellLanding)             \
    X(RequestAuraState)                \
    X(RequestEffectBurst)              \
    X(RequestScriptAction)             \
    X(RequestOffence)                  \
    X(RequestFollowerPress)            \
    X(RequestExposure)                 \
    X(RequestSpellWeather)             \
    X(RequestReportSight)              \
    X(RequestMapChange)                \
    X(RequestScreenAnswer)             \
    X(RequestHealUse)                  \
    X(RequestSkillPractice)            \
    X(RequestAttributes)               \
    X(RequestAliasEdit)                \
    X(RequestActorFactions)            \
    X(RequestBeastPoints)              \
    X(RequestWorldCommand)             \
    X(RequestNpcMove)                  \
    X(RequestNpcRefresh)               \
    X(RequestScriptPlace)              \
    X(RequestScriptFields)             \
    X(RequestStatResult)               \
    X(RequestScriptGrab)

#define COOP_NOTIFICATIONS(X)          \
    X(NotifyTimeSettings)              \
    X(NotifyWeatherChange)             \
    X(NotifyTimeScale)                 \
    X(NotifyPartyTravel)               \
    X(NotifyGlobals)                   \
    X(NotifyQuests)                    \
    X(NotifySaveChunk)                 \
    X(NotifyWaitState)                 \
    X(NotifyBugReport)                 \
    X(NotifyDevCommand)                \
    X(NotifyStealthEye)                \
    X(NotifyLeash)                     \
    X(NotifyLooseItem)                 \
    X(NotifyTaken)                     \
    X(NotifyUnavailable)               \
    X(NotifyQuantity)                  \
    X(NotifyAmount)                    \
    X(NotifyPose)                      \
    X(NotifyAliasMoved)                \
    X(NotifyActorRecord)               \
    X(NotifyRetireActor)               \
    X(NotifyPlayerLife)                \
    X(NotifyActorSample)               \
    X(NotifyMotionState)               \
    X(NotifyGraphPoint)                \
    X(NotifyGraphRun)                  \
    X(NotifyGraphGap)                  \
    X(NotifyGraphRefresh)              \
    X(NotifyEntry)                     \
    X(NotifyReload)                    \
    X(NotifyHorse)                     \
    X(NotifySeatOffer)                 \
    X(NotifyRideRefused)               \
    X(NotifyPair)                      \
    X(NotifyPairDeath)                 \
    X(NotifyGraphEnd)                  \
    X(NotifyChatLine)                  \
    X(NotifyPartyMember)               \
    X(NotifyDifficulty)                \
    X(NotifyHolderContents)            \
    X(NotifyStrike)                    \
    X(NotifyFight)                     \
    X(NotifyKillCredit)                \
    X(NotifyConversation)              \
    X(NotifyNpcSpeech)                 \
    X(NotifyPlayerFall)                \
    X(NotifyRecovery)                  \
    X(NotifyBodyTrack)                 \
    X(NotifyBodySample)                \
    X(NotifyBodySetting)               \
    X(NotifyBodyRefused)               \
    X(NotifyObjectState)               \
    X(NotifyObjectClip)                \
    X(NotifyHarvest)                   \
    X(NotifyTrapBlow)                  \
    X(NotifyShop)                      \
    X(NotifyBarter)                    \
    X(NotifyScriptMenu)                \
    X(NotifyHandCast)                  \
    X(NotifySpellFlight)               \
    X(NotifySpellLanding)              \
    X(NotifyAuraState)                 \
    X(NotifyEffectBurst)               \
    X(NotifyPartyCrime)                \
    X(NotifyBountyLine)                \
    X(NotifyLockCaught)                \
    X(NotifyServedTime)                \
    X(NotifyFollower)                  \
    X(NotifyStoryReward)               \
    X(NotifyCheckSight)                \
    X(NotifyMapChange)                 \
    X(NotifyScreenChange)              \
    X(NotifyScreenQuestion)            \
    X(NotifyScreenAnswer)              \
    X(NotifyWorldVisual)               \
    X(NotifyHealUse)                   \
    X(NotifyAttributes)                \
    X(NotifyAliasEdit)                 \
    X(NotifyDress)                     \
    X(NotifyActorFactions)             \
    X(NotifyHolderBinding)             \
    X(NotifyBodyCall)                  \
    X(NotifyScriptPlaced)              \
    X(NotifySheetRequest)              \
    X(NotifyPlayerStat)                \
    X(NotifyGiftMenu)                  \
    X(NotifyHolderOpened)              \
    X(NotifyHolderRoll)                \
    X(NotifyPlacedRoll)                \
    X(NotifyScriptBlast)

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
