#include "Misc/SubtitleManager.h"

#include <dialogue/SubtitleEvent.h>

#include <TESObjectREFR.h>
#include <Actor.h>
#include <ActorExtension.h>

#include <Forms/TESTopicInfo.h>
#include <Misc/BSFixedString.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <RTTI.h>
#include <core/World.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Misc.h>
#include <DialogueCalls.h>

namespace
{
// SubtitleManager::ShowSubtitle (52626): an NPC's line is sent; a copy's is Copy/Speech.cpp's.
struct ShowSubtitleLine : Hooks::OnNotCopy<52626>
{
    static void Hook(SubtitleManager* apThis, TESObjectREFR* apSpeaker, const char* apSubtitleText, bool aForceDisplay)
    {
        Actor* pActor = Cast<Actor>(apSpeaker);
        if (apSubtitleText && pActor && !ExtensionOf(*pActor)->IsPlayer())
            World::Post(SubtitleEvent(apSpeaker->formID, apSubtitleText, aForceDisplay));
        Real(apThis, apSpeaker, apSubtitleText, aForceDisplay);
    }

    // Skyrim's own subtitle, past this hook: another game's line (SubtitleManager::ShowSubtitle).
    static void Plain(SubtitleManager* apThis, TESObjectREFR* apSpeaker, const char* apSubtitleText, bool aForceDisplay)
    {
        Real(apThis, apSpeaker, apSubtitleText, aForceDisplay);
    }
};

Hooks::Initializer s_subtitleHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<ShowSubtitleLine>();
    });
} // namespace

void DialogueCalls::ShowSubtitle(SubtitleManager& aManager, TESObjectREFR* apSpeaker, const char* apSubtitleText, TESTopicInfo* /*apTopicInfo*/,
                                 bool aForceDisplay) noexcept
{
    ::ShowSubtitleLine::Plain(&aManager, apSpeaker, apSubtitleText, aForceDisplay);
}
