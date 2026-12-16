#pragma once
#include <copy/CopyTypes.h>
#include <crime/CrimeCallbacks.h>
#include <memory>

namespace Coop
{
struct CrimePort
{
    virtual ~CrimePort() = default;
    virtual void Publish(std::shared_ptr<CrimeCallbacks> aInput, const CopyView& aView) = 0;
    virtual void Clear(const CrimeCallbacks& aInput) = 0;
    virtual void Maintain(ActorLife aCopy, bool aChanged, bool aDetect) = 0;
    [[nodiscard]] virtual PartyCrime Read() const = 0;
    virtual void Apply(const PartyCrime& aPrevious, const PartyCrime& aCurrent) = 0;
    virtual void Show(BountyLine aLine) = 0;
    virtual void Caught(uint32_t aOpening) = 0;
    // False while the skills block is unavailable. Retry only before the native call.
    [[nodiscard]] virtual bool LoseProgress(int32_t aBounty) = 0;
    virtual void FailedDeposit(const HolderTarget& aTarget, const Quantity& aDue) = 0;
    virtual void Steal(const Theft& aDeed) = 0;
    virtual void Pickpocket(ActorLife aPlayer, ActorLife aVictim) = 0;
    [[nodiscard]] virtual bool TryLock(ActorLife aPlayer, uint32_t aLock) = 0;
};
} // namespace Coop
