#pragma once
#include <Functions/Actor.h>
#include <Functions/Conditions.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>
#include <Functions/Papyrus.h>
#include <party/RewardPort.h>
#include <Functions/Screen.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/ScriptPort.h>
#include <optional>

namespace Coop::Native
{
class ActorCopies;

// Borrowed for the synchronous call only. Consumers queue the value, never this pointer.
[[nodiscard]] const ScriptCause* ActiveScript() noexcept;
[[nodiscard]] bool SoloCounterWriter();

class Dispatch final : public ScriptPort, public RewardPort
{
  public:
    using Input = std::shared_ptr<ScriptGate> (*)();
    using Read = std::optional<CharacterSheet> (*)();
    using Level = int32_t (*)(int32_t); // a Papyrus relationship rank as BGSRelationship's level
    Dispatch(ActorCopies& aActors, Input aInput, Read aRead, Level aLevel)
        : m_actors(aActors), m_input(aInput), m_read(aRead), m_level(aLevel)
    {
    }
    void Initialize();
    [[nodiscard]] bool Available() const override
    {
        return Active() != nullptr;
    }
    void Warn(RewardProblem aProblem, uint64_t aThrough, const StoryReward& aReward) override;
    bool Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aCompleted) override;
    std::optional<CharacterSheet> ReadSheet() override
    {
        return Active() ? m_read() : std::nullopt;
    }
    [[nodiscard]] std::vector<uint32_t> PersonalQuests(bool (*aMatch)(ScriptQuest)) const override;
    [[nodiscard]] ScriptStatus PersonalStatus() const;
    void WarnScript(BodyDrop aReason) override;
    [[nodiscard]] bool Invoke(const BodyMethod& aMethod) override;
    void Stage(const ScriptCause& aCause, const StageRequest& aStage) override;
    [[nodiscard]] uint32_t Handle(const ActorKey& aCopy) override;
    void Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange) override;
    bool Show(const ScriptMenu& aMenu, const ActorKey& aTarget) override;
    [[nodiscard]] std::optional<bool> See(SightTarget aTarget, const std::optional<ActorKey>& aCopy) override;
    void Resume(WaitingStack aStack, bool aSees) override;
    bool RunStat(const PlayerStat& aCall, std::shared_ptr<StatCompletion> aResult) override;
    std::string ReadStats() override;
    void ReturnNumber(WaitingStack aStack, std::optional<int32_t> aValue) override;
    [[nodiscard]] CreatedReference PlaceAtPlayer(const ActorKey& aPlayer, const ScriptPlacement& aWhat) override;
    void DiscardPlacement(const CreatedReference& aCreated) override;
    bool ReturnPlacement(WaitingStack aStack, const LocalPlacement& aReference) override;

    enum class EventAction : uint8_t
    {
        Skip,
        Run,
        Scoped,
    };
    static constexpr size_t kEventBytes = 192;
    static constexpr size_t kWalkBytes = sizeof(void*) * 3;

    static bool Box(const MessageText* apText, IMessageBoxCallback* apCallback, const MessageButtons* apButtons);
    static bool Notice(const char* apText);
    EventAction BeforeEvent(uint64_t aHandle, const BSFixedString& aEvent, const void* apSender, void* apSlot);
    static void AfterEvent(void* apSlot);
    void Query(void* apQuery, const BSScript::Variable* apSelf, const BSScript::Arguments* apArgs,
               const BSFixedString* apName);
    void Discard(const void* apQuery);
    void Start(const void* apQuery, BSScript::Stack* apStack);
    void End(BSScript::Stack* apStack);
    bool Equal(BSScript::CodeTasklet* apTask, BSScript::Variable* apLeft, BSScript::Variable* apRight);
    BSScript::CallResult Call(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                              BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<104651>* apReal);
    BSScript::CallResult Method(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<105466>* apReal);
    bool Queue(void* apVm, GuestScripts::DelayFunctor** appJob, Engine::SignatureOf<53954>* apReal);
    // None: not a move of ours, the hook runs the engine's itself (kept out of the lock checker's view).
    std::optional<BSScript::Variable*> Move(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                            Engine::SignatureOf<56101>* apReal);
    BSScript::Variable* CastSpell(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                  Engine::SignatureOf<55744>* apReal);
    BSScript::Variable* Add(AddItemFunctor* apJob, BSScript::Variable* apResult, Engine::SignatureOf<56095>* apReal);
    BSScript::Variable* Remove(RemoveItemFunctor* apJob, BSScript::Variable* apResult,
                               Engine::SignatureOf<56098>* apReal);
    bool Phase(BGSScenePhase* apPhase, BGSScene* apScene, uint32_t aIndex, Engine::SignatureOf<24304>* apReal);
    bool BeginList(const TESCondition* apList, const ConditionCheckParams& aParams, void* apSlot);
    static bool EndList(const TESCondition* apList, bool aPassed, void* apSlot);
    bool Command(TESObjectREFR* apSubject, void* apFirst, void* apSecond, double* apResult, ConditionCommand* apReal);
    bool Location(TESObjectREFR* apSubject, TESObjectREFR* apOther, void* apKeyword, Engine::SignatureOf<21801>* apReal);
    uint64_t Poll(SkyrimVM* apVm, Engine::SignatureOf<54037>* apReal);
    bool Check(Actor* apViewer, TESObjectREFR* apTarget, bool& aUsed, Engine::SignatureOf<53829>* apReal);
    bool Registration(Actor* apViewer, TESObjectREFR* apTarget, BSScript::IVirtualMachine* apVm, uint32_t aStack,
                      Engine::SignatureOf<53830>* apReal);
    std::optional<bool> Condition(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                  Engine::SignatureOf<29924>* apReal);

  private:
    struct PapyrusCall;
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> Active() const;
    [[nodiscard]] std::optional<BSScript::CallResult> Question(ScriptCallbacks& aCalls, const ScriptView& aView,
                                                               const NativePlan& aPlan, uint32_t aSelf, uint32_t aOther,
                                                               BSScript::Stack& aStack, BSScript::IVirtualMachine* apVm);
    std::optional<bool> Evaluate(const TESConditionItem* apItem, ConditionCheckParams& aParams,
                                 Engine::SignatureOf<29924>* apReal);
    bool Spatial(const TESConditionItem& aItem, ConditionCheckParams& aParams, Engine::SignatureOf<29924>* apReal,
                 SpatialQuestion aTest, ScriptCallbacks& aCalls, const ScriptView& aView, ActorLife aOnly);
    [[nodiscard]] std::vector<ScriptRange> PlayerRanges(const ScriptView& aView, uint32_t aSource) const;
    [[nodiscard]] uint32_t CastTarget(const ScriptView& aView, ScriptCause& aCause, uint32_t aSource) const;
    [[nodiscard]] std::optional<ScriptCause> Parent(const ScriptCallbacks& aCalls) const;
    [[nodiscard]] static int32_t Bribe(Actor& aNpc, Actor& aActor);
    ActorCopies& m_actors;
    Input m_input;
    Read m_read;
    Level m_level;
    uint64_t m_rewardWarnings{};
    uintptr_t m_image{}, m_imageEnd{};
};
} // namespace Coop::Native
