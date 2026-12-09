#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

struct HoldService;

// The guard over a hold (HoldService::Borrow, Adopt): an action of this game's actor on actors it does not own,
// begun at once. While held nobody else holds its members, a member's copy killed here is dead on every game, and
// its ragdoll is this game's. Letting it go gives its members back, once such a ragdoll rests: nothing else to do.
class Hold
{
public:
    // An actor the hold names.
    struct Target
    {
        uint32_t SessionId{};
        bool Take{}; // this game's while held (a horse); else locked, its owner's still (a kill move's two)
    };
    enum class State : uint8_t
    {
        kPending, // the host's word not heard: what began plays on
        kHeld,
        kRefused, // undo what began
        kEnded,   // given back, ended by the host, or never asked (no session, or a repeat)
    };

    Hold() noexcept = default;
    ~Hold() noexcept { Drop(); }
    Hold(Hold&& aOther) noexcept = default;
    Hold& operator=(Hold&& aOther) noexcept
    {
        if (this != &aOther)
        {
            Drop();
            m_pRecord = std::move(aOther.m_pRecord);
        }
        return *this;
    }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;

    [[nodiscard]] State GetState() const noexcept { return m_pRecord ? m_pRecord->Current : State::kEnded; }
    // A refusal's reason (Payloads::Hold::Refusal).
    [[nodiscard]] uint8_t Refusal() const noexcept { return m_pRecord ? m_pRecord->Reason : 0; }
    // Held, and every member to take is this game's.
    [[nodiscard]] bool Taken() const noexcept { return m_pRecord && m_pRecord->Current == State::kHeld && m_pRecord->Taken; }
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
            m_pRecord->In = Phase::kEnding;
        m_pRecord.reset();
    }

private:
    friend struct HoldService;
    // A member as this game holds it.
    struct Member : Target
    {
        bool Took{};      // a copy here until the hold: given up again as it ends
        bool Killed{};    // its copy died here: the host told, its ragdoll this game's
        uint64_t Since{}; // its graph updates recorded as the hold was let go
    };
    // Who has it: its feature, nobody yet (granted unasked), nobody any more (to end once it can), the host (asked to end).
    enum class Phase : uint8_t
    {
        kKept,
        kUnasked,
        kLetGo,
        kEnding,
    };
    struct Record
    {
        HoldService* pHolds{}; // null once the service is gone
        uint8_t Kind{};
        uint32_t ForId{};
        uint64_t Tick{};
        std::vector<Member> Members;
        uint32_t HoldId{};
        Hold::State Current{};
        Phase In{};
        uint8_t Reason{};
        bool Taken{};
        uint64_t LetGoAt{};
        bool Waited{}; // an update has passed since it was let go
        std::function<void()> Before;
    };
    explicit Hold(std::shared_ptr<Record> apRecord) noexcept
        : m_pRecord(std::move(apRecord))
    {
    }
    void Drop() noexcept;

    std::shared_ptr<Record> m_pRecord;
};
