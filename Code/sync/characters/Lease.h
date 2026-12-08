#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

struct ClaimService;

// The guard over a claim (ClaimService::Borrow, Adopt): an action of this game's actor on actors it does not own,
// begun at once. Whoever holds it reads its state; letting it go gives its members back.
class Lease
{
public:
    // An actor the claim names.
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
        kEnded,   // given back, ended by the host, or never asked (no session, or a repeat)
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
    // What its taken members go back with.
    void Killed(bool aKilled) noexcept
    {
        if (m_pRecord)
            m_pRecord->Killed = aKilled;
    }
    // The same action again while asked or held (a get-on the engine retries): the host tells the other games again.
    void AskAgain() const noexcept;
    // Let go as by dropping it, aBefore (the feature's own message) sent just before its first member goes back.
    void Return(std::function<void()> aBefore) && noexcept
    {
        if (m_pRecord)
            m_pRecord->Before = std::move(aBefore);
        Drop();
    }
    // Let go with nothing sent: the host ended the hold itself (a ride whose rider it removed).
    void Forget() && noexcept
    {
        if (m_pRecord)
            m_pRecord->Forgotten = true;
        m_pRecord.reset();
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
        bool Forgotten{}; // let go with nothing to send
        bool Unasked{};   // granted with no ask from this game, waiting for its feature to adopt it
        std::function<void()> Before;
    };
    explicit Lease(std::shared_ptr<Record> apRecord) noexcept
        : m_pRecord(std::move(apRecord))
    {
    }
    void Drop() noexcept;

    std::shared_ptr<Record> m_pRecord;
};
