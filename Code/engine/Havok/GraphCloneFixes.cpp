#include <Havok/hkbNode.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Functions/Havok.h>

// coop_hkbEventsFromRangeModifier_CopyForClone (59723), the clone's copy constructor (cloneNode 59727): it never copies
// inputValue or lowerBound, so an unbound one keeps the allocation's bytes, different on each game, and decides the
// node's range events (docs/design/graph-input-replay.md, "The turn divergence"). Each clone takes its template's.
namespace
{
struct CopyForClone : Hooks::Detour<59723>
{
    static hkbEventsFromRangeModifier* Hook(hkbEventsFromRangeModifier* apClone, const hkbEventsFromRangeModifier* apTemplate)
    {
        hkbEventsFromRangeModifier* pClone = Real(apClone, apTemplate);
        if (pClone && apTemplate)
        {
            pClone->inputValue = apTemplate->inputValue;
            pClone->lowerBound = apTemplate->lowerBound;
        }
        return pClone;
    }
};

Hooks::Initializer s_copyForCloneHook([] { Hooks::Install<CopyForClone>(); });
} // namespace
