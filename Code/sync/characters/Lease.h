#pragma once

#include <core/OwnedActor.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

struct ClaimService;

// An action of this game's actor on actors it does not own, begun at once and claimed from the host
// (ClaimService::Borrow). Whoever began it keeps the lease and reads its state; letting it go gives its members back.
class Lease
{
public:
    // An actor the action is on.
    struct Target
    {
        uint32_t SessionId{};
        bool Take{};            // this game's while held (an NPC); else locked, its owner's still (a player)
        bool DeathOnGiveBack{}; // taken: its death goes back with it
    };
    enum class State : uint8_t
    {
        kPending, // the host's word not heard: what began plays on
        kHeld,
        kRefused, // undo what began
        kEnded,   // given back, or never asked (no session)
    };

    Lease() noexcept = default;
    ~Lease() noexcept { Drop(); }
    Lease(Lease&& aOther) noexcept = default;
    Lease& operator=(Lease&& aOther) noexcept
    {
        if (this != &aOther)
        {
            Drop();
            m_pRecord = std::move(aOther.m_pRecord);
        }
        return *this;
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;

    [[nodiscard]] State GetState() const noexcept { return m_pRecord ? m_pRecord->Current : State::kEnded; }
    // A refusal's reason (Payloads::Claim::Refusal).
    [[nodiscard]] uint8_t Refusal() const noexcept { return m_pRecord ? m_pRecord->Reason : 0; }
    // Held, and every member to take is this game's.
    [[nodiscard]] bool Taken() const noexcept { return m_pRecord && m_pRecord->Current == State::kHeld && m_pRecord->Taken; }
    // A taken member, this game's while the lease is held.
    [[nodiscard]] std::optional<OwnedActor> Member(uint32_t aSessionId) const noexcept;
    // What its taken members go back with.
    void Killed(bool aKilled) noexcept
    {
        if (m_pRecord)
            m_pRecord->Killed = aKilled;
    }

private:
    friend struct ClaimService;
    struct Record
    {
        ClaimService* pClaims{}; // null once the service is gone
        uint8_t Kind{};
        uint32_t ForId{};
        uint64_t Tick{};
        std::vector<Target> Targets;
        uint32_t ClaimId{};
        Lease::State Current{};
        uint8_t Reason{};
        bool Taken{};
        bool Killed{};
        bool Dropped{};   // let go before the host's word: given back when held
        bool Returning{}; // given back, the host's word not heard yet
    };
    explicit Lease(std::shared_ptr<Record> apRecord) noexcept
        : m_pRecord(std::move(apRecord))
    {
    }
    void Drop() noexcept;

    std::shared_ptr<Record> m_pRecord;
};
