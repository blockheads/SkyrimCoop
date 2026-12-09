#pragma once

#include <cstdint>
#include <memory>

struct HoldService;
namespace Payloads
{
struct Hold;
}

// A guard over a hold (HoldService::Ask): the host's word that nobody else holds the actors an action of this game's
// actor named. It knows nothing of what is done under it; the hold is released when the guard is dropped.
class Hold
{
public:
    enum class State : uint8_t
    {
        kPending, // the host's word not heard: what began plays on
        kHeld,
        kRefused, // undo what began
        kEnded,   // released, ended by the host, or never asked (no session)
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
    // The hold a HoldEvent tells of is this one.
    [[nodiscard]] bool Is(const Payloads::Hold& acHeard) const noexcept;

private:
    friend struct HoldService;
    struct Record; // HoldService.h
    explicit Hold(std::shared_ptr<Record> apRecord) noexcept;
    void Drop() noexcept;

    std::shared_ptr<Record> m_pRecord;
};
