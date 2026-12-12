#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Dialogue.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const DialogueCallbacks*> s_calls;

struct CountItems : Detour<21435>
{
    static constexpr bool kRecorded = false;
    static bool Hook(TESObjectREFR* apSubject, TESForm* apItem, void* apOther, double* apResult)
    {
        if (const auto* calls = s_calls.load(); calls && calls->countGold(apSubject, apItem, apResult))
            return true;
        return Real(apSubject, apItem, apOther, apResult);
    }
};

struct ActivateNpc : Detour<24715>
{
    static bool Hook(TESForm* apBase, TESObjectREFR* apTarget, TESObjectREFR* apUser, uint8_t aFlag, TESForm* apObject,
                     int32_t aCount)
    {
        if (const auto* calls = s_calls.load(); calls && calls->activate(apTarget, apUser))
            return true;
        return Real(apBase, apTarget, apUser, aFlag, apObject, aCount);
    }
};

struct CanTalk : Detour<37469>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor)
    {
        const auto* calls = s_calls.load();
        return Real(apActor) && (!calls || !calls->otherPlayer(apActor));
    }
};

struct ProcessResponse : Detour<39643>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(void* apProcess, DialogueItem* apVoice, Actor* apTalking, Actor* apTarget, bool aFlag)
    {
        if (const auto* calls = s_calls.load(); calls && calls->otherPlayer(apTalking))
            return 0;
        return Real(apProcess, apVoice, apTalking, apTarget, aFlag);
    }
};

struct StartDialogue : Detour<37200>
{
    static bool Hook(Actor* apActor, bool aStart, bool aForced, TESTopicInfo* apInfo)
    {
        bool queued{};
        if (const auto* calls = s_calls.load(); aStart && calls && calls->start(apActor, aForced, apInfo, queued))
            return queued;
        return Real(apActor, aStart, aForced, apInfo);
    }
};

struct ShowMenu : Detour<52853>
{
    static uint64_t Hook(const char* apName)
    {
        const auto* calls = s_calls.load();
        return calls && calls->starting() ? 0 : Real(apName);
    }
};

struct TurnToSpeaker : Detour<40496>
{
    static void Hook(PlayerCharacter* apPlayer)
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->starting())
            Real(apPlayer);
    }
};

struct DialogueLook : Detour<40498>
{
    static constexpr bool kRecorded = false;
    static float Hook(PlayerCharacter* apPlayer)
    {
        if (const auto* calls = s_calls.load())
            return calls->lookAngle(apPlayer, &Real);
        return Real(apPlayer);
    }
};

struct BeginInfo : Detour<25616>
{
    static uint64_t Hook(TESTopicInfo* apInfo, int32_t aStage, uint32_t* apHandle, bool aAny)
    {
        if (const auto* calls = s_calls.load())
            return calls->begin(apInfo, aStage, apHandle, aAny, &Real);
        return Real(apInfo, aStage, apHandle, aAny);
    }
};

struct BuildTopics : Detour<35287>
{
    static uint64_t Hook(MenuTopicManager* apManager)
    {
        if (const auto* calls = s_calls.load())
            return calls->build(apManager, &Real);
        return Real(apManager);
    }
};

struct AddTopic : Detour<35303>
{
    static MenuTopicManager::Dialogue* Hook(MenuTopicManager* apManager, TESTopic* apTopic, void* apPrevious, bool aFront)
    {
        auto* result = Real(apManager, apTopic, apPrevious, aFront);
        if (const auto* calls = s_calls.load())
            calls->topic(apTopic);
        return result;
    }
};

struct ShowList : Detour<52857>
{
    static void Hook(bool aNew)
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->list())
            Real(aNew);
    }
};

struct VoiceReady : Detour<52858>
{
    static void Hook()
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->ready())
            Real();
    }
};

struct MenuClosed : Detour<35272>
{
    static uint32_t Hook(MenuTopicManager* apManager, const MenuOpenCloseEvent* apEvent, void* apSource)
    {
        if (const auto* calls = s_calls.load(); calls && calls->close(apManager, apEvent))
            return 0;
        return Real(apManager, apEvent, apSource);
    }
};

struct Pick : Detour<51509>
{
    static void Hook(const FxDelegateArgs* apArgs)
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->pick(apArgs))
            Real(apArgs);
    }
};

struct Skip : Detour<51508>
{
    static void Hook(const FxDelegateArgs* apArgs)
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->skip())
            Real(apArgs);
    }
};

struct Speak : Detour<37542>
{
    static float Hook(Actor* apActor, const char* apFile, uint32_t* apHandle, uint32_t a4, uint32_t a5, uint32_t a6,
                      uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
    {
        if (const auto* calls = s_calls.load(); calls && calls->voice(apActor, apFile))
            return -1.f;
        return Real(apActor, apFile, apHandle, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    }
};

struct Subtitle : Detour<52626>
{
    static void Hook(SubtitleManager* apManager, TESObjectREFR* apActor, const char* apText, bool aForce)
    {
        if (const auto* calls = s_calls.load(); !calls || !calls->subtitle(apActor, apText, aForce))
            Real(apManager, apActor, apText, aForce);
    }
};

struct UpdateDialogue : Detour<37541>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, void* apResponse, bool aUnused)
    {
        if (const auto* calls = s_calls.load(); calls && calls->update(apActor))
            return false;
        return Real(apActor, apResponse, aUnused);
    }
};

struct DialogueTarget : Detour<39465>
{
    static constexpr bool kRecorded = false;
    static void Hook(AIProcess* apProcess, TESObjectREFR* apTarget)
    {
        if (const auto* calls = s_calls.load())
            return calls->look(apProcess, apTarget, &Real);
        Real(apProcess, apTarget);
    }
};

struct Rotate : Detour<38011>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor)
    {
        if (const auto* calls = s_calls.load())
            return calls->rotate(apActor, &Real);
        return Real(apActor);
    }
};

Initializer s_install([] {
    Install<CountItems>();
    Install<ActivateNpc>();
    Install<CanTalk>();
    Install<ProcessResponse>();
    Install<StartDialogue>();
    Install<ShowMenu>();
    Install<TurnToSpeaker>();
    Install<DialogueLook>();
    Install<BeginInfo>();
    Install<BuildTopics>();
    Install<AddTopic>();
    Install<ShowList>();
    Install<VoiceReady>();
    Install<MenuClosed>();
    Install<Pick>();
    Install<Skip>();
    Install<Speak>();
    Install<Subtitle>();
    Install<UpdateDialogue>();
    Install<DialogueTarget>();
    Install<Rotate>();
});
} // namespace

void SetDialogueCallbacks(const DialogueCallbacks* apCallbacks)
{
    s_calls.store(apCallbacks);
}
} // namespace Hooks
