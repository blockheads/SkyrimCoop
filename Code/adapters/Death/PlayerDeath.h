#pragma once
#include <death/DeathPort.h>

struct ActiveEffect;
struct Actor;
struct BSInputEnableManager;
struct BSString;
struct NiAVObject;
struct PlayerCharacter;
struct TESObjectREFR;

namespace Coop::Native
{
class ActorCopies;

class PlayerDeath final : public DeathPort
{
  public:
    using ToggleControls = void (*)(BSInputEnableManager*, uint32_t, bool);
    using Kill = bool (*)(const ActorKey&);
    using Dismount = void (*)(uint32_t);
    PlayerDeath(ActorCopies& aCopies, ToggleControls aToggle, Kill aKill, Dismount aDismount)
        : m_copies(aCopies), m_toggle(aToggle), m_kill(aKill), m_dismount(aDismount)
    {
    }

    void HoldReload(bool aHold) override;
    [[nodiscard]] std::optional<DeathObservation> Observe() const override;
    [[nodiscard]] uint32_t DeathControls() const override;
    [[nodiscard]] uint32_t MovementControl() const override;
    [[nodiscard]] uint32_t EnabledControls() const override;
    void Toggle(uint32_t aFlags, bool aEnable) override;
    [[nodiscard]] std::optional<Destination> Position(const ActorKey* apCopy) const override;
    [[nodiscard]] bool Watch(const ActorKey& aTarget) override;
    void ClearWatch(bool aReplaced) override;
    void KeepOutside() override;
    [[nodiscard]] bool RestoreDeath() override;
    [[nodiscard]] bool Revive() override;
    [[nodiscard]] bool RemoveRagdoll() override;
    [[nodiscard]] bool ShowDeath(const ActorKey& aCopy, bool aLive) override;
    void HideBody(bool aHidden) override;
    [[nodiscard]] bool Commands(const ActorKey& aCopy) const override;
    void ReturnCaster(const ActorKey& aCopy, ActorLife aNext) override;
    void Dismiss(const ActorKey* apCopy) override;

    [[nodiscard]] bool Player(const Actor* apActor) const;
    [[nodiscard]] static Actor* SummonCaster(const ActiveEffect* apEffect);
    [[nodiscard]] static bool Reviving(const Actor* apActor);
    [[nodiscard]] ActorLife Killer(const Actor* apActor) const;
    [[nodiscard]] std::optional<float> BodyWeight(const NiAVObject* apRoot) const;
    [[nodiscard]] Actor* Copy(TESObjectREFR* apTarget) const;
    static bool DragText(BSString* apText);
    [[nodiscard]] bool Activated(TESObjectREFR* apTarget, TESObjectREFR* apUser) const;
    static void DisableHeldCollision(Actor& aActor);
    static void OnShow(PlayerCharacter* apPlayer);

  private:
    [[nodiscard]] static bool HasCommands(Actor& aCaster);
    ActorCopies& m_copies;
    ToggleControls m_toggle;
    Kill m_kill;
    Dismount m_dismount;
    std::optional<uint64_t> m_reloadTime;
};
} // namespace Coop::Native
