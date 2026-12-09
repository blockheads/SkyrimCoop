// A copy's speech: it says only its owner's lines, none its own game picks.
#include <Actor.h>
#include <ActorExtension.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Functions/Misc.h>
#include <Hooks/Sides.h>

struct DialogueItem;
struct SubtitleManager;

namespace
{
// AIProcess::ProcessResponse (39643), its talking actor's. Another player's copy answers nothing here.
// The engine passes a fifth argument (a byte it hands on to the response's processing); dropping it left
// the original reading an uninitialized stack slot.
struct ProcessResponse : Hooks::OnCopy<39643>
{
    static uint64_t Hook(void* apThis, DialogueItem* apVoice, CopyRef aTalking, Actor* apTalkedTo, bool aUnk)
    {
        if (ExtensionOf(*aTalking.Get())->IsPlayer())
            return 0;
        return Real(apThis, apVoice, aTalking.Get(), apTalkedTo, aUnk);
    }
};

// Character::SpeakSound (37542): no voice for a line its game picks (its owner's come past this hook: NotifyDialogue).
struct SpeakSound : Hooks::OnCopy<37542>
{
    static float Hook(CopyRef aCopy, const char* apName, uint32_t*, uint32_t, uint32_t, uint32_t, uint64_t, uint64_t,
                      uint64_t, bool, uint64_t, bool, bool, bool)
    {
        spdlog::debug("Voice: {:X} (copy, refused) says {}", aCopy->formID, apName ? apName : "");
        return -1.f;
    }
};

// SubtitleManager::ShowSubtitle (52626): a copy shows only its owner's subtitles (DialogueCalls::ShowSubtitle, past
// this hook).
struct ShowSubtitleLine : Hooks::OnCopy<52626>
{
    static void Hook(SubtitleManager*, CopyRef, const char*, bool) {}
};

Hooks::Initializer s_copySpeechHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<ShowSubtitleLine>();
    Hooks::Install<ProcessResponse>();
    Hooks::Install<SpeakSound>();
});
} // namespace
