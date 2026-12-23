#include <AI/AIProcess.h>
#include <Actor.h>
#include <Audio/BSXAudio2GameSound.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/BSPortalGraphEntry.h>
#include <TES.h>
#include <VersionDb.h>
#include <adapters/World/FrameGuards.h>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
// The pose job can move a node between validation and Skyrim's own read. One NaN can mute the whole mix.
void PositionEmitter(BSXAudio2GameSound* apSound, const NiPoint3* apPosition, Engine::SignatureOf<68007>* apReal)
{
    if (!apPosition)
        return apReal(apSound, nullptr);
    const auto position = *apPosition;
    if (std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z))
        return apReal(apSound, &position);

    static std::atomic_flag warned;
    if (!warned.test_and_set(std::memory_order_relaxed))
        spdlog::warn("Ignored a non-finite sound position (sound {}, file {:08X})", apSound ? apSound->soundId : 0,
                     apSound ? apSound->resourceFile : 0);
}

void SetPhysicsStep(float aSeconds)
{
    POINTER_SKYRIMSE(Setting, ordinary, 389102);
    POINTER_SKYRIMSE(Setting, complexTime, 389144);
    const auto seconds = [](const Setting& aSetting) {
        return std::bit_cast<float>(static_cast<uint32_t>(aSetting.data));
    };
    // Capture the configured ratio once. Travel and bhkWorld read the ordinary step
    // after 77850 has returned. Both values must last for the rest of the frame.
    const auto original = seconds(*ordinary.Get());
    if (!std::isfinite(original) || original <= 0.f)
        return;
    static const float ratio = seconds(*complexTime.Get()) / original;
    const float complexStep = aSeconds * ratio;
    if (!std::isfinite(complexStep) || complexStep <= 0.f)
        return;
    std::memcpy(&ordinary->data, &aSeconds, sizeof(aSeconds));
    std::memcpy(&complexTime->data, &complexStep, sizeof(complexStep));
}

void ClearStaleRooms()
{
    // Only Draw touches the camera here. SetPortalGraph can run from cell teardown.
    // A teleport after 13408 can delete an interior's portals before culling starts.
    POINTER_SKYRIMSE(ShadowSceneNode*, scene, 390951);
    auto* node = *scene.Get();
    if (!node)
        return;
    POINTER_SKYRIMSE(CameraCuller**, current, 415022);
    POINTER_SKYRIMSE(void, portalEntryTable, 238263);
    auto** slot = *current.Get();
    auto* entry = slot && *slot ? (*slot)->entry : nullptr;
    if (!entry)
        return;
    if (entry->pVTable != portalEntryTable.Get())
    {
        static std::atomic_flag warned;
        if (!warned.test_and_set(std::memory_order_relaxed))
            spdlog::warn("Unrecognized camera portal entry before culling");
        return;
    }
    auto* graph = node->portalGraph;
    if (entry->pPortalGraph == graph)
        return;
    // Follow 13408. Skyrim releases retained references and preserves the room array.
    ENGINE_FUNCTION(clearVisibility, 76119);
    ENGINE_FUNCTION(clearRooms, 76117);
    ENGINE_FUNCTION(replaceGraph, 76120);
    clearVisibility(entry);
    clearRooms(entry);
    replaceGraph(entry, graph);
}

// The clip file job performs a loaded action under this lock (63997), which adds to the list 20122 walks.
void UpdateReplayDelays(TESObjectREFR* apReference, Engine::SignatureOf<20122>* apReal)
{
    const auto* actor = Cast<Actor>(apReference);
    const auto* process = actor ? actor->currentProcess : nullptr;
    if (!process || !process->middleProcess)
        return apReal(apReference);
    const BSScopedLock guard(process->middleProcess->animationLock);
    apReal(apReference);
}
} // namespace Coop::Native
