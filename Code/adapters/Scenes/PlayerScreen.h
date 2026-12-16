#pragma once
#include <Functions/Screen.h>
#include <scenes/ScenePort.h>
#include <scripts/ScriptCallbacks.h>

namespace Coop::Native
{
class ActorCopies;
[[nodiscard]] ScreenImages ReadScreenImages();

class PlayerScreen final : public ScenePort
{
  public:
    using Input = std::shared_ptr<ScriptGate> (*)();
    PlayerScreen(ActorCopies& aActors, Input aInput, uint32_t (*aEnabled)(uint32_t))
        : m_actors(aActors), m_input(aInput), m_enabled(aEnabled)
    {
    }
    [[nodiscard]] ScreenView Read() const override;
    [[nodiscard]] ScreenImages Images() const override;
    [[nodiscard]] ScenePlayer Stage(const Location& aHost) const override;
    [[nodiscard]] std::optional<PackageSlot> StartPackage(uint32_t aForm) override;
    void EndPackage(PackageSlot aSlot) override;
    bool Play(const ScreenEffect& aEffect, const SceneTarget* apTarget) override;
    bool Open(const ScreenQuestion& aBox) override;
    [[nodiscard]] std::optional<ScreenAnswer> Poll() override;
    void Close(ActionId aId) override;
    void Resume(WaitingStack aStack, int32_t aAnswer) override;

  private:
    class Choice;
    ActorCopies& m_actors;
    Input m_input;
    uint32_t (*m_enabled)(uint32_t);
    Choice* m_choice{}; // One intrusive reference, including while Skyrim calls back.
};
} // namespace Coop::Native
