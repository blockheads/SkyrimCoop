#pragma once
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Misc.h>
#include <Functions/Papyrus.h>
#include <party/RewardPort.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/ScriptPort.h>

namespace Coop::Native
{
class ActorCopies;

// Borrowed for the synchronous call only. Consumers queue the value, never this pointer.
[[nodiscard]] const ScriptCause* ActiveScript() noexcept;

class Dispatch final : public ScriptPort, public RewardPort
{
  public:
    using Input = std::shared_ptr<ScriptGate> (*)();
    using Read = std::optional<CharacterSheet> (*)();
    Dispatch(ActorCopies& aActors, Input aInput, Read aRead) : m_actors(aActors), m_input(aInput), m_read(aRead)
    {
    }
    void Initialize();
    bool Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aCompleted) override;
    std::optional<CharacterSheet> ReadSheet() override
    {
        return Active() ? m_read() : std::nullopt;
    }
    [[nodiscard]] uint32_t Handle(const ActorKey& aCopy) override;
    void Hear(const ScriptCause& aCause, ItemId aItem, int32_t aChange) override;
    bool Show(const ScriptMenu& aMenu, const ActorKey& aTarget) override;

    void Event(void* apVm, uint64_t aHandle, const BSFixedString& aEvent, void* apArgs, const void* apSender,
               Engine::SignatureOf<104800>* apReal);
    void Query(void* apQuery, const BSScript::Variable* apSelf, const BSScript::Arguments* apArgs);
    void Discard(const void* apQuery);
    void Start(const void* apQuery, BSScript::Stack* apStack);
    void End(BSScript::Stack* apStack);
    bool Equal(BSScript::CodeTasklet* apTask, BSScript::Variable* apLeft, BSScript::Variable* apRight);
    BSScript::CallResult Call(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                              BSScript::IVirtualMachine* apVm, bool aFlag, Engine::SignatureOf<104651>* apReal);
    bool Queue(void* apVm, GuestScripts::DelayFunctor** appJob, Engine::SignatureOf<53954>* apReal);
    BSScript::Variable* CastSpell(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult,
                                  Engine::SignatureOf<55744>* apReal);
    BSScript::Variable* Add(AddItemFunctor* apJob, BSScript::Variable* apResult, Engine::SignatureOf<56095>* apReal);
    BSScript::Variable* Remove(RemoveItemFunctor* apJob, BSScript::Variable* apResult,
                               Engine::SignatureOf<56098>* apReal);
    bool Condition(const TESConditionItem* apItem, ConditionCheckParams& aParams, Engine::SignatureOf<29924>* apReal);

  private:
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> Active() const;
    [[nodiscard]] uint32_t CastTarget(const ScriptView& aView, ScriptCause& aCause, uint32_t aSource) const;
    [[nodiscard]] std::optional<ScriptCause> Parent(const ScriptCallbacks& aCalls) const;
    [[nodiscard]] static int32_t Bribe(Actor& aNpc, Actor& aActor);
    ActorCopies& m_actors;
    Input m_input;
    Read m_read;
    uintptr_t m_image{}, m_imageEnd{};
};
} // namespace Coop::Native
