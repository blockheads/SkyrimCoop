#pragma once
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>
#include <WorkerView.h>
#include <dialogue/DialogueCallbacks.h>
#include <dialogue/DialoguePort.h>
#include <memory>
#include <mutex>

namespace Coop::Native
{
class ActorCopies;
class Reference;

// Valid only during this thread's 25544 judgement or 25616 script dispatch. Copy the value for a deferred job.
struct DialogueContext
{
    LineCause line;
    Actor* speaker{};
    Actor* character{}; // Can already be gone when the end fragment runs.
    int32_t stage{-1};  // 25616 start (0) or end (1), -1 during judgement.
};
[[nodiscard]] const DialogueContext* ActiveLine() noexcept;

class Conversations final : public DialoguePort
{
  public:
    using Input = std::shared_ptr<DialogueCallbacks> (*)();
    Conversations(ActorCopies& aActors, Input aInput, DialogueDecisions aDecide)
        : m_actors(aActors), m_input(aInput), m_decide(aDecide)
    {
    }
    void Detach();
    [[nodiscard]] bool Bind(const CopyView& aActors, std::span<const ActorSource> aSources,
                            ActorLife aSpeaking) override;
    void Reset(bool aReplaced) override;
    [[nodiscard]] std::optional<float> Distance(ActorLife aSpeaker, ActorLife aPlayer) override;
    void Face(const LineCause& aCause) override;
    [[nodiscard]] bool Start(const LineCause& aCause, bool aForced) override;
    [[nodiscard]] DialogueReading Read(ActorLife aSpeaker) override;
    [[nodiscard]] bool Say(const LineCause& aCause) override;
    void Skip() override;
    void End() override;
    void Release() override;

    [[nodiscard]] DialogueScreen Screen() override;
    void CloseWindows() override;
    [[nodiscard]] bool Open(const Conversation& aCurrent) override;
    void Hide() override;
    [[nodiscard]] bool List(const Conversation& aCurrent, bool aRefill) override;
    void Listen() override;
    [[nodiscard]] bool Answer(std::string_view aText) override;
    void Display(const DialogueDisplay& aDisplay) override;
    void Highlight(uint32_t aRow) override;
    void Hear(const NpcSpeech& aSpeech) override;

    bool Activate(TESObjectREFR* apTarget, TESObjectREFR* apUser);
    bool OtherPlayer(Actor* apActor) const;
    [[nodiscard]] std::pair<ActorLife, ActorLife> Interaction(Actor* apActor) const;
    bool Asked(Actor* apActor, bool aForced, TESTopicInfo* apInfo, bool& aQueued);
    static bool Starting();
    float LookAngle(PlayerCharacter* apPlayer, Engine::SignatureOf<40498>* apReal) const;
    uint64_t Begin(TESTopicInfo* apInfo, int32_t aStage, uint32_t* apHandle, bool aAny,
                   Engine::SignatureOf<25616>* apReal);
    uint64_t Build(MenuTopicManager* apManager, Engine::SignatureOf<35287>* apReal);
    static void Topic(TESTopic* apTopic);
    bool HoldList();
    bool HoldReady() const;
    bool Closed(MenuTopicManager* apManager, const MenuOpenCloseEvent* apEvent);
    bool Pick(const FxDelegateArgs* apArgs);
    bool SkipPressed();
    bool Voice(Actor* apActor, const char* apFile);
    bool Subtitle(TESObjectREFR* apActor, const char* apText, bool& aForce);
    bool SuppressUpdate(Actor* apActor) const;
    void Look(AIProcess* apProcess, TESObjectREFR* apTarget, Engine::SignatureOf<39465>* apReal);
    bool Rotate(Actor* apActor, Engine::SignatureOf<38011>* apReal);

  private:
    struct Target
    {
        LineCause cause;
        ActorSource speaker;
        ActorSource player;
    };
    struct BuildResult
    {
        std::vector<uint32_t> topics;
        bool continued{};
    };
    [[nodiscard]] Reference Resolve(ActorLife aBody) const;
    [[nodiscard]] ActorLife Identify(Actor* apActor, const DialogueRoster& aRoster) const;
    [[nodiscard]] bool Attach(Actor* apSpeaker, uint32_t aGreeting, bool aForced);
    [[nodiscard]] bool SetTarget(const LineCause& aCause);
    void Judge(MenuTopicManager& aManager, Actor* apSpeaker, const DialogueRoster& aRoster);
    bool Submit(DialogueAction aAction, uint32_t aRow = 0);
    bool Capture(Actor* apActor, SpeechPart aPart, const char* apText, bool& aForce);
    static void SeedMirror(MenuTopicManager& aManager);
    void Window(const MenuOpenCloseEvent& aEvent);
    bool Windows(bool aClose) const;
    ActorCopies& m_actors;
    Input m_input;
    DialogueDecisions m_decide;
    WorkerView<DialogueRoster> m_roster;
    std::atomic<std::shared_ptr<const Target>> m_target, m_begun;
    std::atomic<std::shared_ptr<const DialogueDisplay>> m_display;
    std::atomic<std::shared_ptr<const BuildResult>> m_build;
    std::atomic<uint32_t> m_response;
    uint64_t m_listBuild{}, m_facts{};
    std::atomic<bool> m_shown, m_mirror, m_closing;
    std::shared_ptr<const BuildResult> m_judged;
    std::map<PlayerId, ActorLife> m_candidates;
    std::vector<LineForPlayer> m_lines;
    // 35272 observes UI events even before the first conversation starts. Never retain a native menu.
    struct OtherMenu
    {
        std::string name;
        WindowClose close;
    };
    mutable std::mutex m_windowLock;
    std::vector<OtherMenu> m_windows;
    CursorPosition m_cursor;
    bool m_rollover{};
};
} // namespace Coop::Native
