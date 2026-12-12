#include <Audio/BSXAudio2GameSound.h>
#include <NetImmerse/BSPortalGraphEntry.h>
#include <ScopedSet.h>
#include <TES.h>
#include <VersionDb.h>
#include <adapters/World/FrameGuards.h>
#include <atomic>
#include <bit>
#include <cmath>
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

uint32_t MaxPhysicsSteps()
{
    POINTER_SKYRIMSE(Setting, count, 389138);
    return static_cast<uint32_t>(count->data);
}

void StepPhysics(float aSeconds, bool aComplex, std::optional<float> aStep, Engine::SignatureOf<77850>* apReal)
{
    POINTER_SKYRIMSE(Setting, ordinary, 389102);
    POINTER_SKYRIMSE(Setting, complexTime, 389144);
    if (!aStep)
        return apReal(aSeconds, aComplex);

    // 77850 reads one of these two INI values into the engine's frame timer. Preserve
    // the user's ratio and leave both settings intact for the next reader or reload.
    auto& setting = aComplex ? *complexTime.Get() : *ordinary.Get();
    const auto seconds = [](const Setting& aSetting) {
        return std::bit_cast<float>(static_cast<uint32_t>(aSetting.data));
    };
    if (aComplex && seconds(*ordinary.Get()) <= 0.f)
        return apReal(aSeconds, aComplex);
    const auto value = aComplex ? *aStep * (seconds(setting) / seconds(*ordinary.Get())) : *aStep;
    if (!std::isfinite(value) || value <= 0.f)
        return apReal(aSeconds, aComplex);
    const auto data = (setting.data & ~uint64_t{UINT32_MAX}) | std::bit_cast<uint32_t>(value);
    const ScopedSet overrideTime(setting.data, data);
    apReal(aSeconds, aComplex);
}

void ChangePortalGraph(ShadowSceneNode* apScene, void* apGraph, Engine::SignatureOf<106385>* apReal)
{
    const bool changed = apScene->portalGraph != apGraph;
    apReal(apScene, apGraph);
    if (!changed)
        return;

    // A teleport during Update can delete an interior's portals before Draw uses the camera's old rooms.
    POINTER_SKYRIMSE(CameraCuller**, current, 415022);
    POINTER_SKYRIMSE(void, portalEntryTable, 238263);
    auto** slot = *current.Get();
    auto* entry = slot && *slot ? (*slot)->entry : nullptr;
    if (!entry || entry->pVTable != portalEntryTable.Get())
    {
        static std::atomic_flag warned;
        if (!warned.test_and_set(std::memory_order_relaxed))
            spdlog::warn("Could not clear camera rooms after a portal graph change");
        return;
    }
    // Use the same order as 13408. Skyrim releases the room references and retains the array.
    ENGINE_FUNCTION(clearVisibility, 76119);
    ENGINE_FUNCTION(clearRooms, 76117);
    ENGINE_FUNCTION(setRoot, 76116);
    clearVisibility(entry);
    clearRooms(entry);
    entry->pPortalGraph = apScene->portalGraph;
    setRoot(entry, nullptr);
}
} // namespace Coop::Native
