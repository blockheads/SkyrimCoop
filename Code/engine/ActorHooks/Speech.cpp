// Actor's speech hooks: voice lines and dialogue responses.
#include <References.h>
#include <dialogue/DialogueEvent.h>
#include <dialogue/SpeakerUpdate.h>
#include <core/World.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <DialogueCalls.h>
#include <PlayerCharacter.h>

namespace
{
// Character::SpeakSound (37542): queues a line; returns when it ends (game seconds), -1 without a voice, which
// Actor::UpdateInDialogue (37541) takes as said: the menu's voice is ready and it takes a pick. A copy says only its
// owner's lines (Copy/Speech.cpp).
struct SpeakSound : Hooks::OnOwned<37542>
{
    static float Hook(OwnedRef aOwned, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
    {
        spdlog::debug("Voice: {:X} (local) says {}", aOwned->formID, apName ? apName : "");
        World::Post(DialogueEvent(aOwned->formID, apName));
        return Real(aOwned.Get(), apName, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    }

    // Skyrim's own line, past this hook: not told, and said by a copy too (Actor::SpeakSound, NotifyDialogue).
    static float Plain(Actor* apActor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
    {
        return Real(apActor, apName, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    }
};

// Actor::UpdateInDialogue (37541, vfunc 0x4C): SpeakerUpdate.h says why. DialogueBridge::ClearOrphaned ends it.
struct UpdateInDialogue : Hooks::Detour<37541>
{
    static bool Hook(Actor* apThis, void* apResponse, bool aUnused)
    {
        if (SpeakerUpdate::Skipped(apThis->currentProcess != nullptr, World::Get().GetTransport().IsOnline()))
            return false;
        return Real(apThis, apResponse, aUnused);
    }
};

Hooks::Initializer s_actorSpeechHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SpeakSound>();
        Hooks::Install<UpdateInDialogue>();
    });
} // namespace

void DialogueCalls::SpeakSound(Actor& aActor, const char* pFile)
{
    uint32_t handle[3]{};
    handle[0] = UINT32_MAX;
    ::SpeakSound::Plain(&aActor, pFile, handle, 0, 0x32, 0, 0, 0, 0, 0, 0, 0, 1, 1);
}
