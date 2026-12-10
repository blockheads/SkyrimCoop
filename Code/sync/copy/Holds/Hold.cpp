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

void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    m_pRecord->Kept = false;
    if (m_pRecord->pHolds && m_pRecord->Current == State::kHeld)
        m_pRecord->pHolds->Release(*m_pRecord);
    m_pRecord.reset();
}
