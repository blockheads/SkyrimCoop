#pragma once
#include <crime/CrimeTypes.h>

namespace Coop
{
struct CrimeCallbacks
{
    virtual ~CrimeCallbacks() = default;
    virtual void Alarm(Offence aAlarm) = 0;
    virtual void Report(BountyLine aLine) = 0;
    virtual void Confiscate(Confiscation aOrder) = 0;
    virtual void Paid(FinePaid aFine) = 0;
    virtual void Served(ServedTime aSentence) = 0;
    [[nodiscard]] static WitnessDecision JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel);
    [[nodiscard]] static bool Grudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
    [[nodiscard]] static bool TheftAlarm(bool aCreated, bool aSameCell, bool aAllowed, bool aOwnerLoaded);
};
} // namespace Coop
