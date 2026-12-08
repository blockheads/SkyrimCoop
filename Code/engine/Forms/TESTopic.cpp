#include <Forms/TESTopic.h>

#include <VersionDb.h>
#include <Functions/Forms.h>

TESTopicInfo* TESTopic::LineFor(TESObjectREFR* apSpeaker, TESObjectREFR* apPlayer) noexcept
{
    ENGINE_FUNCTION(s_lineFor, 25544);
    bool out = false;
    return s_lineFor(this, &out, apSpeaker, apPlayer, false, nullptr, nullptr);
}
