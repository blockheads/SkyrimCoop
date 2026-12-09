#include <Bridges/DialogueBridge.h>

#include <AI/AIProcess.h>
#include <Actor.h>
#include <Forms/TESForm.h>
#include <Forms/TESQuest.h>
#include <Forms/TESTopic.h>
#include <Forms/TESTopicInfo.h>
#include <ActorExtension.h>
#include <Misc/MenuTopicManager.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Hooks/CallSite.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/GFxMovie.h>
#include <Interface/IMenu.h>
#include <Interface/MenuCursor.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <Interface/UI.h>
#include <Misc/JudgedFor.h>
#include <Papyrus/GlobalCall.h>
#include <Papyrus/GuestScripts.h>
#include <core/ScriptValues.h>
#include <scripts/PartyRules.h>
#include <PlayerCharacter.h>
#include <dialogue/DialogueMenuPolicy.h>
#include <TESObjectREFR.h>

#include <atomic>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>
#include <ScopedSet.h>
#include <DialogueCalls.h>

namespace
{
// An option in the engine's list (IDialogueBridge::Option is what the service sees of one).
using EngineOption = MenuTopicManager::Dialogue;

constexpr const char* kDialogueMenu = "Dialogue Menu";

// ---- State ----

IDialogueBridge::Filters s_filters;
// Starting a conversation without its menu, and one under way without it (docs/re/systems/dialogue.md).
bool s_startingHidden = false;
bool s_hidden = false;
// The menu closing leaves the conversation on (MenuTopicManager's close sink skipped).
bool s_keepConversation = false;
// The options the open menu shows, when they came from another game (ShowList, the List filter).
std::vector<IDialogueBridge::Option> s_shownElsewhere;
// The rows those options built, as the menu draws them.
std::vector<DialogueMenuPolicy::ShownRow> s_shownRows;
// A show the List filter held (its aNewList, -1: none): the party's list, once here, is shown by it, since only the
// engine's show (52857) takes the menu from its greeting to its list (a refill leaves it greeting; Tab then only skips).
std::atomic<int8_t> s_heldShow{-1};
// What HookShowList did with the engine's last show (Advance's and SkipLine's voice ready follows).
DialogueMenuPolicy::EngineShow s_lastShow = DialogueMenuPolicy::EngineShow::Shown;
// The SWF's TopicClicked or SkipText since the last voice ready: each takes its bAllowProgress (onItemSelect).
bool s_pickedSinceVoiceReady = false;
// A list build's topics (AddTopic's), each with the line every other player's character gets for it (Judged).
struct Judgement
{
    uint32_t Topic{};
    std::map<uint32_t, IDialogueBridge::Option> Lines; // by character
};
thread_local const std::vector<uint32_t>* t_pJudged = nullptr;
thread_local std::vector<Judgement> t_judgements;
// Each character's own list from the last build (GetOptionsFor).
std::mutex s_judgedLock;
std::map<uint32_t, std::vector<IDialogueBridge::Option>> s_judged;

// ---- Helpers ----

GFxMovie* DialogueMovie() noexcept;
std::optional<double> ReadNumber(const GFxMovie& acMovie, const char* acpPath) noexcept;
// The SWF's eMenuState (DialogueMenuPolicy::kTopicListShown...), none without the menu.
std::optional<double> MenuState(const GFxMovie* apMovie) noexcept;
// The SWF's pick lock (DialogueMenu.as bAllowProgress).
DialogueMenuPolicy::PickLock PickLockOf(const GFxMovie* apMovie) noexcept;

uint32_t IdOf(const TESForm* apForm) noexcept
{
    return apForm ? apForm->formID : 0;
}

template <class T> T* FormAs(uint32_t aFormId) noexcept
{
    return Cast<T>(TESForm::GetById(aFormId));
}

uint32_t TopicOf(const EngineOption& acOption) noexcept
{
    return IdOf(acOption.parentTopic);
}

uint32_t InfoOf(const EngineOption& acOption) noexcept
{
    return IdOf(acOption.parentTopicInfo);
}

// The conversation under way: the manager while it has a speaker, else null.
MenuTopicManager* Conversation() noexcept
{
    MenuTopicManager* pManager = MenuTopicManager::Get();
    return pManager && TESObjectREFR::GetByHandle(pManager->speaker) ? pManager : nullptr;
}

bool IsBartering() noexcept
{
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen("BarterMenu");
}

bool IsMenuShown() noexcept
{
    const UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(kDialogueMenu);
}

// The list becomes these options, each built from its topic and line as AddTopic does once its conditions pass
// (the Dialogue constructor 35254), no conditions tested. False: the open menu shows these already.
bool ReplaceOptions(MenuTopicManager& aManager, const std::vector<IDialogueBridge::Option>& acOptions) noexcept
{
    s_shownElsewhere = acOptions;
    std::vector<EngineOption*> options;
    std::vector<DialogueMenuPolicy::ShownRow> rows;
    for (const auto& cOption : acOptions)
    {
        auto* pTopic = FormAs<TESTopic>(cOption.Topic);
        auto* pInfo = FormAs<TESTopicInfo>(cOption.Info);
        if (EngineOption* pBuilt = pTopic && pInfo ? aManager.BuildOption(pTopic, pInfo) : nullptr)
        {
            pBuilt->topicText.Set(cOption.Text.c_str());
            options.push_back(pBuilt);
            rows.push_back({cOption.Topic, cOption.Text, pBuilt->neverSaid});
        }
        else
            spdlog::warn("Dialogue: option {:X} (info {:X}) cannot be shown here", cOption.Topic, cOption.Info);
    }
    const bool cShown = IsMenuShown() && rows == s_shownRows;
    s_shownRows = std::move(rows);
    aManager.SetOptions(options);
    return !cShown;
}

// A conversation without its menu ends where the menu's fill (51515) would end it: a goodbye said, or nothing left to
// say.
void EndWhenDone(MenuTopicManager& aManager) noexcept
{
    if (aManager.forceGoodbye || !DialogueCalls::HasOptions(aManager))
        aManager.shutMenu = true;
}

// ---- Hooks ----

// Actor::SetDialogueWithPlayer (37200, CommonLibSSE-NG vfunc 0x41): starts (aStart) or stops the player's
// conversation with the actor; activating an NPC and force greets come here.
struct SetDialogueWithPlayer : Hooks::Detour<37200>
{
    static bool Hook(Actor* apThis, bool aStart, bool aForceGreet, TESTopicInfo* apTopic)
    {
        if (aStart && s_filters.Start && !s_filters.Start(apThis->formID, aForceGreet))
            return false;
        return Real(apThis, aStart, aForceGreet, apTopic);
    }

    // Skyrim's own start, past this hook: no Start filter (DialogueBridge::Start).
    static bool Plain(Actor* apThis, bool aStart, bool aForceGreet, TESTopicInfo* apTopic)
    {
        return Real(apThis, aStart, aForceGreet, apTopic);
    }
};

// TESTopicInfo::Begin (25616): a line starts (aStage 0) or ends (1), its speaker's: queues its fragment there (the
// topic info event, 53997) and marks it said. A copy's lines are its owner's: its owner's game runs them.
struct BeginTopicInfo : Hooks::Detour<25616>
{
    static uint64_t Hook(TESTopicInfo* apThis, int32_t aStage, uint32_t* apSpeakerHandle, bool aAnySpeaker)
    {
        Actor* pSpeaker = apSpeakerHandle ? Cast<Actor>(TESObjectREFR::GetByHandle(*apSpeakerHandle)) : nullptr;
        if (pSpeaker && ExtensionOf(*pSpeaker)->IsCopy())
            return 0;
        // Its fragment runs for the player the LineFor filter names (GuestScripts, rule 2).
        std::optional<GuestScripts::ScopedCause> cause;
        if (const uint32_t cFor = pSpeaker && s_filters.LineFor ? s_filters.LineFor(pSpeaker->formID) : 0)
            cause.emplace(cFor);
        return Real(apThis, aStage, apSpeakerHandle, aAnySpeaker);
    }
};

// ActorProcess::SetDialogueHeadtrackSlot (39465): the speaker looks at this game's player, at a conversation's start
// (37200) and each line (37541). The LookAt filter names the player it talks to instead.
struct SetDialogueHeadtrack : Hooks::Detour<39465>
{
    static void Hook(AIProcess* apThis, TESObjectREFR* apTarget)
    {
        const MenuTopicManager* cpManager = s_filters.LookAt && apTarget == PlayerCharacter::Get() ? Conversation() : nullptr;
        const Actor* cpSpeaker = cpManager ? Cast<Actor>(TESObjectREFR::GetByHandle(cpManager->speaker)) : nullptr;
        if (cpSpeaker && cpSpeaker->currentProcess == apThis)
            if (auto* pTalker = FormAs<TESObjectREFR>(s_filters.LookAt(cpSpeaker->formID)))
                apTarget = pTalker;
        Real(apThis, apTarget);
    }
};

// Character::ShouldRotateToTrack (38011, from UpdateAI): whether the body turns to the head's target. Talking to this game's
// player it turns only to that player (IsTalkingToPC 37199): the player the LookAt filter names counts as that player.
struct ShouldRotateToTrack : Hooks::Detour<38011>
{
    static bool Hook(Actor* apThis)
    {
        const bool cRotates = Real(apThis);
        HighProcessData* pHigh = apThis->currentProcess ? apThis->currentProcess->highProcess : nullptr;
        const MenuTopicManager* cpManager = !cRotates && pHigh && s_filters.LookAt ? Conversation() : nullptr;
        if (!cpManager)
            return cRotates;
        const TESObjectREFR* cpTarget = apThis->currentProcess->GetHeadTrackTarget();
        if (!DialogueMenuPolicy::AskTurnForTalker(cRotates, pHigh->talkingToPC, TESObjectREFR::GetByHandle(cpManager->speaker) == apThis,
                                                  cpTarget ? cpTarget->formID : 0, s_filters.LookAt(apThis->formID)))
            return cRotates;
        // Asked again as if not talking to this game's player, the one rule that names it.
        pHigh->talkingToPC = false;
        const bool cToTalker = Real(apThis);
        pHigh->talkingToPC = true;
        return cToTalker;
    }
};

// TESNPC::Activate (24715, CommonLibSSE-NG TESBoundObject::Activate): the player talking to an NPC. Talking to its
// last speaker again can do nothing (a copy never leaves its conversation), so joins are decided here.
struct NpcActivate : Hooks::Detour<24715>
{
    static bool Hook(TESForm* apThis, TESObjectREFR* apTarget, TESObjectREFR* apActivator, uint8_t aUnk1, TESForm* apObject,
                     int32_t aCount)
    {
        if (s_filters.Talk && apTarget && apActivator == PlayerCharacter::Get() && s_filters.Talk(apTarget->formID))
            return true;
        return Real(apThis, apTarget, apActivator, aUnk1, apObject, aCount);
    }
};

// Actor::CanTalkToPlayer (37469): asked only by TESNPC::Activate (24715) and TESNPC::GetActivateText (24716).
struct CanTalkToPlayer : Hooks::Detour<37469>
{
    static bool Hook(Actor* apThis)
    {
        const bool cOtherPlayer = s_filters.OtherPlayer && apThis && s_filters.OtherPlayer(apThis->formID);
        return DialogueMenuPolicy::TalksToPlayer(Real(apThis), cOtherPlayer);
    }
};

// DialogueMenu's TopicClicked (51509): the SWF's click on an option, its index in the list; the original selects
// and says it (35269, 35283).
struct TopicClicked : Hooks::Detour<51509>
{
    static void Hook(const FxDelegateArgs* apArgs)
    {
        s_pickedSinceVoiceReady = true;
        const bool cIndexGiven = apArgs && apArgs->menu && apArgs->numArgs == 1 &&
                                 (apArgs->args[0].type & GFxValue::kTypeMask) == GFxValue::kNumber;
        spdlog::info("Dialogue: the menu's click on option {}", cIndexGiven ? static_cast<int64_t>(apArgs->args[0].value.number) : -1);
        if (cIndexGiven && s_filters.Pick && s_filters.Pick(static_cast<uint32_t>(apArgs->args[0].value.number)))
            return;
        Real(apArgs);
    }
};

// DialogueMenu's SkipText (51508): the SWF's press during a line; the original moves this game's conversation on (35290).
struct SkipText : Hooks::Detour<51508>
{
    static void Hook(const FxDelegateArgs* apArgs)
    {
        s_pickedSinceVoiceReady = true;
        if (s_filters.Skip)
            s_filters.Skip();
        Real(apArgs);
    }
};

// Shows the dialogue menu with the speaker's name (52853, from MenuTopicManager::StartDialogue 35282).
struct ShowMenu : Hooks::Detour<52853>
{
    static uint64_t Hook(const char* acpSpeakerName)
    {
        s_shownElsewhere.clear();
        s_shownRows.clear();
        if (s_startingHidden)
            return 0;
        s_hidden = false;
        return Real(acpSpeakerName);
    }

    // Skyrim's own show, past this hook (DialogueBridge::ShowMenu: a hidden conversation shown).
    static uint64_t Plain(const char* acpSpeakerName)
    {
        return Real(acpSpeakerName);
    }
};

// Turns the player to the speaker (40496, PlayerCharacter; called only from 35282).
struct TurnToSpeaker : Hooks::Detour<40496>
{
    static void Hook(PlayerCharacter* apThis)
    {
        if (!s_startingHidden)
            Real(apThis);
    }

    // Skyrim's own turn, past this hook (DialogueBridge::ShowMenu).
    static void Plain(PlayerCharacter* apThis)
    {
        Real(apThis);
    }
};

// The list build (35287): clears the list, then AddTopics the said line's choices, the speaker's exclusive branch, or
// its topics (35276). Each other player's character gets its own list from the same topics (AddTopic below): the menu's
// topics it has a line for, in the menu's order (the engine sorts it), then those only it has.
struct BuildList : Hooks::Detour<35287>
{
    static uint64_t Hook(MenuTopicManager* apThis)
    {
        // What the build takes choices from (picked, else last selected): docs/re/systems/dialogue.md.
        const auto cOption = [](const MenuTopicManager::Dialogue* apOption) {
            return apOption ? std::format("{:X}{}", apOption->parentTopicInfo ? apOption->parentTopicInfo->formID : 0,
                                          apOption->hasChoices && !apOption->notChoices ? " with choices" : "")
                            : std::string("none");
        };
        spdlog::debug("Dialogue: the list build: picked {}, last selected {}", cOption(apThis->selectedResponseNode ? apThis->selectedResponseNode->data : nullptr),
                      cOption(apThis->lastSelectedDialogue));
        const std::vector<uint32_t> cCharacters = s_filters.Judged ? s_filters.Judged() : std::vector<uint32_t>{};
        t_judgements.clear();
        const uint64_t cResult = [&] {
            const ScopedSet<const std::vector<uint32_t>*> cJudged(t_pJudged, cCharacters.empty() ? nullptr : &cCharacters);
            return Real(apThis);
        }();

        std::map<uint32_t, std::vector<IDialogueBridge::Option>> judged;
        const std::vector<EngineOption*> cListed = apThis->Options();
        for (const uint32_t cCharacter : cCharacters)
        {
            auto& list = judged[cCharacter];
            std::vector<bool> used(t_judgements.size());
            const auto cTake = [&](size_t aCall) {
                const auto it = t_judgements[aCall].Lines.find(cCharacter);
                if (used[aCall] || it == t_judgements[aCall].Lines.end())
                    return false;
                used[aCall] = true;
                list.push_back(it->second);
                return true;
            };
            for (const EngineOption* pListed : cListed)
                for (size_t i = 0; i < t_judgements.size(); ++i)
                    if (t_judgements[i].Topic == TopicOf(*pListed) && cTake(i))
                        break;
            for (size_t i = 0; i < t_judgements.size(); ++i)
                cTake(i);
        }
        t_judgements.clear();
        std::scoped_lock lock(s_judgedLock);
        s_judged = std::move(judged);
        return cResult;
    }
};

// MenuTopicManager::AddTopic (35303): the speaker's line for the topic to this game's player (TESTopic 25544, at
// +0x88), as an option in the list. In a build, the topic is judged for each other player's character too.
struct AddTopic : Hooks::Detour<35303>
{
    static EngineOption* Hook(MenuTopicManager* apThis, TESTopic* apTopic, void* apPrevious, bool aFront)
    {
        EngineOption* pResult = Real(apThis, apTopic, apPrevious, aFront);
        TESObjectREFR* pSpeaker = t_pJudged && apTopic ? TESObjectREFR::GetByHandle(apThis->speaker) : nullptr;
        if (!pSpeaker)
            return pResult;
        Judgement& judgement = t_judgements.emplace_back();
        judgement.Topic = apTopic->formID;
        for (const uint32_t cCharacter : *t_pJudged)
        {
            auto* pCharacter = FormAs<TESObjectREFR>(cCharacter);
            TESTopicInfo* pLine = nullptr;
            if (pCharacter)
            {
                const JudgedFor::Scope cJudged(pCharacter);
                pLine = apTopic->LineFor(pSpeaker, pCharacter);
            }
            // Built as AddTopic builds it, for the text the menu would show (its tokens rendered); none without responses.
            if (EngineOption* pBuilt = pLine ? apThis->BuildOption(apTopic, pLine) : nullptr)
            {
                const char* cpText = pBuilt->topicText.AsAscii();
                judgement.Lines[cCharacter] = {apTopic->formID, pLine->formID, IdOf(pBuilt->parentQuest), cpText ? cpText : ""};
                MenuTopicManager::Destroy(pBuilt);
            }
        }
        return pResult;
    }
};

// Asks the menu to show the list (52857), which the engine has just built (35287): after each line, and at the
// start. The menu's fill then ends the conversation when nothing is left to say or a goodbye was said (51515).
struct ShowList : Hooks::Detour<52857>
{
    static void Hook(bool aNewList)
    {
        MenuTopicManager* pManager = MenuTopicManager::Get();
        const auto cList = s_filters.List ? s_filters.List() : std::nullopt;
        s_lastShow = DialogueMenuPolicy::EngineShow::Shown;
        if (cList && IsBartering())
            return;
        // Held: the party's list for the step is not here yet; the menu keeps what it shows, its own list never.
        if (cList && cList->empty())
        {
            if (pManager && !s_shownElsewhere.empty())
                ReplaceOptions(*pManager, s_shownElsewhere);
            spdlog::info("Dialogue: the engine's list (new {}): held for the party's", aNewList);
            s_heldShow = aNewList;
            s_lastShow = DialogueMenuPolicy::EngineShow::Held;
            return;
        }
        if (!cList)
        {
            s_shownElsewhere.clear();
            s_shownRows.clear();
        }
        // The open menu shows these already: filled again, it would take no pick for 750 ms.
        else if (pManager && !ReplaceOptions(*pManager, *cList))
        {
            spdlog::info("Dialogue: the engine's list (new {}): the menu shows the party's already", aNewList);
            s_lastShow = DialogueMenuPolicy::EngineShow::AlreadyShown;
            return;
        }
        spdlog::info("Dialogue: the engine's list (new {}): the menu shows {}", aNewList, cList ? "the party's" : "its own");
        Real(aNewList);
        if (pManager && s_hidden)
            EndWhenDone(*pManager);
    }

    // Skyrim's own show of the list, past this hook: ours as given (DialogueBridge::ShowMenu, ShowList, RefillMenu).
    static void Plain(bool aNewList)
    {
        Real(aNewList);
    }
};

// Voice ready (52858): queues the SWF's NotifyVoiceReady, which takes no pick for 750 ms (StartProgressTimer).
using TVoiceReady = void();
struct VoiceReady : Hooks::Detour<52858>
{
    static void Hook()
    {
        s_pickedSinceVoiceReady = false;
        Real();
    }
};

// Advance (35285) and SkipLine (35290) call voice ready right after their show (52857): dropped when that show showed
// nothing new and the SWF's lock needs none. Each site keeps the target it had (another plugin's hook, perhaps).
constexpr std::array<std::pair<int, ptrdiff_t>, 2> kVoiceReadyAfterShow{{{35285, 0x342}, {35290, 0x168}}};
template <size_t I> TVoiceReady* s_realAfterShow = nullptr;

template <size_t I> void VoiceReadyAfterShow()
{
    const auto cLock = PickLockOf(DialogueMovie());
    if (s_lastShow != DialogueMenuPolicy::EngineShow::Shown)
        spdlog::info("Dialogue: the engine's voice ready after a list it did not show, the SWF's lock {}: {}",
                     static_cast<int>(cLock), DialogueMenuPolicy::PassesVoiceReady(s_lastShow, cLock) ? "sent" : "dropped");
    if (DialogueMenuPolicy::PassesVoiceReady(s_lastShow, cLock))
        s_realAfterShow<I>();
}

template <size_t I> void SwapVoiceReadyAfterShow(uintptr_t aVoiceReady)
{
    const VersionDbPtr<uint8_t> function(kVoiceReadyAfterShow[I].first);
    uint8_t* pCall = function.Get() + kVoiceReadyAfterShow[I].second;
    if (Hooks::CallTarget(pCall) == aVoiceReady)
        Hooks::SwapCall(pCall, s_realAfterShow<I>, &VoiceReadyAfterShow<I>);
    else
        spdlog::error("Dialogue: {}'s voice-ready call missing; its voice ready always reaches the menu", kVoiceReadyAfterShow[I].first);
}

// An open menu fills its SWF from the list again (51515), sliding it in as a line's choices (52857), and takes a pick
// 750 ms after its voice-ready call (52858), as after a line.
void RefillMenu(bool aChoices) noexcept
{
    if (!IsMenuShown())
        return;
    spdlog::info("Dialogue: the menu refills with the party's list (no pick for 750 ms)");
    ::ShowList::Plain(aChoices);
    ::VoiceReady::Hook();
}

// MenuTopicManager's menu close sink (35272): the dialogue menu closing ends the conversation (shutMenu).
struct MenuOpenClose : Hooks::Detour<35272>
{
    static uint32_t Hook(MenuTopicManager* apThis, const MenuOpenCloseEvent* apEvent, void* apSource)
    {
        const char* cpMenu = apEvent ? apEvent->menuName.AsAscii() : nullptr;
        const bool cDialogueClosing = cpMenu && !apEvent->opening && std::strcmp(cpMenu, kDialogueMenu) == 0;
        if (s_keepConversation && cDialogueClosing)
        {
            spdlog::debug("Dialogue: the menu closes, the conversation stays on");
            s_hidden = true;
            apThis->closeInProgress = false;
            return 0;
        }
        return Real(apThis, apEvent, apSource);
    }
};

Hooks::Initializer s_dialogueHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetDialogueWithPlayer>();
        Hooks::Install<BeginTopicInfo>();
        Hooks::Install<SetDialogueHeadtrack>();
        Hooks::Install<ShouldRotateToTrack>();
        Hooks::Install<NpcActivate>();
        Hooks::Install<CanTalkToPlayer>();
        Hooks::Install<TopicClicked>();
        Hooks::Install<SkipText>();
        Hooks::Install<ShowMenu>();
        Hooks::Install<TurnToSpeaker>();
        Hooks::Install<ShowList>();
        // The sites first: their call still goes to 52858's entry, which the hook then takes.
        const uintptr_t cVoiceReady = reinterpret_cast<uintptr_t>(VersionDbPtr<uint8_t>(52858).Get());
        SwapVoiceReadyAfterShow<0>(cVoiceReady);
        SwapVoiceReadyAfterShow<1>(cVoiceReady);
        Hooks::Install<VoiceReady>();
        Hooks::Install<BuildList>();
        Hooks::Install<AddTopic>();
        Hooks::Install<MenuOpenClose>();
    });

// The dialogue menu's SWF while it is open (docs/re/systems/dialogue.md, "The highlight").
GFxMovie* DialogueMovie() noexcept
{
    UI* pUI = UI::Get();
    const IMenu* pMenu = pUI && pUI->GetMenuOpen(kDialogueMenu) ? pUI->FindMenuByName(kDialogueMenu) : nullptr;
    return pMenu ? pMenu->uiMovie : nullptr;
}

std::optional<double> ReadNumber(const GFxMovie& acMovie, const char* acpPath) noexcept
{
    GFxValue value{};
    if (!acMovie.GetVariable(&value, acpPath) || (value.type & GFxValue::kTypeMask) != GFxValue::kNumber)
        return std::nullopt;
    return value.value.number;
}

std::optional<double> MenuState(const GFxMovie* apMovie) noexcept
{
    return apMovie ? ReadNumber(*apMovie, "_root.DialogueMenu_mc.eMenuState") : std::nullopt;
}

// No timer id (iAllowProgressTimerID, setInterval's): the SWF never had a voice ready.
DialogueMenuPolicy::PickLock PickLockOf(const GFxMovie* apMovie) noexcept
{
    GFxValue value{};
    const bool cAllowProgress = apMovie && apMovie->GetVariable(&value, "_root.DialogueMenu_mc.bAllowProgress") &&
                                (value.type & GFxValue::kTypeMask) == GFxValue::kBoolean && value.value.boolean;
    const bool cArmed = apMovie && ReadNumber(*apMovie, "_root.DialogueMenu_mc.iAllowProgressTimerID").has_value();
    return DialogueMenuPolicy::PickLockOf(cAllowProgress, cArmed, s_pickedSinceVoiceReady);
}

GFxValue Number(double aValue) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aValue;
    return value;
}

GFxValue Boolean(bool aValue) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kBoolean;
    value.value.boolean = aValue;
    return value;
}

// The list's rows ignore a rollover while it animates (BSScrollingList.as, bListAnimating): held as RolloverHold says.
DialogueMenuPolicy::RolloverHold s_rolloverHold;

std::optional<std::pair<float, float>> CursorAt() noexcept
{
    const MenuCursor* pCursor = MenuCursor::Get();
    return pCursor ? std::optional(std::pair{pCursor->cursorPosX, pCursor->cursorPosY}) : std::nullopt;
}
} // namespace

DialogueBridge::DialogueBridge() noexcept = default;

DialogueBridge::~DialogueBridge()
{
    SetFilters({});
}

void DialogueBridge::SetFilters(Filters aFilters) noexcept
{
    s_filters = std::move(aFilters);
}

// ---- Reading the conversation ----

uint32_t DialogueBridge::GetSpeaker() const noexcept
{
    const MenuTopicManager* pManager = Conversation();
    return pManager ? IdOf(TESObjectREFR::GetByHandle(pManager->speaker)) : 0;
}

bool DialogueBridge::IsMenuOpen() const noexcept
{
    return IsMenuShown();
}

std::vector<IDialogueBridge::Option> DialogueBridge::GetOptions() const noexcept
{
    std::vector<Option> options;
    MenuTopicManager* pManager = MenuTopicManager::Get();
    if (!pManager)
        return options;
    for (const EngineOption* pListed : pManager->Options())
    {
        const char* cpText = pListed->topicText.AsAscii();
        options.push_back({TopicOf(*pListed), InfoOf(*pListed), IdOf(pListed->parentQuest), cpText ? cpText : ""});
    }
    return options;
}

std::optional<std::vector<IDialogueBridge::Option>> DialogueBridge::GetOptionsFor(uint32_t aCharacterFormId) const noexcept
{
    std::scoped_lock lock(s_judgedLock);
    const auto it = s_judged.find(aCharacterFormId);
    return it != s_judged.end() ? std::optional(it->second) : std::nullopt;
}

bool DialogueBridge::IsChoices() const noexcept
{
    const MenuTopicManager* pManager = Conversation();
    return pManager && pManager->rootTopicInfo;
}

bool DialogueBridge::IsSayingGoodbye() const noexcept
{
    const MenuTopicManager* pManager = Conversation();
    return pManager && pManager->forceGoodbye;
}

bool DialogueBridge::IsContinued() const noexcept
{
    // As Advance (35285) asks once the said option's responses are done.
    const MenuTopicManager* pManager = Conversation();
    const EngineOption* pSaid = pManager ? pManager->lastSelectedDialogue : nullptr;
    return pSaid && pSaid->parentTopicInfo && (pSaid->parentTopicInfo->flags & TESTopicInfo::kInvisibleContinue);
}

// ---- Starting and ending it ----

uint32_t DialogueBridge::GetGreeting() const noexcept
{
    const auto* manager = Conversation();
    return manager ? IdOf(manager->currentTopicInfo) : 0;
}

bool DialogueBridge::Start(uint32_t aActorFormId, bool aShowMenu, uint32_t aGreeting) noexcept
{
    // Nobody talks while fighting or dead, as talking to them does; a start from code would run all the same.
    Actor* pActor = FormAs<Actor>(aActorFormId);
    if (!pActor || pActor->IsDead() || pActor->IsInCombat())
        return false;
    s_startingHidden = !aShowMenu;
    // Arrest greetings depend on alarm AI that copies do not run (37200).
    // An explicit host-selected INFO takes the native force-greet path without reselecting it.
    const bool cStarted = ::SetDialogueWithPlayer::Plain(pActor, true, aGreeting != 0, FormAs<TESTopicInfo>(aGreeting));
    s_startingHidden = false;
    s_hidden = cStarted && !aShowMenu;
    return cStarted;
}

bool DialogueBridge::ShowMenu() noexcept
{
    const MenuTopicManager* pManager = Conversation();
    if (!pManager || IsMenuShown())
        return false;
    s_hidden = false;
    // The name StartDialogue gives the menu.
    TESObjectREFR* pSpeaker = TESObjectREFR::GetByHandle(pManager->speaker);
    ::ShowMenu::Plain(pSpeaker ? pSpeaker->GetDisplayFullName() : "");
    ::ShowList::Plain(true);
    ::TurnToSpeaker::Plain(PlayerCharacter::Get());
    return true;
}

void DialogueBridge::CloseMenu() noexcept
{
    // A kHide whose data is set plays the SWF's fade-out first (DialogueMenu::ProcessMessage 51506), whose CloseMenu
    // callback (51511) gives the HUD its subtitles back.
    UIMessageQueue* pQueue = UIMessageQueue::Get();
    BSUIMessageData* pData = pQueue && IsMenuShown() ? UIMessageQueue::CreateData() : nullptr;
    if (!pData)
        return;
    pData->data.b = true;
    pQueue->AddMessage(kDialogueMenu, UIMessage::kHide, pData);
}

void DialogueBridge::SetMenuCloseEnds(bool aEnds) noexcept
{
    s_keepConversation = !aEnds;
}

bool DialogueBridge::RunMenuCall(const ScriptCall& acCall) noexcept
{
    const auto cCall = Utils::ToLocalCall(acCall);
    if (!cCall || !GlobalCall::IsAllowedRoutedCall(*cCall))
        return false;
    // Here only: the host's rule already sent it to this game.
    const GuestScripts::ScopedCause cHere(PartyRules::kPickerMenuCause);
    return GlobalCall::QueueCall(*cCall);
}

void DialogueBridge::End() noexcept
{
    if (MenuTopicManager* pManager = MenuTopicManager::Get())
        pManager->shutMenu = true;
}

void DialogueBridge::FaceTalker() noexcept
{
    const MenuTopicManager* cpManager = Conversation();
    const Actor* pSpeaker = cpManager ? Cast<Actor>(TESObjectREFR::GetByHandle(cpManager->speaker)) : nullptr;
    if (pSpeaker && pSpeaker->currentProcess)
        ::SetDialogueHeadtrack::Hook(pSpeaker->currentProcess, PlayerCharacter::Get());
}

bool DialogueBridge::ClearOrphaned() noexcept
{
    MenuTopicManager* pManager = MenuTopicManager::Get();
    if (!pManager || !pManager->menuOpen)
        return false;
    // Gone, or marked deleted: the engine frees a placed actor's process and keeps its handle (37563, dialogue.md).
    if (TESObjectREFR* pSpeaker = TESObjectREFR::GetByHandle(pManager->speaker))
        if (const Actor* cpActor = Cast<Actor>(pSpeaker); !cpActor || cpActor->currentProcess)
            return false;
    pManager->Clear();
    return true;
}

std::optional<IDialogueBridge::VoiceSource> DialogueBridge::GetVoiceSource(uint32_t aInfo) const noexcept
{
    const auto* pInfo = Cast<TESTopicInfo>(TESForm::GetById(aInfo));
    if (!pInfo)
        return std::nullopt;
    const TESTopicInfo* pOwner = pInfo->dataInfo ? pInfo->dataInfo : pInfo;
    const TESFile* pFile = pOwner->GetDefiningFile();
    return VoiceSource{pOwner->formID, pFile ? pFile->fileName : ""};
}

void DialogueBridge::Clear() noexcept
{
    MenuTopicManager* pManager = MenuTopicManager::Get();
    if (!pManager || (!pManager->menuOpen && !TESObjectREFR::GetByHandle(pManager->speaker)))
        return;
    pManager->Clear();
    CloseMenu();
}

// ---- The list and picks ----

bool DialogueBridge::ShowList(const std::vector<Option>& acOptions, bool aChoices, bool aResuming) noexcept
{
    // A refresh raises dialogue above the trader's menu and takes its input.
    if (IsBartering())
        return false;
    MenuTopicManager* pManager = Conversation();
    if (!pManager)
        return false;
    const bool cReplaced = ReplaceOptions(*pManager, acOptions);
    const bool cListShown = MenuState(DialogueMovie()) == DialogueMenuPolicy::kTopicListShown;
    if (const int8_t cHeld = s_heldShow.exchange(-1); cHeld >= 0 && !aResuming)
    {
        spdlog::info("Dialogue: the party's list, in the show the engine was held from (no pick for 750 ms)");
        ::ShowList::Plain(cHeld != 0);
        ::VoiceReady::Hook();
    }
    else if (DialogueMenuPolicy::NeedsRefill(cReplaced, cListShown, aResuming))
        RefillMenu(aChoices);
    else
        spdlog::info("Dialogue: the party's list again, as the menu shows it: not refilled");
    return true;
}

bool DialogueBridge::PickOption(uint32_t aTopic, uint32_t aInfo) noexcept
{
    MenuTopicManager* pManager = Conversation();
    if (!pManager)
        return false;
    // The option with this line, else one built for it: a line judged for another player's character, or the
    // topic's other line since the list was built (a topic with random lines).
    std::vector<EngineOption*> options = pManager->Options();
    const auto it = std::ranges::find_if(options, [&](const EngineOption* apOption) {
        return TopicOf(*apOption) == aTopic && InfoOf(*apOption) == aInfo;
    });
    if (it != options.end())
    {
        pManager->Pick(static_cast<uint32_t>(it - options.begin()));
        return true;
    }
    EngineOption* pBuilt = pManager->BuildOption(FormAs<TESTopic>(aTopic), FormAs<TESTopicInfo>(aInfo));
    if (!pBuilt)
        return false;
    options.push_back(pBuilt);
    pManager->SetOptions(options);
    pManager->Pick(static_cast<uint32_t>(options.size() - 1));
    return true;
}

void DialogueBridge::SkipLine() noexcept
{
    if (MenuTopicManager* pManager = Conversation())
        pManager->SkipLine();
}

std::optional<uint32_t> DialogueBridge::GetHighlight() const noexcept
{
    GFxMovie* pMovie = DialogueMovie();
    if (pMovie && s_rolloverHold.Release(CursorAt()))
    {
        pMovie->SetVariable("_root.DialogueMenu_mc.TopicList.bListAnimating", Boolean(false), 0);
    }
    // Only while the list shows: the SWF keeps its last highlight while a line plays.
    if (MenuState(pMovie) != DialogueMenuPolicy::kTopicListShown)
        return std::nullopt;
    const auto cIndex = ReadNumber(*pMovie, "_root.DialogueMenu_mc.TopicList.selectedEntry.topicIndex");
    return cIndex && *cIndex >= 0 ? std::optional(static_cast<uint32_t>(*cIndex)) : std::nullopt;
}

bool DialogueBridge::ShowPicked(const std::string& acText) noexcept
{
    GFxMovie* pMovie = DialogueMovie();
    if (!pMovie)
        return false;
    const auto cRead = MenuState(pMovie);
    if (!cRead) // its movie not ready yet: the next frame's try
        return false;
    const double cState = *cRead;
    const auto cDisplay = DialogueMenuPolicy::DisplayPicked(cState);
    if (cDisplay == DialogueMenuPolicy::PickedDisplay::Ignore)
    {
        spdlog::debug("Dialogue: the pick not shown yet: the menu's state is {}", cState);
        return false;
    }
    GFxValue argument{};
    argument.type = GFxValue::kString;
    if (cDisplay == DialogueMenuPolicy::PickedDisplay::Animate)
    {
        pMovie->SetVariable("_root.DialogueMenu_mc.eMenuState", Number(DialogueMenuPolicy::kTopicClicked), 0);
        argument.value.string = "topicClicked";
        pMovie->Invoke("_root.DialogueMenu_mc.TopicListHolder.gotoAndPlay", nullptr, &argument, 1);
    }
    GFxValue visible{};
    visible.type = GFxValue::kBoolean;
    visible.value.boolean = true;
    if (cDisplay == DialogueMenuPolicy::PickedDisplay::FromGreeting)
    {
        // As ShowDialogueList with its copy visible, then a click's frame (its rows hidden, the pick shown), in
        // TOPIC_CLICKED: Tab then closes it (StartHideMenu).
        pMovie->SetVariable("_root.DialogueMenu_mc.eMenuState", Number(DialogueMenuPolicy::kTopicClicked), 0);
        pMovie->SetVariable("_root.DialogueMenu_mc.TopicListHolder._visible", visible, 0);
        pMovie->SetVariable("_root.DialogueMenu_mc.TopicListHolder.PanelCopy_mc._visible", visible, 0);
        argument.value.string = "topicClicked";
        pMovie->Invoke("_root.DialogueMenu_mc.TopicListHolder.gotoAndPlay", nullptr, &argument, 1);
        // Its list was never filled: drawn empty, its rows lose their authored "Topic" text.
        pMovie->Invoke("_root.DialogueMenu_mc.TopicList.InvalidateData", nullptr, nullptr, 0);
    }
    // TOPIC_CLICKED may already display a losing local choice; replace it with the host's accepted text.
    pMovie->SetVariable("_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc._visible", visible, 0);
    argument.value.string = acText.c_str();
    pMovie->Invoke("_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.textField.SetText", nullptr, &argument, 1);
    return true;
}

void DialogueBridge::SetHighlight(uint32_t aIndex) noexcept
{
    GFxMovie* pMovie = DialogueMovie();
    if (!pMovie)
        return;
    // As the keys do: scroll to the entry, select its position first (UpdateList draws with it), then recenter; the
    // keys' animation holds rollovers, so does this.
    pMovie->SetVariable("_root.DialogueMenu_mc.TopicList.bListAnimating", Boolean(true), 0);
    s_rolloverHold.Recentred(CursorAt());
    const GFxValue cIndex = Number(aIndex);
    pMovie->Invoke("_root.DialogueMenu_mc.TopicList.SetSelectedTopic", nullptr, &cIndex, 1);
    const auto cPosition = ReadNumber(*pMovie, "_root.DialogueMenu_mc.TopicList.iScrollPosition");
    if (!cPosition)
        return;
    pMovie->SetVariable("_root.DialogueMenu_mc.TopicList.iSelectedIndex", Number(*cPosition), 0);
    GFxValue restore[2]{Number(*cPosition), {}};
    restore[1].type = GFxValue::kBoolean;
    restore[1].value.boolean = true;
    pMovie->Invoke("_root.DialogueMenu_mc.TopicList.RestoreScrollPosition", nullptr, restore, 2);
    pMovie->Invoke("_root.DialogueMenu_mc.TopicList.UpdateList", nullptr, nullptr, 0);
}

std::optional<std::pair<float, float>> DialogueBridge::GetCursor() const noexcept
{
    return DialogueMovie() ? CursorAt() : std::nullopt;
}
