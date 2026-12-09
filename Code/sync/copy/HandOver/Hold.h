#pragma once

#include <cstdint>
#include <memory>

struct HoldService;

// A guard over a hold (HoldService::Ask): the host's word that nobody else holds the actors an action of this game's
// actor named. It knows nothing of what is done under it; the hold is released when its last guard is dropped.
class Hold
{
public:
    enum class State : uint8_t
    {
        kPending, // the host's word not heard: what began plays on
        kHeld,
        kRefused, // undo what began
        kEnded,   // released, ended by the host, or never asked (no session, a repeat)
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

    [[nodiscard]] State GetState() const noexcept;
    // A refusal's reason (Payloads::Hold::Refusal).
    [[nodiscard]] uint8_t Refusal() const noexcept;
    // Another guard over the same hold, for what needs it longer (a ragdoll still falling).
    [[nodiscard]] Hold Share() const noexcept;

private:
    friend struct HoldService;
    struct Record; // HoldService.h
    explicit Hold(std::shared_ptr<Record> apRecord) noexcept;
    void Drop() noexcept;

    std::shared_ptr<Record> m_pRecord;
};
