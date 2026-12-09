#include <copy/Holds/Hold.h>

#include <copy/Holds/HoldService.h>

Hold::Hold(std::shared_ptr<Record> apRecord) noexcept
    : m_pRecord(std::move(apRecord))
{
    m_pRecord->Kept = true;
}

Hold::State Hold::GetState() const noexcept
{
    return m_pRecord ? m_pRecord->Current : State::kEnded;
}

uint8_t Hold::Refusal() const noexcept
{
    return m_pRecord ? m_pRecord->Asked.Reason : 0;
}

bool Hold::Is(const Payloads::Hold& acHeard) const noexcept
{
    return m_pRecord && m_pRecord->Asked.Kind == acHeard.Kind && m_pRecord->Asked.ForId == acHeard.ForId && m_pRecord->Asked.Tick == acHeard.Tick;
}

void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    m_pRecord->Kept = false;
    if (m_pRecord->pHolds && m_pRecord->Current == State::kHeld)
        m_pRecord->pHolds->Release(*m_pRecord);
    m_pRecord.reset();
}
