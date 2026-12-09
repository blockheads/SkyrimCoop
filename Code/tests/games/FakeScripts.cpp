#include <core/CreatedIds.h>
#include <core/FormIds.h>
#include <core/MenuEvent.h>
#include <movement/CheckedPlacement.h>
#include <core/PlayerDeathEvent.h>
#include "FakeEngine.h"
#include "FakeDialogue.h"
#include <core/PlayerTravelQueuedEvent.h>
#include <scripts/StoryEvents.h>

#include <items/ContainerChangeEvent.h>
#include <core/DifficultyChangeEvent.h>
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
#include <EngineNames.h>
#include <travel/RemoveWaypointEvent.h>
#include <travel/SetWaypointEvent.h>
#include <time/TimeScaleEvent.h>
#include <core/GridCells.h>
#include <scripts/PartyNatives.h>
#include <scripts/PlayerNatives.h>
#include <scripts/SystemQuests.h>
#include <scripts/SystemQuestLearnedEvent.h>
#include <core/ScriptValues.h>
#include <array>
#include <ranges>
#include <cstdio>
#include <items/Overrides.h>
#include <join/GameLoadedEvent.h>
#include <core/MenuEvent.h>
#include <core/PlayerFormChangeEvent.h>
#include <join/SaveService.h>
#include <Wire/Buffer.h>
#include <core/World.h>
#include <core/FormIds.h>

using namespace PartyRules;


namespace
{
bool Argument(const LocalCall& acCall, size_t aIndex)
{
    const auto* pValue = aIndex < acCall.Arguments.size() ? std::get_if<bool>(&acCall.Arguments[aIndex]) : nullptr;
    return pValue && *pValue;
}

// ControlMap's jumping (UserEvent kJumping): Skyrim takes it with movement.
constexpr uint32_t kJumping = 1 << 10;

// The ControlMap flags a controls native's arguments take, as Skyrim's (measured 2026-10-23, docs/design/testing.md);
// camera switch, activate and the journal take none.
uint32_t FlagsOf(const LocalCall& acCall)
{
    return (Argument(acCall, 0) ? kMovement | kJumping : 0) | (Argument(acCall, 1) ? kFighting : 0) |
           (Argument(acCall, 3) ? kLooking : 0) | (Argument(acCall, 4) ? kSneaking : 0) |
           (Argument(acCall, 5) ? kMainFour : 0);
}

LocalCall ControlsCall(const char* acpFunction, std::array<bool, 8> aFlags)
{
    LocalCall call{.Class = "Game", .Function = acpFunction};
    for (const bool cFlag : aFlags)
        call.Arguments.emplace_back(cFlag);
    call.Arguments.emplace_back(int32_t{0});
    return call;
}
} // namespace

LocalCall DisablePlayerControls(bool aMovement, bool aFighting, bool aCamSwitch, bool aLooking, bool aSneaking,
                                bool aMenu, bool aActivate)
{
    return ControlsCall("DisablePlayerControls",
                        {aMovement, aFighting, aCamSwitch, aLooking, aSneaking, aMenu, aActivate, false});
}

LocalCall EnablePlayerControls(bool aMovement, bool aFighting, bool aCamSwitch, bool aLooking, bool aSneaking,
                               bool aMenu, bool aActivate)
{
    return ControlsCall("EnablePlayerControls",
                        {aMovement, aFighting, aCamSwitch, aLooking, aSneaking, aMenu, aActivate, true});
}

namespace
{
// What a native's code reaches, as NativeReach reads it from the engine's code (the fake has none: by name). Matched
// in any case; an empty function is any of its class's.
Reach FakeReachOf(const LocalCall& acCall)
{
    struct Row
    {
        std::string_view Class;
        std::string_view Function;
        Reach Is;
    };
    static constexpr Reach cReward{Call::kProgress, {.AnyScript = true}};
    static constexpr Reach cStory{Call::kProgress, {}};
    static constexpr Reach cStoryOnCopy{Call::kProgress, {.OnCopy = true}};
    static constexpr Row cRows[] = {
        {"Game", "TeachWord", cReward},          {"Game", "UnlockWord", cReward},     {"Game", "IncrementSkill", cReward},
        {"Game", "IncrementSkillBy", cReward},   {"Game", "AddPerkPoints", cReward},  {"Actor", "AddPerk", cReward},
        {"Actor", "RemovePerk", cReward},        {"Actor", "ModActorValue", cReward}, {"Actor", "ForceActorValue", cReward},
        {"Game", "AdvanceSkill", cStory},        {"Actor", "AddSpell", cStoryOnCopy}, {"Actor", "RemoveSpell", cStoryOnCopy},
        {"Actor", "AddToFaction", cStoryOnCopy}, {"Actor", "SetFactionRank", cStoryOnCopy},
        {"Actor", "RemoveFromFaction", cStoryOnCopy}, {"Actor", "SetRace", cStory},
        {"VisualEffect", "", {Call::kShow}},     {"EffectShader", "", {Call::kShow}}, {"Actor", "PlaySubGraphAnimation", {Call::kShow}},
        {"Game", "ShakeCamera", {Call::kScreen}},
        {"ImageSpaceModifier", "Apply", {Call::kScreen}}, {"ImageSpaceModifier", "Remove", {Call::kScreen}},
        {"Debug", "Notification", {Call::kScreen}},  {"Debug", "MessageBox", {.Kind = Call::kScreen, .Modal = true}},
        {"Message", "Show", {.Kind = Call::kScreen, .Modal = true}},
        {"JZCL_TCCHelperFunctions", "FillBookListSKSE", {Call::kScreen}}, // third-party SKSE native reaching a sink
        {"Actor", "EquipItem", {Call::kItem}},     {"Actor", "UnequipItem", {Call::kItem}},
        {"Actor", "ShowBarterMenu", {Call::kPlayerMenu}},
        {"Actor", "OpenInventory", {.Kind = Call::kPlayerMenu, .Force = uint8_t{0}}}, // ContainerMenu::OpenMenu 51140
        {"ObjectReference", "GetDistance", {Call::kQuestion}}, {"Actor", "HasLOS", {Call::kQuestion}},
        {"Game", "DisablePlayerControls", {Call::kControls}}, {"Game", "EnablePlayerControls", {Call::kControls}},
        {"GlobalVariable", "SetValue", {Call::kWorld}},
        {"ObjectReference", "PlaceAtMe", {Call::kCreate}}, // CreateReferenceAtLocation 13723
        {"ObjectReference", "PlaceActorAtMe", {Call::kCreate}}, // 56204, through 13723
        {"ObjectReference", "Disable", {.Kind = Call::kWorld, .OnCreated = true}}, // DisableImpl 56491
        {"ObjectReference", "MoveTo", {.Kind = Call::kBody, .Move = true}}, {"Actor", "PlayIdle", {Call::kBody}},
        {"Game", "SetPlayerAIDriven", {Call::kBody}},
        {"Debug", "SendAnimationEvent", {.Kind = Call::kBody, .Argument = 0}}, // its argument's graph holder (38048)
    };
    for (const Row& cRow : cRows)
        if (SameName(acCall.Class, cRow.Class) && (cRow.Function.empty() || SameName(acCall.Function, cRow.Function)))
            return cRow.Is;
    return {};
}
} // namespace

// PartyNatives::Scope around the native (PartyRules::RouteOf), the native's own effect here, and the party call after.
void FakeEngine::RunScript(const LocalCall& acCall, uint32_t aCause, bool aStory, bool aBody, bool aTimer, bool aStartup)
{
    const Reach cReach = FakeReachOf(acCall);
    const auto* cpSelf = std::get_if<LocalForm>(&acCall.Self);
    std::vector<uint32_t> arguments;
    arguments.reserve(acCall.Arguments.size());
    for (const LocalValue& cArgument : acCall.Arguments)
        arguments.push_back(std::holds_alternative<LocalForm>(cArgument) ? std::get<LocalForm>(cArgument).FormId : 0);
    // A global's player is this game's; a call on an argument, that argument (PartyNatives::Scope::FactsOf).
    const uint32_t cSelf = SubjectOf(cReach, cpSelf ? std::optional(cpSelf->FormId) : std::nullopt, arguments);
    const auto cIsGuestCharacter = [this](uint32_t aActor) {
        const auto cIt = Actors.find(aActor);
        return !IsGuest && cIt != Actors.end() && cIt->second.Copy && cIt->second.Player;
    };
    // The stack's player: this game's, or in a guest's stack its character (GetPlayer's swap, PlayerInFrame).
    const uint32_t cStackPlayer = cIsGuestCharacter(aCause) ? aCause : kPlayer;
    const auto cIsPlayer = [&](const LocalValue& acValue) {
        const auto* cpForm = std::get_if<LocalForm>(&acValue);
        return cpForm && (cpForm->FormId == kPlayer || cpForm->FormId == cStackPlayer);
    };
    const bool cGuestQuestion = cIsGuestCharacter(aCause) && cReach.Kind == Call::kQuestion && cIsGuestCharacter(cSelf);
    const bool cHudMessage =
        SameName(acCall.Class, "Message") && SameName(acCall.Function, "Show") && cpSelf && HudMessages.contains(cpSelf->FormId);
    const CallFacts cFacts{.Reach = cReach,
                           .ReadsPlayer = cGuestQuestion && SameName(acCall.Function, "HasLOS"), // its camera (40520)
                           .Target = cSelf == kPlayer ? Target::kThisPlayer : cIsGuestCharacter(cSelf) ? Target::kGuestCharacter : Target::kNone,
                           .TargetId = cSelf,
                           .Cause = aCause,
                           .Story = aStory,
                           .Timer = aTimer,
                           .Body = aBody,
                           .GuestCause = cIsGuestCharacter(aCause),
                           .Hosting = !IsGuest,
                           .Guest = IsGuest,
                           .PlayerInCall = cIsPlayer(acCall.Self) || std::ranges::any_of(acCall.Arguments, cIsPlayer),
                           .InSystemQuest = m_inSystemQuest,
                           .SystemObject = cpSelf && (SystemQuestList.Contains(cpSelf->FormId) || SystemQuestList.IsGlobal(cpSelf->FormId)),
                           .CreatedObject = cpSelf && IsCreatedForm(cpSelf->FormId) && World::Get().ctx().at<CreatedIds>().ToSession(cpSelf->FormId).has_value(),
                           .EngineNative = !SameName(acCall.Class, "JZCL_TCCHelperFunctions"),
                           .Modal = cReach.Modal && !cHudMessage,
                           .Startup = aStartup};
    const Routing cRouting = InSession ? RouteOf(cFacts) : Routing{};
    if (cReach.Kind == Call::kQuestion && cRouting.To == Destination::kCauseGame)
    {
        // The guest's game answers it; the stack waits (PlayerNatives' Wait).
        LastAnswer.reset();
        Waiting.insert(LastWaiting = m_nextStack++);
        World::Get().GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kOwner, .GuestFormId = aCause, .ReplyId = LastWaiting, .Call = acCall});
        return;
    }
    if (cReach.Kind == Call::kQuestion)
    {
        LastAnswer = Answer(acCall, cRouting.Ask, aCause);
        LastReturn = *LastAnswer;
        return;
    }
    uint32_t asked = 0;
    m_openedBox = 0;
    if (cRouting.Original)
        asked = Perform(acCall, cReach.Kind, cSelf, aCause);
    // A box waits for its answer (latent): another game's copy for its original's (Scope::Ran).
    if (m_openedBox && IsMirrored(aCause))
        if (const auto cEnded = Copies.Started(PlayerOf(aCause), m_openedBox))
            AnswerBox(m_openedBox, std::get<int32_t>(*cEnded));
    if (InSession && (cReach.Kind == Call::kProgress || m_inSystemQuest))
        World::Get().GetRunner().Trigger(PlayerProgressEvent{});
    if (cRouting.To == Destination::kCauseGame)
        World::Get().GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kOwner, .GuestFormId = aCause, .Call = acCall});
    if (cRouting.To == Destination::kPicker)
        World::Get().GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kPicker, .GuestFormId = aCause, .Call = ForPicker(acCall, cReach)});
    if (cRouting.To == Destination::kHost)
    {
        // A created reference's call waits for the host's answer (PlayerNatives' Wait).
        const uint32_t cReply = cRouting.Reply ? (LastWaiting = m_nextStack++) : 0;
        if (cReply)
            Waiting.insert(cReply);
        World::Get().GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kHost, .ReplyId = cReply, .Call = acCall});
    }
    if (cRouting.To != Destination::kEveryGame)
        return;
    if (cReach.Kind == Call::kControls && ShareOf(Call::kControls, aCause, aStory, asked) != Share::kParty)
        return; // fighting, sneaking or menus only: a restriction
    LocalCall call = acCall;
    if (cRouting.Mark)
        MarkEachPlayer(call, cRouting.MarkFor);
    if (cRouting.ThisPlayer)
        PartyNatives::Run(OnThisPlayer(call), 0);
    if (m_openedBox)
        LatentOriginals.insert(m_openedBox);
    const CallControls cControls = cReach.Kind != Call::kControls ? CallControls::kNone
                                   : acCall.Function == "EnablePlayerControls" ? CallControls::kGivesBack : CallControls::kTakes;
    World::Get().GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kOthers, .ReplyId = m_openedBox, .Call = std::move(call), .Controls = cControls});
}

// ObjectReference.GetDistance; Actor.HasLOS as the engine answers it, a guest's character on the host from its game
// (docs/re/systems/papyrus-guest-scripts.md, "A player's line of sight"). Asked of the party: PlayersToAsk's players.
LocalValue FakeEngine::Answer(const LocalCall& acCall, bool aAsksParty, uint32_t aCause) const
{
    const auto cIdOf = [](const LocalValue& acValue) {
        const auto* cpForm = std::get_if<LocalForm>(&acValue);
        return cpForm ? cpForm->FormId : 0u;
    };
    const auto cIsGuestCharacter = [this](uint32_t aActor) {
        const auto cIt = Actors.find(aActor);
        return !IsGuest && aActor != kPlayer && cIt != Actors.end() && cIt->second.Copy && cIt->second.Player;
    };
    const uint32_t cStackPlayer = cIsGuestCharacter(aCause) ? aCause : kPlayer;
    uint32_t self = cIdOf(acCall.Self);
    uint32_t other = acCall.Arguments.empty() ? 0 : cIdOf(acCall.Arguments[0]);
    const auto cPlace = [this](uint32_t aForm) -> std::optional<std::pair<glm::vec3, std::optional<uint32_t>>> {
        if (const auto cActor = Actors.find(aForm); cActor != Actors.end())
            return std::pair{glm::vec3(cActor->second.Position[0], cActor->second.Position[1], cActor->second.Position[2]),
                             std::optional(cActor->second.Cell)};
        if (const auto cReference = References.find(aForm); cReference != References.end())
            return std::pair{cReference->second.Position, std::optional<uint32_t>{}};
        return std::nullopt;
    };
    const auto cDistance = [&](uint32_t aFrom, uint32_t aTo) -> std::optional<float> {
        const auto cFrom = cPlace(aFrom);
        const auto cTo = cPlace(aTo);
        if (!cFrom || !cTo || (cFrom->second && cTo->second && *cFrom->second != *cTo->second))
            return std::nullopt;
        return glm::distance(cFrom->first, cTo->first);
    };
    const auto cSees = [&](uint32_t aViewer, uint32_t aTarget) {
        if (cIsGuestCharacter(aViewer))
        {
            const auto cReading = Sight.Sees(aViewer, aTarget, GameClock::Now());
            if (cReading.Ask)
                World::Get().GetRunner().Trigger(RoutedCallEvent{
                    .To = CallTo::kOwner,
                    .GuestFormId = aViewer,
                    .ReplyId = cReading.Ask->ReplyId,
                    .Call = {.Class = "Actor", .Function = "HasLOS", .Self = LocalForm{aViewer}, .Arguments = {LocalForm{aTarget}}}});
            return cReading.Sees.value_or(false);
        }
        if (aViewer != kPlayer && !Actors.contains(aTarget))
            return false; // "Non-player actors cannot request LOS to a non-actor"
        return cDistance(aViewer, aTarget).value_or(1e9f) < 1000.f;
    };
    const bool cYesNo = acCall.Function == "HasLOS";
    const auto cAnswerFor = [&](uint32_t aPlayer) -> LocalValue {
        const uint32_t cSelf = self == cStackPlayer ? aPlayer : self;
        const uint32_t cOther = other == cStackPlayer ? aPlayer : other;
        return cYesNo ? LocalValue{cSees(cSelf, cOther)} : LocalValue{cDistance(cSelf, cOther).value_or(1e9f)};
    };
    if (!aAsksParty)
        return cAnswerFor(cStackPlayer);
    const uint32_t cAsker = self == cStackPlayer ? other : self;
    std::vector<Asked> players{{kPlayer, cDistance(kPlayer, cAsker)}};
    std::vector<uint32_t> guests;
    for (const uint32_t cCopy : CopiesOf())
        if (Actors.at(cCopy).Player)
        {
            players.push_back({cCopy, cDistance(cCopy, cAsker)});
            guests.push_back(cCopy);
        }
    LocalValue answer;
    for (const uint32_t cAsked : PlayersToAsk(cYesNo, cYesNo ? std::nullopt : AskedPlayer(players), guests))
        if (answer = cAnswerFor(cAsked); !cYesNo || std::get<bool>(answer))
            break;
    return answer;
}

void FakeEngine::AnswerBox(uint32_t aStack, int32_t aButton)
{
    if (!Boxes.erase(aStack))
        return;
    Answers[aStack] = aButton;
    Copies.Returned(aStack);
    if (LatentOriginals.erase(aStack))
        World::Get().GetRunner().Trigger(CallEndedEvent{aStack, aButton});
}

// The native's own effect on this game: a progression write, what an actor shows, the shake, or the controls (one
// ControlMap::ToggleControls, held for the stack's cutscene). The flags a controls call asked for.
uint32_t FakeEngine::Perform(const LocalCall& acCall, Call aKind, uint32_t aSelf, uint32_t aCause)
{
    switch (aKind)
    {
    case Call::kPlayerMenu:
        // Actor.OpenInventory (54728): ContainerMenu mode 3 only on a player teammate, or forced.
        if (acCall.Function == "OpenInventory")
        {
            const auto cActor = Actors.find(aSelf);
            // None while its UI shows a container menu already.
            if (cActor == Actors.end() || InventoryOpen || (!Argument(acCall, 0) && !cActor->second.Teammate))
                return 0;
            InventoryOpen = aSelf;
            World::Get().GetRunner().Trigger(MenuEvent{"ContainerMenu", true});
            return 0;
        }
        BarterMerchant = aSelf;
        World::Get().GetRunner().Trigger(MenuEvent{"BarterMenu", true});
        return 0;
    case Call::kCreate:
        // PlaceAtMe(base): a reference of base at its self, recorded as the host's creations are (ReadCreate);
        // PlaceActorAtMe(npc): a new actor there, announced by a later update's discovery.
        if (const auto* cpBase = acCall.Arguments.empty() ? nullptr : std::get_if<LocalForm>(&acCall.Arguments[0]))
        {
            if (acCall.Function == "PlaceActorAtMe")
            {
                const auto cAt = Actors.find(aSelf);
                const uint32_t cMade = LoadNpc(cpBase->FormId, cAt != Actors.end() ? cAt->second.Cell : 0,
                                               cAt != Actors.end() ? glm::vec3(cAt->second.Position[0] + 100.f, cAt->second.Position[1], cAt->second.Position[2]) : glm::vec3{});
                Actors.at(cMade).Loaded = MadeActors3D; // its 3D on a worker, later
                LastReturn = LocalForm{cMade};
            }
            else
                LastReturn = LocalForm{ScriptPlaces(aSelf, cpBase->FormId)};
        }
        return 0;
    case Call::kProgress: TakeProgress(acCall, aSelf); return 0;
    case Call::kWorld:
        if (acCall.Function == "SetValue" && !acCall.Arguments.empty())
            SetGlobal(aSelf, std::get<float>(acCall.Arguments[0]));
        if (acCall.Function == "Disable")
            if (const auto it = References.find(aSelf); it != References.end())
            {
                it->second.Disabled = true; // the funnel's row (ReferenceStates' kEnabled)
                Recorded.push_back({.Type = ObjectChange::Kind::kEnabled, .Object = ToSessionOrCreated(aSelf).value_or(GameId{}), .Value = 0});
            }
        return 0;
    case Call::kShow:
    {
        // An effect form's call on the actor it names, or the actor's own sub-graph animation.
        const LocalValue* cpOn = acCall.Class == "Actor" || acCall.Arguments.empty() ? nullptr : &acCall.Arguments[0];
        if (const auto* cpForm = cpOn ? std::get_if<LocalForm>(cpOn) : std::get_if<LocalForm>(&acCall.Self))
            Shows[cpForm->FormId].push_back(acCall.Class + "." + acCall.Function);
        return 0;
    }
    case Call::kScreen:
    {
        if (acCall.Class == "ImageSpaceModifier")
        {
            // The modifier form's Apply puts it on this game's screen, Remove takes it off.
            if (const auto* cpImod = std::get_if<LocalForm>(&acCall.Self))
            {
                if (acCall.Function == "Apply")
                    Imods.insert(cpImod->FormId);
                else
                    Imods.erase(cpImod->FormId);
            }
            return 0;
        }
        if (acCall.Function != "ShakeCamera")
        {
            // A message: the HUD's notification, a message box (its text, or the message form it shows).
            const auto* cpText = acCall.Arguments.empty() ? nullptr : std::get_if<std::string>(&acCall.Arguments[0]);
            const auto* cpForm = std::get_if<LocalForm>(&acCall.Self);
            Messages.push_back(cpText ? *cpText : std::format("{:X}", cpForm ? cpForm->FormId : 0));
            if (acCall.Class == "Message" && acCall.Function == "Show" && (!cpForm || !HudMessages.contains(cpForm->FormId)))
                Boxes[m_openedBox = m_nextStack++] = Messages.back(); // latent: its stack waits for the answer
            return 0;
        }
        // Game.ShakeCamera(source, strength, duration).
        const auto* pSeconds = acCall.Arguments.size() > 2 ? std::get_if<float>(&acCall.Arguments[2]) : nullptr;
        ShakeSeconds = pSeconds ? *pSeconds : 0.f;
        return 0;
    }
    case Call::kControls:
    {
        const bool cEnable = acCall.Function == "EnablePlayerControls";
        uint32_t flags = FlagsOf(acCall);
        const uint32_t cAsked = flags;
        if (InSession)
        {
            const uint32_t cHolder = HolderOf(aCause);
            if (cEnable)
                flags = Holds.GiveBack(cHolder, flags);
            else
                Holds.Take(cHolder, flags);
        }
        Controls = cEnable ? Controls | flags : Controls & ~flags;
        World::Get().GetRunner().Trigger(SpectatorRefreshEvent{});
        return cAsked;
    }
    case Call::kBody:
    {
        const auto* cpForm = acCall.Arguments.empty() ? nullptr : std::get_if<LocalForm>(&acCall.Arguments[0]);
        if (acCall.Function == "MoveTo" && cpForm)
        {
            // To the reference: a marker, or an actor (MoveTo_Impl; the player's queues a travel).
            const auto cMarker = References.find(cpForm->FormId);
            const auto cActor = Actors.find(cpForm->FormId);
            const uint32_t cCell = cMarker != References.end() ? cMarker->second.Cell : cActor != Actors.end() ? cActor->second.Cell : 0;
            const glm::vec3 cAt = cMarker != References.end() ? cMarker->second.Position
                                  : cActor != Actors.end()   ? glm::vec3(cActor->second.Position[0], cActor->second.Position[1], cActor->second.Position[2])
                                                             : glm::vec3{};
            m_mirroredMove = aSelf == kPlayer && IsMirrored(aCause); // GuestScripts' mark (HookMoveRun)
            MoveActorTo(aSelf, cCell, cAt.x, cAt.y, cAt.z);
            m_mirroredMove = false;
        }
        else if (acCall.Function == "PlayIdle" && cpForm)
            Idles[aSelf].push_back(cpForm->FormId);
        else if (acCall.Function == "SendAnimationEvent" && acCall.Arguments.size() > 1 && aSelf)
            GraphEvents[aSelf].push_back(std::get<std::string>(acCall.Arguments[1]));
        else if (acCall.Function == "SetPlayerAIDriven" && !acCall.Arguments.empty())
            AiDriven = std::get<bool>(acCall.Arguments[0]);
        return 0;
    }
    default: return 0;
    }
}


// The stack waiting on another game goes on with acResult (PlayerNatives::Answer's ReturnFromLatent).
namespace PlayerNatives
{
// GuestService's switch: the fake's scripts need none.
void SetGuest(bool) noexcept
{
}

void Answer(uint32_t aReplyId, const LocalValue& acResult) noexcept
{
    if (HostSight::IsSightReply(aReplyId))
    {
        const auto* cpSees = std::get_if<bool>(&acResult);
        FakeEngine::Current().Sight.Answer(aReplyId, cpSees && *cpSees, GameClock::Now());
        return;
    }
    if (FakeEngine::Current().Waiting.erase(aReplyId))
        FakeEngine::Current().ScriptReturns[aReplyId] = acResult;
}

void AnswerAll() noexcept
{
    for (const uint32_t cStack : std::exchange(FakeEngine::Current().Waiting, {}))
        FakeEngine::Current().ScriptReturns[cStack] = std::monostate{};
}
} // namespace PlayerNatives
