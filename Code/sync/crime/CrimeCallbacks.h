#pragma once
#include <crime/CrimeTypes.h>
#include <map>
#include <mutex>

namespace Coop
{
struct CrimeCallbacks
{
    virtual ~CrimeCallbacks() = default;
    virtual void Changed() = 0;
    virtual void Alarm(Offence aAlarm) = 0;
    virtual void Report(BountyLine aLine) = 0;
    virtual void Confiscate(Confiscation aOrder) = 0;
    virtual void Paid(FinePaid aFine) = 0;
    virtual void Served(JailSentence aSentence) = 0;
    // The two opaque tokens are compared only, and only inside one world's callbacks.
    // Each worker assignment supersedes that process's pending record.
    void Assign(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness, bool aNpc, int32_t aLevel,
                ActorLife aDoer = {});
    [[nodiscard]] PendingWitness Pending(uintptr_t aProcess, uintptr_t aCrime, uint32_t aWitness) const;
    void Resolved(uintptr_t aProcess, uintptr_t aCrime);
    [[nodiscard]] static Accusation Violence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim);
    [[nodiscard]] static WarningTarget Warning(bool aPlayerSlot, bool aThief, bool aDeparted);
    [[nodiscard]] static bool Grudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
    [[nodiscard]] static std::optional<TheftTarget> TheftAlarm(TheftTarget aItem, bool aCreated, bool aSameCell,
                                                               uint32_t aKeeper);

  private:
    struct Finding
    {
        uintptr_t crime{};
        uint32_t witness{};
        PendingWitness finding;
    };
    mutable std::mutex m_mutex;
    std::map<uintptr_t, Finding> m_pending;
};
} // namespace Coop
