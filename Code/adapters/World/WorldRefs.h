#pragma once
#include <world/WorldPort.h>

struct Actor;
struct TESForm;
struct TESObjectREFR;
struct NiControllerSequence;
struct SetMotionTypeFunctor;
struct TESTrapHitEvent;
struct TrapData;

namespace Coop::Native
{
class ActorCopies;
class Reference;

// A handle is held through each engine call, including a call that deletes its target.
class HeldObject
{
  public:
    explicit HeldObject(ObjectAddress aAddress);
    HeldObject(const HeldObject&) = delete;
    HeldObject& operator=(const HeldObject&) = delete;
    ~HeldObject();
    [[nodiscard]] TESObjectREFR* Get() const&;
    TESObjectREFR* Get() const&& = delete;

  private:
    TESObjectREFR* m_ref{};
    uint32_t m_form{};
};

class WorldRefs final : public WorldPort
{
  public:
    using Recorded = uint32_t (*)(bool, uint32_t);
    using MoreDamage = bool (*)(float, float, float);
    WorldRefs(ActorCopies& aActors, Recorded aRecorded, MoreDamage aMore)
        : m_actors(aActors), m_recorded(aRecorded), m_more(aMore)
    {
    }
    std::vector<uint32_t> Attached() const override;
    std::optional<ObjectFacts> Inspect(uint32_t aForm) const override;
    std::string Pose(ObjectAddress aObject) const override;
    std::optional<ObjectAddress> Create(const ObjectReport& aObject) override;
    void Apply(ObjectAddress aObject, const ObjectReport& aReport, NativeEdit aEdit) override;
    PullResult Activate(ObjectAddress aObject, ActorLife aPlayer, bool aHere) override;
    void HarvestEvent(ObjectAddress aPlant, ActorLife aPlayer) override;
    bool Play(ObjectAddress aObject, const std::string& aEvent) override;
    bool Touch(ObjectAddress aTrap, const TrapTouch& aTouch) override;
    void Hit(ObjectAddress aTrap, const TrapBlow& aBlow) override;

    [[nodiscard]] static bool Physical(const TESObjectREFR* apRef);
    [[nodiscard]] static Activation Press(TESObjectREFR& aObject);
    [[nodiscard]] static float Health(const TESObjectREFR& aRef);
    [[nodiscard]] static ObjectAddress Spawned(uint32_t aHandle);
    [[nodiscard]] static ObjectDirty Motion(const SetMotionTypeFunctor& aJob);
    static void Finish(TESObjectREFR& aRef, NiControllerSequence& aTo, float aOffset);
    [[nodiscard]] static TrapTouch Contact(const TESTrapHitEvent& aEvent, bool aVectors);
    [[nodiscard]] static TrapBlow Blow(const TrapData& aData, ActorLife aVictim);

    inline static thread_local bool applying{};
    inline static thread_local bool activating{};
    inline static thread_local bool relaying{};

  private:
    [[nodiscard]] Reference Copy(ActorLife aPlayer);
    void Damage(TESObjectREFR& aRef, float aTarget) const;
    ActorCopies& m_actors;
    Recorded m_recorded;
    MoreDamage m_more;
};
} // namespace Coop::Native
