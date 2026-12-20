#include <Hooks/Initializer.h>
#include <Intercepts/TraceDetours.h>
#include <TestHarness/Play/ClipProbe.h>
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
} // namespace Hooks::Trace
