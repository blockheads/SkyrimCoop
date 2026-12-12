#include <BSGraphics/BSGraphicsRenderer.h>
#include <Forms/BGSHeadPart.h>
#include <Forms/TESNPC.h>
#include <Functions/Core.h>
#include <Functions/Graphics.h>
#include <Functions/Misc.h>
#include <Memory.h>
#include <NetImmerse/BSLightingShaderProperty.h>
#include <NetImmerse/BSMaskedShaderMaterial.h>
#include <NetImmerse/BSShaderProperty.h>
#include <NetImmerse/NiRenderedTexture.h>
#include <NetImmerse/NiTriBasedGeom.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Players/FacePaint.h>

namespace Coop::Native
{
namespace
{
__declspec(noinline) NiTriBasedGeom* GetHeadTriBasedGeom(Actor* apActor, uint32_t aPartType)
{
    ENGINE_FUNCTION(GetObjectByName, 76207);

    BSFaceGenNiNode* pFaceNode = apActor->GetFaceGenNiNode();
    TESNPC* pActorBase = Cast<TESNPC>(apActor->baseForm);

    if (pFaceNode && pActorBase)
    {
        BGSHeadPart* pFacePart = pActorBase->GetCurrentHeadPart(aPartType);

        if (pFacePart)
        {
            NiAVObject* pHeadNode = GetObjectByName(pFaceNode, &pFacePart->name.data, 1);

            if (pHeadNode)
            {
                NiTriBasedGeom* pGeometry = pHeadNode->CastToNiTriBasedGeom();

                if (pGeometry)
                {
                    return pGeometry;
                }
            }
        }
    }

    return nullptr;
}
// The name our painted texture carries: a head built again has the base's FaceTint file instead (TESNPC::BuildHead
// 24731).
constexpr std::string_view kPaintedName = "SkyrimCoop face tints";

// The face's Facegen material, whose tint texture shows the face tints (TESNPC 24728).
BSMaskedShaderMaterial* GetFaceMaterial(Actor* apActor) noexcept
{
    POINTER_SKYRIMSE(NiRTTI, NiMaskedShaderRTTI, 414675);

    auto pTriBasedGeom = GetHeadTriBasedGeom(apActor, 1);
    if (!pTriBasedGeom)
        return nullptr;

    BSShaderProperty* pShaderProperty = niptr_cast<BSShaderProperty>(pTriBasedGeom->effect);
    if (!pShaderProperty)
        return nullptr;

    BSLightingShaderProperty* pLightingShader = static_cast<BSLightingShaderProperty*>(pShaderProperty);
    if (pLightingShader->GetRTTI() != NiMaskedShaderRTTI.Get())
        return nullptr;

    // CommonLib BSLightingShaderMaterialFacegen. A lighting property alone does
    // not guarantee the tintTexture member beyond BSLightingShaderMaterialBase.
    POINTER_SKYRIMSE(uint8_t, faceTable, 254749);
    auto* material = static_cast<BSMaskedShaderMaterial*>(pLightingShader->material);
    return material && material->vtable == faceTable.Get() ? material : nullptr;
}
} // namespace

bool CanPaint(Actor* apActor) noexcept
{
    return GetFaceMaterial(apActor) != nullptr;
}

bool IsPainted(Actor* apActor) noexcept
{
    const BSMaskedShaderMaterial* cpMaterial = GetFaceMaterial(apActor);
    const NiTexture* cpTexture = cpMaterial ? cpMaterial->renderedTexture.object : nullptr;
    return cpTexture && cpTexture->name && cpTexture->name == kPaintedName;
}

bool PaintFace(Actor* apActor, const std::vector<Tints::Entry>& aLayers) noexcept
{
    ENGINE_FUNCTION(CreateTexture, 70717);
    ENGINE_FUNCTION(CreateResourceView, 77299);
    ENGINE_FUNCTION(CreateTints, 27040);

    BSMaskedShaderMaterial* pMaterial = GetFaceMaterial(apActor);
    if (!pMaterial)
        return false;

    BSFixedString name(
        kPaintedName.data()); // NOLINT(misc-const-correctness,bugprone-suspicious-stringview-data-usage):
                              // a literal, taken by reference
    auto* renderer = BSGraphics::Renderer::Get();
    if (!renderer)
        return false;
    auto* pTexture = CreateTexture(name);
    if (!pTexture)
        return false;
    pTexture->buffer = CreateResourceView(renderer, 512, 512);
    if (!pTexture->buffer)
        return false;

    GameArray<TintMask*> tints;
    tints.capacity = tints.length = aLayers.size() & 0xFFFFFFFF;
    tints.data = static_cast<TintMask**>(Memory::Allocate(sizeof(TintMask*) * tints.length));

    for (auto i = 0u; i < tints.length; ++i)
    {
        tints[i] = Memory::New<TintMask>();

        tints[i]->alpha = aLayers[i].Alpha;
        tints[i]->color = aLayers[i].Color;
        tints[i]->type = aLayers[i].Type;

        auto pNewTexture = Memory::New<TESTexture>();
        pNewTexture->Construct();
        pNewTexture->Init();

        pNewTexture->name.Set(aLayers[i].Name.c_str());

        tints[i]->texture = pNewTexture;
    }

    CreateTints(tints, pTexture);

    for (auto i = 0u; i < tints.length; ++i)
    {
        tints[i]->texture->~TESTexture();
        Memory::Free(tints[i]->texture);
        Memory::Free(tints[i]);
    }

    Memory::Free(tints.data);

    if (GetFaceMaterial(apActor) != pMaterial)
        return false;
    pMaterial->renderedTexture = pTexture;
    return true;
}

} // namespace Coop::Native
