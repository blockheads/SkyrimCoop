#pragma once
#include <Values/Holder.h>
#include <Values/ScriptActions.h>
#include <Values/WorldSave.h>
#include <atomic>
#include <mutex>
#include <party/RewardTypes.h>
#include <scripts/ScriptTypes.h>
#include <scripts/SightCallbacks.h>
#include <set>
#include <span>

namespace Coop
{
// One world. The lock protects only invocation records and value posts. Never call the VM under it.
class ScriptCallbacks
{
  public:
    SightCallbacks sight;
    // Frame thread only. Progress posts between frames and Scripts submits on the next update.
    std::optional<ScriptFieldUpdate> pendingFields;
    ScriptCheckpoint checkpoint;
    std::atomic<uint64_t> refusedFields;
    explicit ScriptCallbacks(ScriptView aView, std::vector<uint32_t> aLearned = {});
    [[nodiscard]] std::shared_ptr<const ScriptView> View() const;
    void Publish(ScriptView aView);
    void Changed()
    {
        ++m_revision;
    }
    [[nodiscard]] uint64_t Revision() const
    {
        return m_revision.load();
    }
    [[nodiscard]] std::optional<ScriptCause> Event(ScriptEvent aEvent, std::optional<ScriptCause> aParent);
    void Query(uintptr_t aQuery, std::optional<ScriptCause> aParent, uint64_t aSelf,
               std::span<const uint32_t> aArguments, std::string_view aName = {});
    void Discard(uintptr_t aQuery);
    void Start(uintptr_t aQuery, uintptr_t aStack);
    void End(uintptr_t aStack);
    [[nodiscard]] ScriptPost WaitForGift(WaitingStack aStack, const ScriptCause& aCause, uint32_t aProvider,
                                          GiftOffer aOffer);
    [[nodiscard]] ScriptPost WaitForStat(WaitingStack aStack, const ScriptCause& aCause, PlayerStat aCall);
    [[nodiscard]] ScriptPost WaitForPlacement(WaitingStack aStack, ScriptPlace aRequest);
    [[nodiscard]] bool DisablePlaced(WaitingStack aStack, uint32_t aForm);
    [[nodiscard]] std::optional<ScriptCause> Stack(uintptr_t aStack) const;
    [[nodiscard]] bool SamePlayer(uintptr_t aStack, uint32_t aLeft, uint32_t aRight) const;
    [[nodiscard]] ScriptInvocation Native(uintptr_t aStack, uint64_t aCaller, uint32_t aQuest = 0) const;
    [[nodiscard]] static const ScriptMember* Character(const ScriptView& aView, const ScriptCause& aCause);
    void Registered(uint64_t aHandle, TimerChange aChange, const ScriptCause& aCause);
    void Queue(uintptr_t aFunctor, std::optional<DelayedScript> aJob);
    [[nodiscard]] std::optional<DelayedScript> Run(uintptr_t aFunctor, uint32_t aStack);
    void CompleteItem(const DelayedScript& aJob, ScriptItemRun aRun);
    void Dress(const NativePlan& aPlan);
    void RememberSeller(uintptr_t aStack, PlayerId aSeller);
    [[nodiscard]] uint32_t Race(ActorLife aOwner, uint32_t aBeast, uint32_t aCurrent, uint32_t aRequested);
    [[nodiscard]] ScriptStatus PersonalStatus() const;
    [[nodiscard]] bool BodyQuest(uint64_t aHandle) const;
    [[nodiscard]] std::vector<uint32_t> BodyQuests() const;
    [[nodiscard]] bool InvokeBody(const ScriptCause& aCause, const BodyMethod& aMethod,
                                  std::optional<BodyDrop> aProblem = {});
    void Dropped(BodyDrop aReason);
    [[nodiscard]] uint32_t TakeWarnings();
    [[nodiscard]] std::vector<BodyCall> DrainBodies();
    void RequestStage(const ScriptCause& aCause, uint32_t aOrigin, uint32_t aQuest, uint32_t aStage);
    void Granted(ScriptGrant aGrant);
    [[nodiscard]] std::vector<ScriptGrant> DrainGrants();
    void Removed(const ScriptCause& aCause, ItemId aItem, uint32_t aCount, WatchedItem aWatch = {});
    void Open(const ScriptCause& aCause, NativeTask aTask, uint32_t aTarget);
    // A requested save, private join capture or departure may interrupt a picker. Routine publication must not.
    void InterruptGifts();
    [[nodiscard]] bool SavePending() const;
    void RequestGiftClose();
    // Consume a manual request on the next capture. Discard it if anything else prevents the save.
    [[nodiscard]] bool PreparePublication(bool aReady);
    [[nodiscard]] std::vector<ScriptAction> Drain();

  private:
    friend class Scripts;
    [[nodiscard]] std::vector<ScriptPlace> DrainPlacements();
    [[nodiscard]] std::optional<WaitingStack> FinishPlacement(const ScriptPlaced& aReply, ObjectAddress aLocal);
    [[nodiscard]] std::map<uint64_t, WaitingStack> ClosePlacements(bool aReplaced);
    struct Timer
    {
        ScriptCause cause;
        bool once{};
    };
    std::atomic<std::shared_ptr<const ScriptView>> m_view;
    std::atomic<uint64_t> m_revision;
    // Leaf lock. SendEvent can already hold Skyrim's world lock. No VM, engine or other lock under this one.
    mutable std::mutex m_lock;
    struct StackState
    {
        ScriptCause cause;
        PlayerId seller{};
    };
    [[nodiscard]] std::optional<ScriptCause> TakeTimer(uint64_t aHandle, UpdateEvent aEvent);
    std::map<uintptr_t, ScriptCause> m_queries;
    std::map<uintptr_t, StackState> m_stacks;
    std::map<uintptr_t, DelayedScript> m_jobs;
    std::map<std::pair<uint64_t, UpdateEvent>, Timer> m_timers;
    ShapeChange m_shift;
    const std::set<uint32_t> m_bodyQuests; // From local records only, fixed for the life of the world.
    std::array<std::atomic<uint64_t>, kBodyDropNames.size()> m_dropped{};
    std::atomic<uint32_t> m_warnings;
    std::vector<BodyCall> m_bodies;
    std::vector<ScriptGrant> m_grants;
    std::vector<ScriptAction> m_pending;
    enum class GiftStep : uint8_t
    {
        Pending,
        Showing,
        Interrupted,
        Closed,
        Abandoned
    };
    struct GiftWait
    {
        WaitingStack stack;
        GiftOffer offer;
        uint32_t form{};
        GiftStep step{};
        int32_t value{};
    };
    std::map<PlayerId, GiftWait> m_gifts;
    uint64_t m_saveThrough{}; // A delayed save may close only the gift windows that existed at the press.
    [[nodiscard]] bool PendingWork() const; // under m_lock, excluding gift windows
    void CloseGiftsThrough(uint64_t aTicket);
    struct StatWait
    {
        WaitingStack stack;
        PlayerId owner{};
        PlayerStat call;
        std::optional<uint64_t> sent;
        std::optional<int32_t> answer;
    };
    std::vector<StatWait> m_stats;
    std::vector<ScriptPlace> m_places;
    struct ReturnedMarker
    {
        WaitingStack stack;
        ActorLife player;
        uint32_t form{};
    };
    std::map<uint64_t, ReturnedMarker> m_returned;
    std::map<uint64_t, WaitingStack> m_placing;
    uint64_t m_ticket{};
    std::optional<ScriptPost> m_closed;
};

class SceneCallbacks;
struct QueuedMove;
struct GuestMove;
struct ScriptGate
{
    virtual ~ScriptGate() = default;
    virtual void ScriptMove(const QueuedMove& aMove, bool aParty) = 0;
    virtual void MoveGuest(const GuestMove& aMove) = 0;
    virtual void MoveNpc(const NpcMove& aMove) = 0;
    virtual void CastWeather(const WeatherSpell& aSpell) = 0;
    [[nodiscard]] virtual bool CanAct() const noexcept = 0;
    std::atomic<std::shared_ptr<ScriptCallbacks>> scripts;
    std::atomic<std::shared_ptr<SceneCallbacks>> screens;
    virtual void PlayedSubgraph(uint32_t aHandle, std::string aName, const ScriptCause& aCause) = 0;
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> ActiveScripts() const
    {
        return CanAct() ? scripts.load() : nullptr;
    }
};
} // namespace Coop
