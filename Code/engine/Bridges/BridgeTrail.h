#pragma once

#include <cstdint>

// The bridges' record of each state-changing call, for crash reports: the plugin's Breadcrumbs::Record, set at
// start-up before any hook is installed (Plugin::InstallHooks). Unset, nothing is recorded.
namespace BridgeTrail
{
using TRecord = void (*)(const char* acpWhat, uint32_t aFormId, uint32_t aDetail) noexcept;
void SetRecorder(TRecord apRecord) noexcept;
// acpWhat must be a string literal. aDetail: a second form or value, when the call has one.
void Record(const char* acpWhat, uint32_t aFormId, uint32_t aDetail = 0) noexcept;
} // namespace BridgeTrail
