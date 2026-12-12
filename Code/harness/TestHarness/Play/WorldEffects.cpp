#include <Effects/ReferenceEffect.h>
#include <NetImmerse/NiAVObject.h>
#include <RTTI.h>
#include <TES.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/WorldReads.h>
#include <vector>

namespace TestHarness::Scenery
{
namespace
{
struct Effect
{
    uint32_t target{}, aim{}, form{};
    bool finished{}, shader{}, camera{}, attached{}, loaded{}, inScene{}, hidden{};
    std::array<float, 3> position{};
};

// Copy while locked. Resolve handles and format the reply after releasing the effect list.
std::vector<Effect> Read(ProcessLists& aLists, uint32_t aHandle)
{
    std::vector<Effect> result;
    const BSScopedLock<BSRecursiveLock> lock(aLists.magicEffectsLock);
    const auto& list = aLists.magicEffects;
    for (uint32_t i = 0; list.data && i < list.length; ++i)
    {
        auto* entry = list.data[i];
        const auto* effect = Cast<ReferenceEffect>(entry);
        if (!effect || (aHandle && effect->hTarget != aHandle && effect->hAimTarget != aHandle))
            continue;
        if (!aHandle && (effect->bFinished || !effect->hTarget))
            continue;
        auto& row = result.emplace_back();
        row.target = effect->hTarget;
        row.aim = effect->hAimTarget;
        row.finished = effect->bFinished;
        row.camera = aHandle && effect->pController && effect->pController->EffectAttachesToCamera();
        if (const auto* shader = Cast<ShaderReferenceEffect>(entry))
        {
            row.shader = true;
            row.form = shader->pEffectShader ? shader->pEffectShader->formID : 0;
        }
        else if (const auto* model = Cast<ModelReferenceEffect>(entry))
        {
            row.form = model->pArtObject ? model->pArtObject->formID : 0;
            row.attached = (model->uiFlags & 1) != 0;
            if (const auto* node = model->pArtObject3D; aHandle && node)
            {
                row.loaded = true;
                row.inScene = node->parent != nullptr;
                row.hidden = (node->flags & NiAVObject::kHidden) != 0;
                row.position = Point(node->world.translate);
            }
        }
    }
    return result;
}

uint32_t Form(uint32_t aHandle)
{
    return aHandle ? TESObjectREFR::FormIdByHandle(aHandle) : 0;
}
} // namespace

Visuals Playing()
{
    // One walk for the whole grid, without allocating a reference handle for every static.
    Visuals result;
    if (auto* lists = ProcessLists::Get())
        for (const auto& row : Read(*lists, 0))
            if (const auto target = Form(row.target); target && row.form)
                result[target].insert(row.form);
    return result;
}

Json ReferenceEffects(const TESObjectREFR& aRef)
{
    auto* lists = ProcessLists::Get();
    const auto handle = aRef.GetHandle().handle.iBits;
    if (!lists || !handle)
        return Error("reference effects unavailable");
    Json reply{{"ok", true}, {"effects", Json::array()}};
    for (const auto& row : Read(*lists, handle))
        reply["effects"].push_back({{"shader", row.shader}, {"form", row.form}, {"target", Form(row.target)},
                                    {"aim_target", Form(row.aim)}, {"finished", row.finished}, {"at_camera", row.camera},
                                    {"attached", row.attached}, {"loaded", row.loaded}, {"in_scene", row.inScene},
                                    {"hidden", row.hidden}, {"position", row.position}});
    return reply;
}
} // namespace TestHarness::Scenery
