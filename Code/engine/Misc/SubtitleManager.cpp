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

SubtitleManager* SubtitleManager::Get() noexcept
{
    POINTER_SKYRIMSE(SubtitleManager*, s_singleton, 400443);
    return *s_singleton.Get();
}

namespace
{
struct ShowSubtitleLine : Hooks::Detour<52626>
{
    static void Hook(SubtitleManager* apThis, TESObjectREFR* apSpeaker, const char* apSubtitleText, bool aForceDisplay)
    {
        // spdlog::debug("Subtitle for actor {:X} (bool {}):\n\t{}", apSpeaker ? apSpeaker->formID : 0, aForceDisplay, apSubtitleText);

        Actor* pActor = Cast<Actor>(apSpeaker);
        if (apSubtitleText && pActor && pActor->GetExtension()->IsLocal() && !pActor->GetExtension()->IsPlayer())
            World::Post(SubtitleEvent(apSpeaker->formID, apSubtitleText, aForceDisplay));
        // A copy shows only its owner's subtitles (NotifySubtitle calls past this hook).
        if (pActor && pActor->GetExtension()->IsCopy())
            return;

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
