#include <copy/Holds/Hold.h>

#include <copy/Holds/HoldService.h>

Hold::Hold(std::shared_ptr<Record> apRecord) noexcept
    : m_pRecord(std::move(apRecord))
{
    ++m_pRecord->Guards;
}

Hold::State Hold::GetState() const noexcept
{
    return m_pRecord ? m_pRecord->Current : State::kEnded;
}

uint8_t Hold::Refusal() const noexcept
{
    return m_pRecord ? m_pRecord->Asked.Reason : 0;
}

Hold Hold::Share() const noexcept
{
    return m_pRecord ? Hold(m_pRecord) : Hold();
}

void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    if (--m_pRecord->Guards == 0 && m_pRecord->pHolds && m_pRecord->Current == State::kHeld)
        m_pRecord->pHolds->Release(*m_pRecord);
    m_pRecord.reset();
}
