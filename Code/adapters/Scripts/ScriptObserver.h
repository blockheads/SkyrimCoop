#pragma once
#include <Misc/BSScript.h>
#include <atomic>
#include <scripts/ScriptTypes.h>

namespace Coop::Native
{
using ScriptObserver = void (*)(const ScriptView&, const NativePlan&, const NativeKind&, uint32_t, BSScript::IFunction&);
extern std::atomic<ScriptObserver> g_scriptObserver;
} // namespace Coop::Native
