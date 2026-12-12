#pragma once
#include <Misc/ScriptJobs.h>
#include <ScopedSet.h>
#include <TESObjectREFR.h>

namespace Coop::Native
{
// 55744 runs the immediate cast on this thread. The script dispatcher can retarget
// the job before the call, so compare the handles at the launch or add itself.
class ScriptCast
{
  public:
    explicit ScriptCast(const GuestScripts::DelayFunctor* apJob)
        : m_scope(s_job, reinterpret_cast<const ScriptCastFunctor*>(apJob))
    {
    }

    [[nodiscard]] static bool Matches(const TESObjectREFR* apSource, const void* apSpell,
                                      const TESObjectREFR* apTarget = nullptr)
    {
        return s_job && apSource && apSpell && s_job->spell == apSpell &&
               TESObjectREFR::FormIdByHandle(s_job->source) == apSource->formID &&
               (!apTarget || TESObjectREFR::FormIdByHandle(s_job->target) == apTarget->formID) &&
               (!s_job->blame || !TESObjectREFR::FormIdByHandle(s_job->blame));
    }

  private:
    inline static thread_local const ScriptCastFunctor* s_job{};
    ScopedSet<const ScriptCastFunctor*> m_scope;
};
} // namespace Coop::Native
