#pragma once

// Graphics: the engine functions we call or hook, one signature per Address Library ID (EngineFunction.h).
// Generated once from the code, then edited by hand: each ID lives here only.
#include <EngineFunction.h>
#include <windows.h>

struct BSFaceGenNiNode;
namespace BSGraphics
{
struct ApplicationWindowProperties;
}
namespace BSGraphics
{
struct Renderer;
}
namespace BSGraphics
{
struct RendererInitOSData;
}
namespace BSGraphics
{
struct RendererInitReturn;
}
struct Ni2DBuffer;
struct NiAVObject;
struct NiCamera;
struct NiControllerSequence;
struct NiPoint3;
struct NiUpdateData;
struct TESObjectREFR;

ENGINE_SIGNATURE(19750, TESObjectREFR*(NiAVObject*)); // TESObjectREFR::FindReferenceFor3D
ENGINE_SIGNATURE(26020, float(const NiAVObject* apNode)); // NiAVObject::GetTotalMass
ENGINE_SIGNATURE(36649, LRESULT(HWND, UINT, WPARAM, LPARAM)); // WindowProc
ENGINE_SIGNATURE(70251, void(NiAVObject*, NiUpdateData*)); // NiAVObject::Update
ENGINE_SIGNATURE(70639, bool(NiCamera*, const NiPoint3*, float*, float*, float*, float));
ENGINE_SIGNATURE(72463, bool(NiControllerSequence*, uint8_t, bool, float, float, NiControllerSequence*, bool)); // NiControllerSequence::Activate
ENGINE_SIGNATURE(76207, NiAVObject*(BSFaceGenNiNode*, const char**, char)); // NiAVObject::GetBoneFromName
ENGINE_SIGNATURE(77226, void(BSGraphics::Renderer*, BSGraphics::RendererInitOSData*, const BSGraphics::ApplicationWindowProperties*, BSGraphics::RendererInitReturn*)); // Renderer::Init
ENGINE_SIGNATURE(77299, Ni2DBuffer*(BSGraphics::Renderer*, uint32_t, uint32_t)); // Renderer::CreateRenderTexture
ENGINE_SIGNATURE(77322, void(BSGraphics::Renderer*, Ni2DBuffer*));
ENGINE_SIGNATURE(77866, bool(NiAVObject*, uint32_t, bool aRecurse, bool aForce, bool aAllowActivate)); // NiAVObject::SetMotionType
ENGINE_SIGNATURE(78383, void(NiAVObject*, bool)); // BSFadeNode::UpdateCollisionObject
