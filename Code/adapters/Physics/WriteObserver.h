#pragma once
#include <atomic>
#include <cstdint>
#include <physics/BodyTypes.h>

namespace Coop::Native
{
// Each body write Simulation::Apply carried out, by the body's form: the harness's body_trace (test builds).
using BodyWriteObserver = void (*)(uint32_t aForm, BodyWrite aWrite);
extern std::atomic<BodyWriteObserver> g_bodyWriteObserver;
} // namespace Coop::Native
