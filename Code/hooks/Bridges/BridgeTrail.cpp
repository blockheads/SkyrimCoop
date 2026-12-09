#include <Bridges/BridgeTrail.h>

namespace
{
BridgeTrail::TRecord s_pRecord = nullptr;
} // namespace

void BridgeTrail::SetRecorder(TRecord apRecord) noexcept
{
    s_pRecord = apRecord;
}

void BridgeTrail::Record(const char* acpWhat, uint32_t aFormId, uint32_t aDetail) noexcept
{
    if (s_pRecord)
        s_pRecord(acpWhat, aFormId, aDetail);
}
