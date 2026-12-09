#pragma once

// A game's conversation as the engine runs it (MenuTopicManager, DialogueMenu), behind IDialogueBridge: one speaker
// at a time, a menu that may be open or not, the list the engine builds from a small script of topics, and the
// service's filters where our hooks ask them (DialogueHooks.cpp). Each World has its own.
#include <dialogue/IDialogueBridge.h>
#include <world/ActivatePrompts.h>
#include <dialogue/DialogueMenuPolicy.h>
#include <dialogue/SpeakerUpdate.h>
#include <GameClock.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct FakeDialogue final : IDialogueBridge
{
    // What saying a topic leads to: the next list (empty: the conversation ends, a goodbye; with LinesTakeTime, at the
    // line's end, as Advance 35285 shuts it on forceGoodbye).
    std::map<uint32_t, std::vector<Option>> After;
    // The speaker's topics when a conversation starts.
    std::vector<Option> Greeting;
    uint32_t GreetingInfo{};
    bool RequiresGreeting{}; // native arrest greetings depend on alarm AI absent on copies
    uint32_t StartedGreeting{};
    std::function<void(const Option&)> OnSaid;
    std::function<void()> OnGreeting; // StartDialogue says the speaker's greeting (35282 -> 35283)
    uint32_t LastLineFor = 0;
    // A line's conditions (by topic and info): the players it is said to (their character's form id here; 0x14 this
    // game's player). A topic's first line that passes is the player's, as TESTopic 25544 picks; none listed: everyone.
    std::map<std::pair<uint32_t, uint32_t>, std::function<bool(uint32_t aPlayer)>> Needs;
    // A line of a quest not started with the game (by info): it exists here only once that quest's dialogue is loaded
    // in this game (TESQuest 25086 reads a quest's lines when it starts; re/systems/dialogue.md). Lines not listed
    // always exist.
    std::map<uint32_t, uint32_t> LineQuest;
    // Invisible Continue lines (by info, flags 0x40): 35285 says their first choice itself. Goodbyes (0x1) end it.
    std::set<uint32_t> InvisibleContinue;
    std::set<uint32_t> Goodbyes;
    // Lines with an end fragment (by info): queued at the line's end for LineFor's player (35284, our 25616 hook), the
    // conversation goes on once it returns (ScriptReturns, 25644).
    std::set<uint32_t> EndScripts;
    std::function<void(const Option&, uint32_t aFor)> OnEndScript;
    // The greeting's topic is in a blocking branch: its list is not shown during it (35282, 25552).
    bool GreetingBlocks = true;
    std::function<bool(uint32_t aQuest)> DialogueLoaded = [](uint32_t) { return true; };
    [[nodiscard]] bool LineExists(const Option& acOption) const
    {
        const auto it = LineQuest.find(acOption.Info);
        return it == LineQuest.end() || DialogueLoaded(it->second);
    }
    // The speaker's dialogue headtrack slot: this game's player, or LookAt's, at the start and each line (39465); 0 at
    // the end (re/systems/dialogue.md, Who the speaker looks at).
    std::function<void(uint32_t aSpeaker, uint32_t aTarget)> SpeakerLooks;
    std::function<bool(uint32_t aSpeaker)> SpeakerHasProcess;
    // The speaker's body turns to face its target (Character::TurnBodyToPoint 37811 from ProcessTracking).
    std::function<void(uint32_t aSpeaker, uint32_t aTarget)> SpeakerTurns;
    // Actors that cannot talk (dead, fighting): Start refuses them.
    std::function<bool(uint32_t aActorFormId)> CanTalk = [](uint32_t) { return true; };
    // An NPC with something to say. One with nothing (Hilde, most guards) says its hello and starts nothing:
    // StartDialogue (35282) clears and refuses, and SetDialogueWithPlayer (37200) still returns true (dialogue.md).
    std::function<bool(uint32_t aActorFormId)> HasTopics = [](uint32_t) { return true; };

    uint32_t Speaker = 0;
    bool MenuOpen = false;
    bool MenuCloseEnds = true;
    std::vector<Option> Options;
    bool Choices = false;
    // The menu's SWF shows the list (eMenuState TOPIC_LIST_SHOWN): a click hides it (TOPIC_CLICKED) until a list is
    // shown again.
    bool ListShown = false;
    bool AllowProgress = true;
    // The SWF's lock after a voice ready (52858; DialogueMenu.as OnVoiceReady: no pick for 750 ms). 0: not modelled,
    // a voice ready arms it at once.
    double VoiceReadyLockMs = 0;
    // The greeting's voice ready (UpdateInDialogue 37541) arms a starting menu. Measured not to in follower-hireling,
    // a copy's refused greeting queued in the frame its menu opened (dialogue.md, "A held list's voice ready").
    bool GreetingArms = true;
    uint32_t VoiceReadies = 0; // that reached the SWF
    // A voice ready reaching the SWF (OnVoiceReady -> StartProgressTimer).
    void VoiceReady()
    {
        if (!MenuOpen)
            return;
        ++VoiceReadies;
        m_armed = true; // iAllowProgressTimerID set
        m_pickedSinceVoiceReady = false;
        if (VoiceReadyLockMs <= 0)
        {
            AllowProgress = true;
            return;
        }
        AllowProgress = false;
        m_allowAt = GameClock::Now() + std::chrono::duration_cast<GameClock::Point::duration>(
                                           std::chrono::duration<double, std::milli>(VoiceReadyLockMs));
    }
    // The line the menu shows picked while the NPC answers (the SWF's TextCopy_mc), empty with the list shown.
    std::string PickedText;
    // Lines take time (a voiced line): the next list waits for LineEnds, as the engine builds it after the line.
    bool LinesTakeTime = false;
    std::vector<Option> Said; // every option said here, in order
    uint32_t Skips = 0;       // lines this game's engine was told to move past (35290)

    // This game's player talks to an actor (activates it), as the engine with our hooks: Talk first (24715), then
    // CanTalkToPlayer (37469), then Start.
    void PlayerTalksTo(uint32_t aActorFormId)
    {
        if (m_filters.Talk && m_filters.Talk(aActorFormId))
            return;
        if (!CanTalkToPlayer(aActorFormId))
            return;
        // TESNPC::Activate 24715: an actor in combat (vfunc 0xE3) ignores the press; a copy holds its owner's fight.
        if (InCombat && InCombat(aActorFormId))
            return;
        if (m_filters.Start && !m_filters.Start(aActorFormId, false))
            return;
        // The player's talk to a speaker held in a conversation without its menu: no menu, its greeting said again
        // (measured: Lucan, dialogue.md "The host talking as a guest's conversation starts").
        if (Speaker == aActorFormId && !MenuOpen && OnGreeting)
            OnGreeting();
        Start(aActorFormId, true);
    }
    // The crosshair's prompt over an actor that is no horse (GetActivateText 24716, in its order): none over another
    // player's character (our hook), Search when dead, Pickpocket while the player sneaks, Talk when it can talk to
    // the player, else none.
    [[nodiscard]] std::string ActivateText(uint32_t aActorFormId, bool aDead = false, bool aSneaking = false) const
    {
        if (!ActivatePrompts::Offered(m_filters.OtherPlayer && m_filters.OtherPlayer(aActorFormId)))
            return "";
        if (aDead)
            return "Search";
        if (aSneaking)
            return "Pickpocket";
        return CanTalkToPlayer(aActorFormId) ? "Talk" : "";
    }
    // Actor::CanTalkToPlayer (37469) as our hook answers it, from the engine's own (race flag, AllowPCDialogue).
    std::function<bool(uint32_t aActorFormId)> EngineCanTalk = [](uint32_t) { return true; };
    [[nodiscard]] bool CanTalkToPlayer(uint32_t aActorFormId) const
    {
        return DialogueMenuPolicy::TalksToPlayer(EngineCanTalk(aActorFormId), m_filters.OtherPlayer && m_filters.OtherPlayer(aActorFormId));
    }
    void NpcGreets(uint32_t aActorFormId)
    {
        if (!m_filters.Start || m_filters.Start(aActorFormId, true))
            Start(aActorFormId, true);
    }
    void RebuildOptions(const std::vector<Option>& aOptions)
    {
        Build(aOptions);
    }
    // This game's player clicks the menu's option: the Pick filter first, else the engine says it.
    void PlayerPicks(uint32_t aIndex)
    {
        if (!MenuOpen || !ListShown || !AllowProgress || PlayerMenuOpen || aIndex >= Options.size())
            return;
        m_pickedShown = true;
        ListShown = false; // the SWF's onSelectionClick, before TopicClicked
        TakeProgress();
        PickedText = Options[aIndex].Text;
        if (m_filters.Pick && m_filters.Pick(aIndex))
            return;
        Say(Options[aIndex]);
    }
    // The speaker's line ends: the engine builds and shows its list (52857, after each line, a copy's too).
    void LineEnds()
    {
        if (m_endScript && !m_scriptPending)
        {
            m_scriptPending = true; // the fragment queued on the VM: no advance until it returns
            m_scriptFor = m_filters.LineFor ? m_filters.LineFor(Speaker) : 0;
            return;
        }
        if (m_scriptPending)
            return;
        if (std::exchange(m_goodbye, false))
        {
            m_next.reset();
            return End();
        }
        if (std::exchange(m_continues, false))
        {
            AllowProgress = true; // the next line's voice ready (37541)
            if (Options.empty())
                End();
            else
                Say(Options.front()); // 35285: the first choice, selected and said (35283)
            return;
        }
        // The build takes choices from the picked option first (35287): left on one, its answers.
        if (!m_next && Picked && *Picked < Options.size())
            if (const auto it = After.find(Options[*Picked].Topic); it != After.end() && !it->second.empty())
                Build(it->second);
            else
                Build(std::exchange(m_next, std::nullopt).value_or(m_source));
        else
            Build(std::exchange(m_next, std::nullopt).value_or(m_source));
        // 35285 sends voice ready right after its show (52858); the bridge's hook lets it through or not.
        if (DialogueMenuPolicy::PassesVoiceReady(
                m_lastShow, DialogueMenuPolicy::PickLockOf(AllowProgress, m_armed, m_pickedSinceVoiceReady)))
            VoiceReady();
    }
    // The said line's end fragment returns (TopicResultCallBack 25644): the line's end goes on.
    void ScriptReturns()
    {
        if (!std::exchange(m_scriptPending, false))
            return;
        const auto cLine = *std::exchange(m_endScript, std::nullopt);
        if (OnEndScript)
            OnEndScript(cLine, m_scriptFor);
        LineEnds();
    }
    [[nodiscard]] bool ScriptPending() const noexcept
    {
        return m_scriptPending;
    }
    // The engine's picked option (selectedResponseNode +0x18): cleared by each build (35275), moved to the first by
    // FirstOption (35267), which a hidden start's "anything left?" check asks (DialogueBridge::EndWhenDone).
    std::optional<size_t> Picked;
    // This game's player presses through the line (the SWF's SkipText, 51508): the Skip filter hears of it, then this
    // game's engine moves on (35290), a guest's own held conversation too.
    void PlayerSkips()
    {
        if (!MenuOpen || ListShown || !AllowProgress)
            return;
        TakeProgress();
        if (m_filters.Skip)
            m_filters.Skip();
        SkipLine();
    }
    // A said line still voiced: its list comes at LineEnds.
    [[nodiscard]] bool LinePending() const noexcept
    {
        return m_next.has_value();
    }
    // This game's player leaves the menu (Tab): in the SWF's SHOW_GREETING it only skips the line (onCancelPress).
    void PlayerLeaves()
    {
        if (MenuState() == 0)
        {
            if (!AllowProgress)
                return;
            TakeProgress();
            if (m_filters.Skip)
                m_filters.Skip();
            return;
        }
        CloseMenu();
    }
    // The SWF's eMenuState (DialogueMenu.as): a start's menu shows the greeting (0) until its first list (1) or a pick
    // (2) shows; between, transitioning (3). -1: no menu.
    [[nodiscard]] int MenuState() const noexcept
    {
        return !MenuOpen ? -1 : ListShown ? 1 : m_pickedShown ? 2 : m_greeting ? 0 : 3;
    }

    void SetFilters(Filters aFilters) noexcept override
    {
        m_filters = std::move(aFilters);
    }
    // The speaker's handle resolves (LookupREFRByHandle): none once its actor is freed.
    std::function<bool(uint32_t aSpeaker)> SpeakerResolves;
    uint32_t GetSpeaker() const noexcept override
    {
        return Speaker && (!SpeakerResolves || SpeakerResolves(Speaker)) ? Speaker : 0;
    }
    bool IsMenuOpen() const noexcept override
    {
        return MenuOpen;
    }
    std::vector<Option> GetOptions() const noexcept override
    {
        return Options;
    }
    std::optional<std::vector<Option>> GetOptionsFor(uint32_t aCharacterFormId) const noexcept override
    {
        const auto it = m_judged.find(aCharacterFormId);
        return it != m_judged.end() ? std::optional(it->second) : std::nullopt;
    }
    bool IsChoices() const noexcept override
    {
        return Choices;
    }
    bool IsSayingGoodbye() const noexcept override
    {
        return m_goodbye;
    }
    bool IsContinued() const noexcept override
    {
        return m_continues;
    }
    uint32_t GetGreeting() const noexcept override
    {
        return GreetingInfo;
    }
    // Lines' voice files (25502): this plugin's, a shared response's audio its owner's (by info).
    std::string VoicePlugin = "Walk.esp";
    std::map<uint32_t, uint32_t> SharedResponses;
    std::optional<VoiceSource> GetVoiceSource(uint32_t aInfo) const noexcept override
    {
        if (!aInfo)
            return std::nullopt;
        const auto it = SharedResponses.find(aInfo);
        return VoiceSource{it != SharedResponses.end() ? it->second : aInfo, VoicePlugin};
    }
    // The speaker of a conversation ended mid-line, still saying it (0: none); its line ending clears it.
    uint32_t StillTalking = 0;
    void RetainedLineEnds() noexcept
    {
        StillTalking = 0;
    }
    bool Start(uint32_t aActorFormId, bool aShowMenu, uint32_t aGreeting = 0) noexcept override
    {
        if (!aActorFormId || !CanTalk(aActorFormId))
            return false;
        if (Speaker == aActorFormId && !MenuOpen)
            return true; // native Start does not reopen a conversation already held in the manager
        if (RequiresGreeting && !aGreeting)
            return true; // native start accepted, but no eligible local greeting opens a menu
        if (!HasTopics(aActorFormId))
            return true; // its hello, no conversation; 37200 returns true all the same
        m_suspended = false;
        m_pickedShown = false;
        StartedGreeting = aGreeting;
        Speaker = aActorFormId;
        MenuOpen = aShowMenu;
        AllowProgress = !aShowMenu; // a new SWF takes no pick until a voice ready
        m_allowAt.reset();
        m_armed = !aShowMenu;
        if (GreetingArms)
            VoiceReady();
        m_greeting = aShowMenu;
        Choices = false;
        LookAtTalker();
        // A start during the speaker's last line says no greeting (35282; re/systems/dialogue.md, "A start during the
        // NPC's last line").
        if (OnGreeting && StillTalking != aActorFormId)
            OnGreeting();
        if (!InvisibleContinue.contains(aGreeting ? aGreeting : GreetingInfo))
            Build(Greeting);
        else if (GreetingBlocks)
            BuildContinued(Greeting);
        else
        {
            Build(Greeting); // shown during the greeting, then said all the same
            m_continues = true;
        }
        return true;
    }
    bool ShowMenu() noexcept override
    {
        // The menu's fill (51515) shuts the conversation on forceGoodbye, mid-line too.
        if (m_goodbye)
        {
            End();
            return false;
        }
        MenuOpen = Speaker != 0;
        m_pickedShown = false;
        m_armed = false; // a new SWF
        // No voice ready while a line is said (Skyrim 2026-11-09, dialogue-host-joins-mid-line): no pick until it ends.
        AllowProgress = !std::exchange(m_suspended, false) && !m_next;
        // The menu opens on the list the engine holds (52857), the last step's while a line is said.
        ListShown = MenuOpen && !Options.empty();
        m_greeting = m_greeting && !ListShown;
        return MenuOpen;
    }
    void CloseMenu() noexcept override
    {
        m_suspended = MenuOpen && !MenuCloseEnds;
        MenuOpen = false;
        if (MenuCloseEnds)
            End();
    }
    std::function<bool(const ScriptCall&)> MenuCall; // the game's queue (Seams)
    bool RunMenuCall(const ScriptCall& acCall) noexcept override
    {
        return MenuCall && MenuCall(acCall);
    }
    void SetMenuCloseEnds(bool aEnds) noexcept override
    {
        MenuCloseEnds = aEnds;
    }
    void FaceTalker() noexcept override
    {
        if (Speaker)
            LookAtTalker();
    }
    void End() noexcept override
    {
        if (SpeakerLooks && Speaker)
            SpeakerLooks(Speaker, 0);
        // EndDialogue (35294) leaves a speaker still talking its line.
        if (m_next)
            StillTalking = Speaker;
        m_goodbye = false;
        m_next.reset();
        m_endScript.reset();
        m_scriptPending = false;
        m_continues = false;
        Speaker = 0;
        m_pickedShown = false;
        m_greeting = false;
        PickedText.clear();
        MenuOpen = false;
        ListShown = false;
        Options.clear();
    }
    bool ClearOrphaned() noexcept override
    {
        if (!Speaker || !SpeakerHasProcess || SpeakerHasProcess(Speaker))
            return false;
        End();
        return true;
    }
    void Clear() noexcept override
    {
        End();
    }
    // MenuTopicManager::Update (35289) runs UpdateInDialogue (37541) on a resolvable speaker: no process faults.
    uint32_t SpeakerFaults = 0;
    // A speaker that died or started a fight: the engine ends its conversation within the frame (measured,
    // re/systems/dialogue.md, "The speaker dies or fights").
    std::function<bool(uint32_t aSpeaker)> SpeakerDeadOrFighting;
    std::function<bool(uint32_t aActor)> InCombat; // Actor::IsInCombat (vfunc 0xE3, 38562)
    void EngineFrame(bool aOnline) noexcept
    {
        if (m_allowAt && GameClock::Now() >= *m_allowAt)
        {
            m_allowAt.reset();
            AllowProgress = MenuOpen; // SetAllowProgress
        }
        if (Speaker && SpeakerDeadOrFighting && SpeakerDeadOrFighting(Speaker))
            End();
        if (Speaker && MenuOpen && SpeakerResolves && SpeakerResolves(Speaker) && SpeakerHasProcess &&
            !SpeakerHasProcess(Speaker) && !SpeakerUpdate::Skipped(false, aOnline))
            ++SpeakerFaults;
    }
    bool PlayerMenuOpen = false;
    bool ShowList(const std::vector<Option>& acOptions, bool aChoices, bool aResuming = false) noexcept override
    {
        if (!Speaker || PlayerMenuOpen)
            return false;
        // As DialogueBridge::ReplaceOptions: a line this game does not have cannot be built ("cannot be shown here").
        auto rows = RowsOf(acOptions);
        const bool cChanged = !MenuOpen || rows != m_shownRows;
        m_shownRows = std::move(rows);
        Options.clear();
        std::ranges::copy_if(acOptions, std::back_inserter(Options), [this](const Option& acOption) { return LineExists(acOption); });
        Choices = aChoices;
        if (m_heldShow || DialogueMenuPolicy::NeedsRefill(cChanged, ListShown, aResuming))
        {
            m_heldShow = false;
            Highlight = 0;
            Centre = 0;
            ListShown = MenuOpen;
            m_greeting = m_greeting && !ListShown;
            m_pickedShown = false;
            PickedText.clear();
            // As DialogueBridge::ShowList: a refill (a resume's too) sends its voice ready (RefillMenu), the held show's
            // release too.
            VoiceReady();
        }
        return true;
    }
    bool ShowPicked(const std::string& acText) noexcept override
    {
        if (!MenuOpen || DialogueMenuPolicy::DisplayPicked(MenuState()) == DialogueMenuPolicy::PickedDisplay::Ignore)
            return false;
        m_greeting = false;
        m_pickedShown = true;
        ListShown = false;
        PickedText = acText;
        return true;
    }
    // The menu's highlight: the player moves it (W/S, the mouse), the service sets it.
    mutable std::optional<uint32_t> Highlight;
    // The menus' cursor (MenuCursor 403551) and the row it rests on, counted from where the list is centred (W, S and
    // SetHighlight recentre it). dialogue.md, "The mouse".
    std::pair<float, float> Cursor{640.f, 360.f};
    std::optional<int> CursorRow;
    uint32_t Centre = 0;
    // W and S scroll with the list's animation: no row takes a rollover meanwhile.
    void PlayerHighlights(uint32_t aIndex)
    {
        if (MenuOpen && ListShown && aIndex < Options.size())
            Highlight = Centre = aIndex;
    }
    void PlayerHovers(uint32_t aIndex)
    {
        if (!MenuOpen || !ListShown || aIndex >= Options.size())
            return;
        CursorRow = static_cast<int>(aIndex) - static_cast<int>(Centre);
        Cursor = {900.f, 400.f + 40.f * static_cast<float>(*CursorRow)};
        Highlight = aIndex;
        m_rollover.reset();
    }
    // A rollover comes a frame after the list moved (measured), unless the bridge holds them.
    std::optional<uint32_t> GetHighlight() const noexcept override
    {
        m_hold.Release(Cursor);
        if (const auto cRow = std::exchange(m_rollover, std::nullopt); cRow && !m_hold.Held)
            Highlight = cRow;
        return MenuOpen && ListShown && !Options.empty() ? Highlight : std::nullopt;
    }
    // As DialogueBridge::SetHighlight: recentred without the animation, the rollover held until the cursor moves.
    void SetHighlight(uint32_t aIndex) noexcept override
    {
        if (!MenuOpen || aIndex >= Options.size())
            return;
        Highlight = aIndex;
        m_hold.Recentred(Cursor);
        if (std::exchange(Centre, aIndex) == aIndex || !CursorRow)
            return;
        if (const int cRow = static_cast<int>(aIndex) + *CursorRow; cRow >= 0 && cRow < static_cast<int>(Options.size()) && cRow != static_cast<int>(aIndex))
            m_rollover = static_cast<uint32_t>(cRow);
    }
    std::optional<std::pair<float, float>> GetCursor() const noexcept override
    {
        return MenuOpen ? std::optional(Cursor) : std::nullopt;
    }
    void SkipLine() noexcept override
    {
        ++Skips;
        if (Speaker)
            LineEnds();
    }
    bool PickOption(uint32_t aTopic, uint32_t aInfo) noexcept override
    {
        if (!Speaker)
            return false;
        for (const auto* pList : {&Options, &m_source})
            for (const auto& cOption : *pList)
                if (cOption.Topic == aTopic && cOption.Info == aInfo)
                {
                    Say(cOption);
                    return true;
                }
        return false;
    }

  private:
    void LookAtTalker()
    {
        const uint32_t cTalker = m_filters.LookAt ? m_filters.LookAt(Speaker) : 0;
        const uint32_t cTarget = cTalker ? cTalker : 0x14;
        if (SpeakerLooks)
            SpeakerLooks(Speaker, cTarget);
        // Talking to this game's player, the body turns only to it (38011); the hook adds the named talker.
        const bool cTurns = cTarget == 0x14;
        if (SpeakerTurns && (cTurns || DialogueMenuPolicy::AskTurnForTalker(cTurns, true, true, cTarget, cTalker)))
            SpeakerTurns(Speaker, cTarget);
    }
    // The engine says the option, then builds the next list or ends.
    void Say(const Option& acOption)
    {
        Said.push_back(acOption);
        LastLineFor = m_filters.LineFor ? m_filters.LineFor(Speaker) : 0;
        LookAtTalker();
        if (OnSaid)
            OnSaid(Said.back());
        if (LinesTakeTime && EndScripts.contains(acOption.Info))
            m_endScript = acOption;
        const auto cNext = After.find(acOption.Topic);
        if (cNext == After.end() || cNext->second.empty() || Goodbyes.contains(acOption.Info))
        {
            if (!LinesTakeTime)
                return End();
            m_goodbye = true; // SaySelected (35283): forceGoodbye from the info's flag
            m_next = std::vector<Option>{};
            return;
        }
        if (InvisibleContinue.contains(acOption.Info))
            return BuildContinued(cNext->second);
        if (LinesTakeTime)
            m_next = cNext->second;
        else
            Build(cNext->second);
    }
    // A player's lines from the topics: each topic's first line that passes for it.
    std::vector<Option> LinesFor(const std::vector<Option>& acTopics, uint32_t aPlayer) const
    {
        std::vector<Option> lines;
        for (const auto& cOption : acTopics)
        {
            const auto cNeed = Needs.find({cOption.Topic, cOption.Info});
            const bool cTaken = std::ranges::any_of(lines, [&](const Option& acLine) { return acLine.Topic == cOption.Topic; });
            if (!cTaken && LineExists(cOption) && (cNeed == Needs.end() || cNeed->second(aPlayer)))
                lines.push_back(cOption);
        }
        return lines;
    }
    // An Invisible Continue line's choices (35287), never shown (no 52857): the first is said when the line ends.
    void BuildContinued(const std::vector<Option>& acOptions)
    {
        Picked.reset();
        m_source = acOptions;
        Options = LinesFor(acOptions, 0x14);
        Choices = true;
        m_continues = true;
    }
    // The engine's list (35287, then 52857): this game's player's, and each judged character's (the menu's topics it
    // has a line for, in the menu's order, then those only it has: DialogueBridge's HookBuildList); the List filter may
    // show another in its place.
    void Build(const std::vector<Option>& acOptions)
    {
        Picked.reset();
        m_continues = false;
        m_source = acOptions;
        std::vector<Option> own = LinesFor(acOptions, 0x14);
        m_judged.clear();
        for (const uint32_t cCharacter : m_filters.Judged ? m_filters.Judged() : std::vector<uint32_t>{})
        {
            const std::vector<Option> cOwn = LinesFor(acOptions, cCharacter);
            auto& list = m_judged[cCharacter];
            for (const auto& cListed : own)
                if (const auto it = std::ranges::find(cOwn, cListed.Topic, &Option::Topic); it != cOwn.end())
                    list.push_back(*it);
            for (const auto& cLine : cOwn)
                if (std::ranges::find(own, cLine.Topic, &Option::Topic) == own.end())
                    list.push_back(cLine);
        }
        std::vector<Option> before = std::exchange(Options, own); // the engine's list, as the filter reads it
        auto shown = m_filters.List ? m_filters.List() : std::nullopt;
        m_lastShow = DialogueMenuPolicy::EngineShow::Shown;
        if (shown && shown->empty())
        {
            m_lastShow = DialogueMenuPolicy::EngineShow::Held;
            m_heldShow = true;
            m_built = std::exchange(Options, std::move(before)); // held: the menu keeps what it shows (HookShowList)
            return;
        }
        if (shown)
        {
            Options = std::move(*shown);
            auto rows = RowsOf(Options);
            const bool cAlreadyShown = MenuOpen && rows == m_shownRows;
            m_shownRows = std::move(rows);
            if (cAlreadyShown)
            {
                m_lastShow = DialogueMenuPolicy::EngineShow::AlreadyShown;
                return;
            }
        }
        else
            m_shownRows.clear();
        ListShown = MenuOpen;
        m_greeting = m_greeting && !ListShown;
        m_pickedShown = false;
        PickedText.clear();
        // Without its menu, the bridge asks whether anything is left to say (EndWhenDone, HasOptions).
        if (Speaker && !MenuOpen)
            DialogueMenuPolicy::AskKeepingPicked(Picked, [this] {
                if (!Options.empty())
                    Picked = 0; // FirstOption 35267
                return !Options.empty();
            });
    }

    Filters m_filters;
    bool m_heldShow = false;
    DialogueMenuPolicy::EngineShow m_lastShow = DialogueMenuPolicy::EngineShow::Shown; // the last build's show
    std::optional<GameClock::Point> m_allowAt; // the SWF's lock ends
    bool m_armed = true;                       // the SWF had a voice ready (its iAllowProgressTimerID)
    bool m_pickedSinceVoiceReady = false;      // the bridge's: a TopicClicked or SkipText since the last voice ready
    // A press the SWF passes on (onItemSelect) takes its bAllowProgress, when the lock is modelled.
    void TakeProgress() noexcept
    {
        m_pickedSinceVoiceReady = true;
        if (VoiceReadyLockMs > 0)
            AllowProgress = false;
    }
    bool m_goodbye = false; // forceGoodbye: the line being said ends the conversation
    std::optional<Option> m_endScript; // the said line's end fragment, run at its end
    bool m_scriptPending = false;      // its line ended, the fragment not returned yet
    uint32_t m_scriptFor = 0;          // the player it was queued for
    bool m_continues = false; // the list is an Invisible Continue line's choices: said at LineEnds, never shown
    bool m_pickedShown = false;
    bool m_greeting = false; // the SWF's SHOW_GREETING: a start's menu before its first list or pick
    bool m_suspended = false;
    std::vector<DialogueMenuPolicy::ShownRow> m_shownRows;
    // As DialogueBridge::ReplaceOptions: the rows the menu draws, from the lines this game can build; a row is new
    // (its colour) while its line was never said here.
    [[nodiscard]] std::vector<DialogueMenuPolicy::ShownRow> RowsOf(const std::vector<Option>& acOptions) const
    {
        std::vector<DialogueMenuPolicy::ShownRow> rows;
        for (const auto& cOption : acOptions)
            if (LineExists(cOption))
                rows.push_back({cOption.Topic, cOption.Text, std::ranges::find(Said, cOption.Info, &Option::Info) == Said.end()});
        return rows;
    }
    std::vector<Option> m_source; // the topics of the last build
    std::vector<Option> m_built;  // the engine's own list a held show left unshown
    std::optional<std::vector<Option>> m_next; // after the line being said (LinesTakeTime)
    std::map<uint32_t, std::vector<Option>> m_judged;
    mutable DialogueMenuPolicy::RolloverHold m_hold;
    mutable std::optional<uint32_t> m_rollover; // the row that slid under the resting cursor
};
