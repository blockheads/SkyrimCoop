#pragma once
#include <kill_moves/PairTypes.h>
#include <kill_moves/rules/Selection.h>
#include <memory>
#include <variant>

namespace Coop
{
using PairReport = std::variant<SelectedSwing, OrdinaryHit, PairEnded, QueuedKill, KillDelivery, CancelKill>;

// Retain this world's inbox across engine calls. It owns no game, session or native object.
struct PairCallbacks
{
    virtual ~PairCallbacks() = default;
    [[nodiscard]] virtual std::shared_ptr<const PairView> Read() const = 0;
    virtual void Detach() = 0;

    [[nodiscard]] static bool Refuses(bool aCopy, uint32_t aAction);
    [[nodiscard]] bool Select(const SelectedSwing& aPick, PairSource aSource, bool aCanAct);
    // Why Select sent no request for this pick, for the log.
    [[nodiscard]] PickRefusal Refusal(const SelectedSwing& aPick) const;
    void Hit(ActorLife aAttacker, uint64_t aSwing);
    [[nodiscard]] bool Protected(ActorLife aVictim) const;
    [[nodiscard]] bool OwnsGraph(const ActorKey& aActor) const;
    [[nodiscard]] bool Suppress(const Contact& aContact) const;
    [[nodiscard]] bool Reaches(const ClipBlow& aSignal) const;
    [[nodiscard]] bool Eligible(const PairEligibility& aActor) const;
    [[nodiscard]] KillPermission Queued(const QueuedKill& aTask);
    [[nodiscard]] bool Permitted(const QueuedKill& aTask) const;
    void Delivered(KillDelivery aDelivery);
    void Cancelled(CancelKill aJob);
    void Ended(PairEnded aEnd);

  private:
    // Borrow only for the immediate ownership comparison. No nested callbacks.
    [[nodiscard]] virtual const PairView* Published() const = 0;
    virtual bool Post(PairReport aReport) = 0;
};
} // namespace Coop
