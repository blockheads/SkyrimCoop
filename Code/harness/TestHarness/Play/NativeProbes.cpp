#include <AI/AIProcess.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Hooks/Initializer.h>
#include <Intercepts/TraceDetours.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/ClipProbe.h>
#include <TestHarness/Play/StackFrames.h>
#include <TestHarness/Play/WakeWatch.h>

namespace Hooks::Trace
{
namespace
{
Initializer s_traces([] {
    Install<FindFragment>();
    Install<StoryLog>();
    Install<Print>();
    Install<RunQueued>();
    Install<ActivateBody>();
    Install<ActivateIsland>();
    Install<DestroySprings>();
    Install<ClipJob>();
});
} // namespace

void Activate(void* apEntity, Engine::SignatureOf<60849>* apReal)
{
    TestHarness::WatchActivation(apEntity, apReal);
}

void Island(const void* apIsland)
{
    TestHarness::WatchIsland(apIsland);
}

uint64_t Update(AnimationFileManager* apManager, Engine::SignatureOf<63980>* apReal)
{
    if (TestHarness::ClipJobHeld())
        return 0;
    const auto result = apReal(apManager);
    if (apManager)
        TestHarness::WatchClipLine(*apManager);
    return result;
}

void LetGo(const PlayerCharacter* apPlayer, const void* apCaller)
{
    // UpdateGrab 40556's first let-go (+0x754095): the held handle resolves, a first spring with an entity and its
    // wrapper, and the controller not standing on the held body by one constraint (physics.md, "The first let-go").
    if (!apPlayer)
        return;
    const auto* spring = apPlayer->grabSprings.First();
    const auto* action = spring ? spring->referencedObject : nullptr;
    const auto* entity = action ? action->entity : nullptr;
    const auto* wrapper = entity ? entity->userData : nullptr;
    const auto* process = apPlayer->currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    const auto* controller = middle ? middle->charController : nullptr;
    const auto* support = controller ? controller->supportBody : nullptr;
    spdlog::info("Grab let go from {}: held {:X} (handle {:X}), springs {}, entity {}, wrapper {}, support {} by {}",
                 TestHarness::StackFrame(const_cast<void*>(apCaller)), TESObjectREFR::FormIdByHandle(apPlayer->grabbedObject),
                 apPlayer->grabbedObject, apPlayer->grabSprings.size, entity ? "set" : "none", wrapper ? "set" : "none",
                 !support ? "none" : support == entity ? "the held body" : "another body", controller ? controller->supports : 0);
}
} // namespace Hooks::Trace
