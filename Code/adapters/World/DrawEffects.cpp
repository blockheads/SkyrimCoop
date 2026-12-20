#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Effects/ReferenceEffect.h>
#include <Forms/BGSReferenceEffect.h>
#include <Functions/References.h>
#include <RTTI.h>
#include <TES.h>
#include <Utils.h>
#include <VersionDb.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/World/WorldRefs.h>
#include <algorithm>
#include <cstring>
#include <map>

namespace Coop::Native
{
namespace
{
// The list lock keeps the effect alive. A controller may be detached on a job thread.
// Only at submission, before it enters the queue, can we also read the owned controller.
std::optional<VisualCue> ReadVisual(BSTempEffect* apEffect, bool aSubmitting)
{
    const auto* effect = apEffect ? Cast<ReferenceEffect>(apEffect) : nullptr;
    if (!effect || !effect->ownController)
        return {};
    const TESForm* form{};
    if (const auto* shader = Cast<ShaderReferenceEffect>(apEffect))
        form = shader->pEffectShader;
    else if (const auto* model = Cast<ModelReferenceEffect>(apEffect))
        form = model->pArtObject;
    if (!form)
        return {};
    VisualCue cue{effect->hTarget, effect->hAimTarget, form->formID, effect->lifetime, effect->age, false, effect->bFinished};
    if (aSubmitting && effect->pController)
    {
        POINTER_SKYRIMSE(void, camera, 190289);
        const void* table{};
        std::memcpy(&table, static_cast<const void*>(effect->pController), sizeof(table));
        if (table && table == camera.Get())
        {
            cue.camera = true;
            cue.rotate = static_cast<const OwnedCameraEffectController*>(effect->pController)->rotate;
        }
    }
    return cue;
}

// A visual may target any reference, including an item outside the activator / door adapter.
class HeldTarget
{
  public:
    NO_COPY_MOVE(HeldTarget);
    explicit HeldTarget(uint32_t aHandle)
    {
        if (aHandle)
        {
            ENGINE_FUNCTION(resolve, 17201);
            resolve(aHandle, m_ref);
        }
    }
    ~HeldTarget()
    {
        if (m_ref)
            m_ref->handleRefObject.DecRefHandle();
    }
    [[nodiscard]] TESObjectREFR* Get() const
    {
        return m_ref && !m_ref->IsDeleted() ? m_ref : nullptr;
    }

  private:
    TESObjectREFR* m_ref{};
};

uint32_t Handle(VisualAddress aAddress)
{
    if (aAddress.handle)
        return aAddress.handle;
    auto* form = aAddress.form && aAddress.form < 0xff000000 ? TESForm::GetById(aAddress.form) : nullptr;
    if (!form || form->formType != FormType::Reference || form->IsDeleted())
        return 0;
    return static_cast<TESObjectREFR*>(form)->GetHandle().handle.iBits;
}

class DrawTarget
{
  public:
    DrawTarget(const ActorCopies& aCopies, VisualAddress aAddress)
        : m_actor(aAddress.player ? Reference(ActorSource{})
                                  : aAddress.copy != ActorLife{} ? aCopies.ResolveBody(aAddress.copy) : Reference{}),
          m_object(Handle(aAddress)), m_form(aAddress.form)
    {
    }
    [[nodiscard]] TESObjectREFR* Get() const
    {
        if (!m_form)
            return m_actor.Get();
        auto* ref = m_object.Get();
        return ref && ref->formID == m_form && ref->formType == FormType::Reference ? ref : nullptr;
    }

  private:
    Reference m_actor;
    HeldTarget m_object;
    uint32_t m_form;
};
} // namespace

std::optional<VisualCue> WorldRefs::StartVisual(BSTempEffect* apEffect)
{
    return ReadVisual(apEffect, true);
}

VisualCue WorldRefs::StopVisual(TESObjectREFR* apTarget, TESForm* apForm)
{
    if (!apTarget || !apForm)
        return {};
    return {.target = apTarget->GetHandle().handle.iBits, .form = apForm->formID, .stop = true};
}

std::vector<VisualCue> WorldRefs::Playing() const
{
    std::vector<VisualCue> playing;
    // A running effect's controller can go at any time. Its art names the visual effect that plays it.
    std::map<uint32_t, const BGSReferenceEffect*> camera;
    if (const auto* data = ModManager::Get())
        for (uint32_t i = 0; data->visualEffects.data && i < data->visualEffects.length; ++i)
            if (const auto* effect = data->visualEffects.data[i];
                effect && effect->artObject && (effect->flags & BGSReferenceEffect::kAttachToCamera))
                camera.emplace(effect->artObject->formID, effect);
    if (auto* lists = ProcessLists::Get())
    {
        const BSScopedLock<BSRecursiveLock> lock(lists->magicEffectsLock);
        const auto& effects = lists->magicEffects;
        for (uint32_t i = 0; effects.data && i < effects.length; ++i)
            if (auto cue = ReadVisual(effects.data[i], false))
            {
                if (const auto it = camera.find(cue->form); it != camera.end())
                {
                    cue->camera = true;
                    cue->rotate = (it->second->flags & BGSReferenceEffect::kInheritRotation) != 0;
                }
                playing.push_back(*cue);
            }
    }
    return playing;
}

VisualAnchor WorldRefs::Anchor(uint32_t aHandle) const
{
    const HeldTarget held(aHandle);
    auto* ref = held.Get();
    if (!ref)
        return {};
    if (ref->formType == Actor::Type)
    {
        const auto key = m_actors.Key(static_cast<Actor*>(ref));
        return {ref->formID, true, key ? key->body : ActorLife{}};
    }
    return ref->formType == FormType::Reference ? VisualAnchor{ref->formID} : VisualAnchor{};
}

void WorldRefs::ClearEffects()
{
    if (auto* lists = ProcessLists::Get())
        lists->ClearTempEffects();
}

bool WorldRefs::Draw(const WorldVisual& aVisual, VisualAddress aTarget, VisualAddress aFacing)
{
    const DrawTarget target(m_actors, aTarget);
    auto* ref = target.Get();
    if (!ref)
        return false;
    if (!aVisual.subgraph.empty())
    {
        if (ref->formType != Actor::Type || ref->IsDisabled() || !ref->GetNiNode())
            return false;
        ENGINE_FUNCTION(notify, 63372);
        const BSFixedString name(aVisual.subgraph.c_str());
        return WithGraphReference<BSAnimationGraphManager>(
            [&](auto** out) { return EngineVirtual(ref->animationGraphHolder).GetBSAnimationGraph(out); },
            [&](auto* manager) {
                // One submission like 54734. A false result means no graph took the event.
                notify(manager, &name);
                return true;
            });
    }
    auto* effect = TESForm::GetById(aVisual.form);
    auto* lists = ProcessLists::Get();
    if (!effect || effect->IsDeleted() || !lists ||
        (effect->formType != FormType::EffectShader && effect->formType != FormType::ArtObject))
        return false;
    if (aVisual.stop)
    {
        if (effect->formType == FormType::EffectShader)
            lists->StopEffectShader(ref, effect);
        else
            lists->StopArtObject(ref, effect);
        return true;
    }
    ENGINE_FUNCTION(loaded, 13308);
    if (ref->IsDisabled() || !ref->parentCell || !TES::Get() || !loaded(TES::Get(), ref->parentCell, false) ||
        !ref->GetNiNode())
        return false;
    if (aVisual.snapshot)
    {
        const auto playing = lists->GetPlayingVisualFormIds(ref->GetHandle().handle.iBits);
        if (std::ranges::find(playing, aVisual.form) != playing.end())
            return true;
    }
    const DrawTarget face(m_actors, aFacing);
    if (aVisual.facing != VisualTarget{} && !face.Get())
        return false;
    ENGINE_FUNCTION(shader, 19872);
    ENGINE_FUNCTION(art, 22769);
    if (effect->formType == FormType::EffectShader)
        shader(ref, effect, aVisual.seconds, face.Get(), aVisual.camera, aVisual.rotate, nullptr, false);
    else
        art(ref, effect, aVisual.seconds, face.Get(), aVisual.camera, aVisual.rotate, nullptr, false);
    return true;
}
} // namespace Coop::Native
