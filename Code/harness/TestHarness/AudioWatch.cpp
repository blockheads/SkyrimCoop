#include "TestHarness/AudioWatch.h"
#include "TestHarness/AudioDiagRules.h"
#include "TestHarness/Commands.h"
#include "TestHarness/OsAudioMonitor.h"

#include <Audio/BSAudioManager.h>
#include <Audio/EmitterGuard.h>
#include <CrashHandler.h>
#include <Actor.h>
#include <ActorExtension.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/BShkbAnimationGraph.h>
#include <NetImmerse/NiAVObject.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <TESObjectREFR.h>
#include <MinHook.h>
#include <VersionDb.h>
#include <spdlog/spdlog.h>

#include <windows.h>
#include <objbase.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

namespace TestHarness::AudioWatch
{
namespace
{
using TUpdateEmitterPos = void(BSXAudio2GameSound*);
using TIs3DSound = bool(BSXAudio2GameSound*);
using TComputeFreqRatio = float(void*);
using TComputeLinearVolume = float(BSXAudio2GameSound*);
using TSetDistanceRange = uintptr_t(BSXAudio2GameSound*, float, float);
using TOnCriticalError = void(void*, HRESULT);
using TCreateSourceVoice = void*(BSXAudio2Audio*, void*, void*, void*, uint8_t);
using TListenerSetPos = void(BSXAudio2AudioListener*, const NiPoint3*);
using TListenerSetOrient = void(BSXAudio2AudioListener*, const NiPoint3*, const NiPoint3*);
using TConvertReverb = void(const float*, uint8_t*);
using TApplyReverbType = void(BSXAudio2Audio*, void*, int32_t);
using TOutputModelChanged = double(BSXAudio2GameSound*);
using TKillAll = uint32_t(BSAudioManager*, bool, uint32_t);
using TAudioShutdown = void(BSXAudio2Audio*);
using TComposeMessage = uint32_t(BSAudioManager*, int32_t, uint32_t, uint32_t, uint64_t, NiAVObject**, const float*);
using TLoadGraphState = bool(BShkbAnimationGraph*, void*);
using TPrepare = uint8_t(BSXAudio2GameSound*);

TUpdateEmitterPos* RealUpdateEmitterPos{};
TIs3DSound* s_is3DSound{};
TComputeFreqRatio* RealComputeFreqRatio{};
TComputeLinearVolume* RealComputeLinearVolume{};
TSetDistanceRange* RealSetDistanceRange{};
TOnCriticalError* RealOnCriticalError{};
TCreateSourceVoice* RealCreateSourceVoice{};
TListenerSetPos* RealListenerSetPos{};
TListenerSetOrient* RealListenerSetOrient{};
TConvertReverb* RealConvertReverb{};
TApplyReverbType* RealApplyReverbType{};
TOutputModelChanged* RealOutputModelChanged{};
TKillAll* RealKillAll{};
TAudioShutdown* RealAudioShutdown{};
TComposeMessage* RealComposeMessage{};
TLoadGraphState* RealLoadGraphState{};
TPrepare* RealPrepare{};

// The sound whose engine update (68005, 68021) is calling into XAudio2 on this thread.
thread_local const BSXAudio2GameSound* t_currentSound{};
// The first source voice's vtable (CreateSourceVoice 67955): Poll hooks the functions behind it.
std::atomic<void**> s_sourceVtable{};

std::atomic<uint32_t> s_nanTraceLogged{0};
std::atomic<uint32_t> s_nanHeadLogged{0};

struct BadHeadReport
{
    uint32_t FormId{};
    uint32_t BaseFormId{};
    bool IsCopy{};
    float ActorPos[3]{};
    float RootWorld[3]{};
    float HeadWorld[3]{};
    float HeadLocal[3]{};
    float HeadScale{};
    // The node nearest the root whose world is not finite, on the way up from the head.
    char FirstBad[48]{};
    char FirstBadParent[48]{};
    bool LocalRotBad{}, LocalPosBad{}, ParentWorldBad{};
    float LocalScale{}, ParentWorldScale{};
    float LocalRot[9]{};
    int Depth{};
};

size_t ScanHighActorsHeadNodesSeh(BadHeadReport* apOut, size_t aMax) noexcept
{
    size_t count = 0;
    __try
    {
        auto* pLists = ProcessLists::Get();
        if (!pLists)
            return 0;
        for (int bucket = 0; bucket < 4 && count < aMax; ++bucket)
        {
            const auto* pHandles = pLists->actorBuckets[bucket];
            if (!pHandles)
                continue;
            for (uint32_t i = 0; i < pHandles->length && count < aMax; ++i)
            {
                uint32_t h = (*pHandles)[i];
                TESObjectREFR* pRef = TESObjectREFR::GetByHandle(h);
                auto* pActor = Cast<Actor>(pRef);
                if (!pActor || !pActor->currentProcess)
                    continue;
                const auto* pProc = reinterpret_cast<const uint8_t*>(pActor->currentProcess);
                const auto* pMid = *reinterpret_cast<const uint8_t* const*>(pProc + 0x08);
                const auto* pHead = pMid ? *reinterpret_cast<const NiAVObject* const*>(pMid + 0x158) : nullptr;
                const NiAVObject* pRoot = pActor->GetNiNode();
                auto bad3 = [](const NiPoint3& v) {
                    return !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z);
                };
                const bool cBadActor = bad3(pActor->position);
                const bool cBadRoot = pRoot && bad3(pRoot->world.translate);
                const bool cBadHead = pHead && (bad3(pHead->world.translate) || bad3(pHead->local.translate));
                if (cBadActor || cBadRoot || cBadHead)
                {
                    auto& r = apOut[count++];
                    r.FormId = pActor->formID;
                    r.BaseFormId = pActor->baseForm ? pActor->baseForm->formID : 0;
                    const auto* pExt = pActor->GetExtension();
                    r.IsCopy = pExt && pExt->IsCopy();
                    r.ActorPos[0] = pActor->position.x;
                    r.ActorPos[1] = pActor->position.y;
                    r.ActorPos[2] = pActor->position.z;
                    if (pRoot)
                    {
                        r.RootWorld[0] = pRoot->world.translate.x;
                        r.RootWorld[1] = pRoot->world.translate.y;
                        r.RootWorld[2] = pRoot->world.translate.z;
                    }
                    if (pHead)
                    {
                        r.HeadWorld[0] = pHead->world.translate.x;
                        r.HeadWorld[1] = pHead->world.translate.y;
                        r.HeadWorld[2] = pHead->world.translate.z;
                        r.HeadLocal[0] = pHead->local.translate.x;
                        r.HeadLocal[1] = pHead->local.translate.y;
                        r.HeadLocal[2] = pHead->local.translate.z;
                        r.HeadScale = pHead->world.scale;
                        auto badT = [&](const NiAVObject::Transform& t) {
                            bool bad = bad3(t.translate) || !std::isfinite(t.scale);
                            for (int k = 0; k < 9; ++k)
                                bad = bad || !std::isfinite((&t.rotate[0][0])[k]);
                            return bad;
                        };
                        const NiAVObject* pFirst = nullptr;
                        int depth = 0;
                        for (const NiAVObject* p = pHead; p && depth < 64; p = reinterpret_cast<const NiAVObject*>(p->parent), ++depth)
                            if (badT(p->world))
                            {
                                pFirst = p;
                                r.Depth = depth;
                            }
                        if (pFirst)
                        {
                            strncpy_s(r.FirstBad, pFirst->name ? pFirst->name : "?", _TRUNCATE);
                            r.LocalPosBad = bad3(pFirst->local.translate);
                            r.LocalScale = pFirst->local.scale;
                            for (int k = 0; k < 9; ++k)
                            {
                                r.LocalRot[k] = (&pFirst->local.rotate[0][0])[k];
                                r.LocalRotBad = r.LocalRotBad || !std::isfinite(r.LocalRot[k]);
                            }
                            if (const auto* pParent = reinterpret_cast<const NiAVObject*>(pFirst->parent))
                            {
                                strncpy_s(r.FirstBadParent, pParent->name ? pParent->name : "?", _TRUNCATE);
                                r.ParentWorldBad = badT(pParent->world);
                                r.ParentWorldScale = pParent->world.scale;
                            }
                        }
                    }
                }
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return count;
}

std::string FormatStackFrames() noexcept
{
    void* frames[12]{};
    const int cCount = CrashHandler::CaptureStack(frames, 10, 2);
    std::string out;
    for (int i = 0; i < cCount; ++i)
    {
        if (i)
            out += " <- ";
        HMODULE hMod = nullptr;
        char modName[64]{};
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(frames[i]), &hMod) &&
            hMod)
        {
            char path[MAX_PATH]{};
            GetModuleFileNameA(hMod, path, sizeof(path));
            const char* pBase = std::strrchr(path, '\\');
            std::snprintf(modName, sizeof(modName), "%s+0x%llX", pBase ? pBase + 1 : path,
                          static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i]) - reinterpret_cast<uintptr_t>(hMod)));
            out += modName;
        }
        else
        {
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i])));
            out += buf;
        }
    }
    return out;
}

struct NodeDiagInfo
{
    bool HasNode{false};
    uintptr_t NodePtr{0};
    char Name[96]{};
    float WorldPos[3]{};
    float WorldScale{0.0f};
    bool HasRef{false};
    uint32_t FormId{0};
    uint32_t BaseFormId{0};
    uint8_t FormType{0};
    uint32_t CellId{0};
    float RefPos[3]{};
};

void ReadNodeDiagSeh(const NiAVObject* apNode, NodeDiagInfo* apOut) noexcept
{
    __try
    {
        if (!apNode)
            return;
        apOut->HasNode = true;
        apOut->NodePtr = reinterpret_cast<uintptr_t>(apNode);
        if (apNode->name)
        {
            std::strncpy(apOut->Name, apNode->name, sizeof(apOut->Name) - 1);
            apOut->Name[sizeof(apOut->Name) - 1] = '\0';
        }
        apOut->WorldPos[0] = apNode->world.translate.x;
        apOut->WorldPos[1] = apNode->world.translate.y;
        apOut->WorldPos[2] = apNode->world.translate.z;
        apOut->WorldScale = apNode->world.scale;
        if (const TESObjectREFR* pRef = apNode->userData)
        {
            apOut->HasRef = true;
            apOut->FormId = pRef->formID;
            apOut->FormType = static_cast<uint8_t>(pRef->formType);
            apOut->BaseFormId = pRef->baseForm ? pRef->baseForm->formID : 0;
            apOut->CellId = pRef->parentCell ? pRef->parentCell->formID : 0;
            apOut->RefPos[0] = pRef->position.x;
            apOut->RefPos[1] = pRef->position.y;
            apOut->RefPos[2] = pRef->position.z;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}

const NiAVObject* FindMovingSoundNodeSeh(uint32_t aSoundId) noexcept
{
    __try
    {
        const auto* pMgr = reinterpret_cast<const uint8_t*>(BSAudioManager::Get());
        if (!pMgr)
            return nullptr;
        const uint32_t cSize = *reinterpret_cast<const uint32_t*>(pMgr + 0x94);
        const auto* pEntries = *reinterpret_cast<const uint8_t* const*>(pMgr + 0xB0);
        if (!pEntries || cSize == 0 || cSize > 65536)
            return nullptr;
        for (uint32_t i = 0; i < cSize; ++i)
        {
            const uint8_t* pE = pEntries + static_cast<size_t>(i) * 0x18;
            if (*reinterpret_cast<const uintptr_t*>(pE + 0x10) != 0 &&
                *reinterpret_cast<const uint32_t*>(pE) == aSoundId)
                return *reinterpret_cast<const NiAVObject* const*>(pE + 0x08);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return nullptr;
}

std::string DescribeNode(const NiAVObject* apNode) noexcept
{
    NodeDiagInfo info{};
    ReadNodeDiagSeh(apNode, &info);
    if (!info.HasNode)
        return "node=null";
    char buf[384]{};
    std::snprintf(buf, sizeof(buf),
                  "node=0x%llX('%s') world=(%.2f,%.2f,%.2f) scale=%.2f ref=%s form=%08X base=%08X type=%u cell=%08X refPos=(%.2f,%.2f,%.2f)",
                  static_cast<unsigned long long>(info.NodePtr), info.Name, info.WorldPos[0], info.WorldPos[1], info.WorldPos[2],
                  info.WorldScale, info.HasRef ? "yes" : "no", info.FormId, info.BaseFormId, info.FormType, info.CellId,
                  info.RefPos[0], info.RefPos[1], info.RefPos[2]);
    return buf;
}

constexpr size_t cMaxAnomalies = 128;
constexpr float cMaxReasonableCoord = 1e7f;

struct Anomaly
{
    int64_t TimeUs{};
    const char* Kind{};
    uint32_t ResourceFile{};
    uint32_t SoundId{};
    uint32_t DetailCode{};
    float Value{};
    std::array<float, 3> Emitter{};
    std::array<float, 3> ListenerPos{};
    std::array<float, 3> ListenerFront{};
    std::array<float, 3> ListenerTop{};
    std::array<float, 3> ListenerVel{};
};

std::mutex s_mutex;
std::atomic<bool> s_watching{};
std::vector<Anomaly> s_anomalies;
std::atomic<uint64_t> s_dropped{};

std::atomic<uint64_t> s_emitterUpdates{};
std::atomic<uint64_t> s_emitterBad{};
std::atomic<uint64_t> s_emitterSetPosBad{};
std::atomic<uint64_t> s_freqCalls{};
std::atomic<uint64_t> s_freqBad{};
std::atomic<uint64_t> s_volumeCalls{};
std::atomic<uint64_t> s_volumeBad{};
std::atomic<uint64_t> s_distRangeCalls{};
std::atomic<uint64_t> s_distRangeBad{};
std::atomic<uint64_t> s_criticalErrors{};
std::atomic<uint64_t> s_voiceCreateCalls{};
std::atomic<uint64_t> s_voiceCreateNull{};
std::atomic<uint32_t> s_peakSoundCount{};
std::atomic<uint32_t> s_peakVoicesPerSec{};
std::atomic<uint64_t> s_voiceWindowTickMs{};
std::atomic<uint32_t> s_voiceWindowCount{};
std::atomic<uint64_t> s_listenerPosCalls{};
std::atomic<uint64_t> s_listenerSameTickDiv0{};
std::atomic<uint32_t> s_sameTickSamplesLogged{};
std::atomic<uint64_t> s_listenerPosBad{};
std::atomic<uint64_t> s_listenerOrientCalls{};
std::atomic<uint64_t> s_listenerOrientBad{};
std::atomic<uint64_t> s_reverbConvertCalls{};
std::atomic<uint64_t> s_reverbConvertBad{};
std::atomic<uint64_t> s_reverbApplyCalls{};
std::atomic<uint64_t> s_reverbApplyBad{};
std::atomic<uint64_t> s_outputModelCalls{};
std::atomic<uint64_t> s_outputModelBad{};
AudioEventRing<64> s_eventRing;
AudioWatchdog s_watchdog;
float s_lastClockSpeed{1.0f};
int64_t s_lastWatchdogMs{};

std::atomic<bool> s_masterXapoAttached{};
std::atomic<int32_t> s_masterXapoHr{};
std::atomic<uint32_t> s_masterChannels{2};
std::atomic<uint64_t> s_masterCallbacks{};
std::atomic<uint64_t> s_masterFrames{};
std::atomic<uint32_t> s_masterLastRmsBits{};
std::atomic<uint32_t> s_masterPeakAbsBits{};
std::atomic<uint64_t> s_masterNan{};
std::atomic<uint64_t> s_masterInf{};
std::atomic<uint64_t> s_masterOver10{};
std::atomic<uint64_t> s_masterOver1e6{};
std::atomic<uint64_t> s_masterSilentCallbacks{};
std::atomic<uint32_t> s_masterSilentStreak{};
std::atomic<uint32_t> s_masterMaxSilentStreak{};
std::atomic<uint32_t> s_masterAnomaliesLogged{};

float LoadFloatAtomic(const std::atomic<uint32_t>& acBits) noexcept
{
    return std::bit_cast<float>(acBits.load(std::memory_order_relaxed));
}

void StoreFloatAtomic(std::atomic<uint32_t>& aBits, float aVal) noexcept
{
    aBits.store(std::bit_cast<uint32_t>(aVal), std::memory_order_relaxed);
}

void UpdateMaxU32(std::atomic<uint32_t>& aTarget, uint32_t aVal) noexcept
{
    uint32_t cur = aTarget.load(std::memory_order_relaxed);
    while (aVal > cur && !aTarget.compare_exchange_weak(cur, aVal, std::memory_order_relaxed))
    {
    }
}

void UpdateMaxFloatAtomic(std::atomic<uint32_t>& aTargetBits, float aVal) noexcept
{
    uint32_t curBits = aTargetBits.load(std::memory_order_relaxed);
    const uint32_t cNewBits = std::bit_cast<uint32_t>(aVal);
    while (aVal > std::bit_cast<float>(curBits) &&
           !aTargetBits.compare_exchange_weak(curBits, cNewBits, std::memory_order_relaxed))
    {
    }
}

int64_t NowUs() noexcept
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

int64_t NowMs() noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void RecordEvent(AudioEventKind aKind, uint32_t aA = 0, uint32_t aB = 0, uint32_t aC = 0, float aF0 = 0.0f, float aF1 = 0.0f) noexcept
{
    if (!s_watching.load(std::memory_order_relaxed))
        return;
    std::scoped_lock _{s_mutex};
    s_eventRing.Push({.TimeUs = NowUs(), .Kind = aKind, .A = aA, .B = aB, .C = aC, .F0 = aF0, .F1 = aF1});
}

void OnOsAudioEvent(uint32_t aCode, uint32_t aParam, float aValue) noexcept
{
    RecordEvent(AudioEventKind::DeviceEvent, aCode, aParam, 0, aValue, 0.0f);
}

std::string Wide16ToUtf8(const char16_t* apWide)
{
    if (!apWide || !*apWide)
        return {};
    const auto* pW = reinterpret_cast<const wchar_t*>(apWide);
    const int cLen = WideCharToMultiByte(CP_UTF8, 0, pW, -1, nullptr, 0, nullptr, nullptr);
    if (cLen <= 1)
        return {};
    std::string out(static_cast<size_t>(cLen - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, pW, -1, out.data(), cLen, nullptr, nullptr);
    return out;
}

bool Finite3(const float* apVec) noexcept
{
    return std::isfinite(apVec[0]) && std::isfinite(apVec[1]) && std::isfinite(apVec[2]);
}

bool Reasonable3(const float* apVec) noexcept
{
    return Finite3(apVec) && std::abs(apVec[0]) <= cMaxReasonableCoord && std::abs(apVec[1]) <= cMaxReasonableCoord &&
           std::abs(apVec[2]) <= cMaxReasonableCoord;
}

float CrossMag(const float* apA, const float* apB) noexcept
{
    const float cX = apA[1] * apB[2] - apA[2] * apB[1];
    const float cY = apA[2] * apB[0] - apA[0] * apB[2];
    const float cZ = apA[0] * apB[1] - apA[1] * apB[0];
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}

void RecordAnomaly(Anomaly aEntry) noexcept
{
    aEntry.TimeUs = NowUs();
    if (const X3DAudioListener* pListener = BSAudioManager::Listener())
    {
        std::copy_n(pListener->Position, 3, aEntry.ListenerPos.begin());
        std::copy_n(pListener->OrientFront, 3, aEntry.ListenerFront.begin());
        std::copy_n(pListener->OrientTop, 3, aEntry.ListenerTop.begin());
        std::copy_n(pListener->Velocity, 3, aEntry.ListenerVel.begin());
    }
    static std::atomic<uint32_t> s_logged{0};
    // 67992's same-tick speed is NaN every few frames and reaches no voice (X3DAudio never reads it).
    if (std::strcmp(aEntry.Kind, "listener_same_tick_div0") != 0 && s_logged.fetch_add(1, std::memory_order_relaxed) < 32)
        spdlog::error("AudioWatch ANOMALY {}: value={} detail={:#x} file={:08X} id={} emitter=({},{},{}) "
                      "listener(pos=({},{},{}) front=({},{},{}) top=({},{},{}))",
                      aEntry.Kind, aEntry.Value, aEntry.DetailCode, aEntry.ResourceFile, aEntry.SoundId,
                      aEntry.Emitter[0], aEntry.Emitter[1], aEntry.Emitter[2], aEntry.ListenerPos[0],
                      aEntry.ListenerPos[1], aEntry.ListenerPos[2], aEntry.ListenerFront[0], aEntry.ListenerFront[1],
                      aEntry.ListenerFront[2], aEntry.ListenerTop[0], aEntry.ListenerTop[1], aEntry.ListenerTop[2]);
    std::scoped_lock _{s_mutex};
    if (s_anomalies.size() < cMaxAnomalies)
        s_anomalies.push_back(aEntry);
    else
        s_dropped.fetch_add(1, std::memory_order_relaxed);
}

bool CheckReverbSend(const BSXAudio2GameSound* apSound, const char* apKind) noexcept
{
    if (!apSound || !apSound->sourceVoice || !apSound->outputModel || !BSAudioManager::ReverbSubmixVoice())
        return true;
    using TGetReverbSend = float (*)(const void*);
    auto* pVtable = *reinterpret_cast<TGetReverbSend* const*>(apSound->outputModel);
    if (!pVtable || !pVtable[8])
        return true;
    const float cSend = pVtable[8](apSound->outputModel);
    if (std::isfinite(cSend) && cSend >= -0.001f && cSend <= 10.0f)
        return true;
    RecordAnomaly({.Kind = apKind, .ResourceFile = apSound->resourceFile, .SoundId = apSound->soundId, .Value = cSend});
    return false;
}

void HookUpdateEmitterPos(BSXAudio2GameSound* apSound)
{
    const bool cWatch = s_watching.load(std::memory_order_relaxed);
    if (cWatch)
        s_emitterUpdates.fetch_add(1, std::memory_order_relaxed);
    t_currentSound = apSound;
    RealUpdateEmitterPos(apSound);
    t_currentSound = nullptr;
    if (!cWatch || !apSound)
        return;

    const auto& cDsp = apSound->dspSettings;
    bool bad = !Reasonable3(apSound->emitterPosition) || !std::isfinite(apSound->listenerDistance);
    const char* badKind = bad ? "emitter_nonfinite" : nullptr;
    float badVal = apSound->listenerDistance;

    // 68005 only calls X3DAudioCalculate and writes dspSettings when these match.
    const bool cDspComputed = apSound->sourceVoice != nullptr && (apSound->flags & 0x100000u) != 0 && s_is3DSound &&
                              s_is3DSound(apSound) && cDsp.pMatrixCoefficients != nullptr &&
                              apSound->listenerDistance < apSound->maxDistance;
    if (!bad && cDspComputed)
    {
        if (!std::isfinite(cDsp.LPFDirectCoefficient) || cDsp.LPFDirectCoefficient < -0.001f || cDsp.LPFDirectCoefficient > 1.001f)
        {
            bad = true;
            badKind = "dsp_lpf_direct";
            badVal = cDsp.LPFDirectCoefficient;
        }
        else
        {
            const float cLpfFreq = 2.0f * std::sin(cDsp.LPFDirectCoefficient * 0.52359879f);
            if (!std::isfinite(cLpfFreq) || cLpfFreq < 0.0f || cLpfFreq > 1.001f)
            {
                bad = true;
                badKind = "dsp_lpf_freq";
                badVal = cLpfFreq;
            }
        }
        if (!bad && (!std::isfinite(cDsp.ReverbLevel) || cDsp.ReverbLevel < -0.001f || cDsp.ReverbLevel > 10.0f))
        {
            bad = true;
            badKind = "dsp_reverb_level";
            badVal = cDsp.ReverbLevel;
        }
        if (!bad && (!std::isfinite(cDsp.DopplerFactor) || cDsp.DopplerFactor < 0.0f || cDsp.DopplerFactor > 100.0f))
        {
            bad = true;
            badKind = "dsp_doppler";
            badVal = cDsp.DopplerFactor;
        }
        if (!bad)
        {
            const uint32_t cCount = cDsp.SrcChannelCount * cDsp.DstChannelCount;
            if (cCount <= 64)
            {
                for (uint32_t i = 0; i < cCount; ++i)
                {
                    const float cCoeff = cDsp.pMatrixCoefficients[i];
                    if (!std::isfinite(cCoeff) || std::abs(cCoeff) > 1e5f)
                    {
                        bad = true;
                        badKind = "dsp_matrix";
                        badVal = cCoeff;
                        break;
                    }
                }
            }
        }
        if (!bad && !CheckReverbSend(apSound, "reverb_send_bad"))
        {
            s_emitterBad.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    if (bad)
    {
        s_emitterBad.fetch_add(1, std::memory_order_relaxed);
        Anomaly entry{.Kind = badKind,
                      .ResourceFile = apSound->resourceFile,
                      .SoundId = apSound->soundId,
                      .DetailCode = (cDsp.SrcChannelCount << 16) | cDsp.DstChannelCount,
                      .Value = badVal};
        std::copy_n(apSound->emitterPosition, 3, entry.Emitter.begin());
        RecordAnomaly(entry);
    }
}

// The positions the plugin's guard refused (EmitterGuard, 68007) since the last poll: a NaN bone under a sound.
void ReportRefusedEmitters()
{
    const auto cRefused = EmitterGuard::Last();
    const uint64_t cBefore = s_emitterSetPosBad.exchange(cRefused.Count, std::memory_order_relaxed);
    if (cRefused.Count <= cBefore)
        return;
    Anomaly entry{.Kind = "emitter_set_pos", .ResourceFile = cRefused.ResourceFile, .SoundId = cRefused.SoundId,
                  .Value = std::numeric_limits<float>::quiet_NaN()};
    RecordAnomaly(entry);
    if (s_nanTraceLogged.fetch_add(1, std::memory_order_relaxed) < 16)
        spdlog::error("AudioWatch BAD SetEmitterPos (refused by the guard): id={} file={:08X} refused={} {}", cRefused.SoundId,
                      cRefused.ResourceFile, cRefused.Count, DescribeNode(FindMovingSoundNodeSeh(cRefused.SoundId)));
}

uint32_t HookComposeMessage(BSAudioManager* apMgr, int32_t aMsgType, uint32_t aSoundId, uint32_t aArg4, uint64_t aArg5,
                            NiAVObject** appNode, const float* apVec)
{
    if (s_watching.load(std::memory_order_relaxed))
    {
        const bool cBadVec = apVec && (!std::isfinite(apVec[0]) || !std::isfinite(apVec[1]) || !std::isfinite(apVec[2]));
        const NiAVObject* pNode = appNode ? *appNode : nullptr;
        NodeDiagInfo nodeInfo{};
        if (pNode)
            ReadNodeDiagSeh(pNode, &nodeInfo);
        const bool cBadNode = nodeInfo.HasNode &&
                              (!std::isfinite(nodeInfo.WorldPos[0]) || !std::isfinite(nodeInfo.WorldPos[1]) ||
                               !std::isfinite(nodeInfo.WorldPos[2]));
        if ((cBadVec || cBadNode) && s_nanTraceLogged.fetch_add(1, std::memory_order_relaxed) < 16)
        {
            spdlog::error("AudioWatch BAD ComposeMessage: msg={} id={} vec=({},{},{}) {} stack=[{}]",
                          aMsgType, aSoundId, apVec ? apVec[0] : 0.0f, apVec ? apVec[1] : 0.0f, apVec ? apVec[2] : 0.0f,
                          DescribeNode(pNode), FormatStackFrames());
        }
    }
    return RealComposeMessage(apMgr, aMsgType, aSoundId, aArg4, aArg5, appNode, apVec);
}

bool HookLoadGraphState(BShkbAnimationGraph* apGraph, void* apStream)
{
    auto readActorHead = [](BShkbAnimationGraph* apG, BadHeadReport& aOut) -> bool {
        __try
        {
            Actor* pActor = apG ? Cast<Actor>(static_cast<TESForm*>(apG->holder)) : nullptr;
            if (!pActor || !pActor->currentProcess)
                return false;
            const auto* pProc = reinterpret_cast<const uint8_t*>(pActor->currentProcess);
            const auto* pMid = *reinterpret_cast<const uint8_t* const*>(pProc + 0x08);
            const auto* pHead = pMid ? *reinterpret_cast<const NiAVObject* const*>(pMid + 0x158) : nullptr;
            const NiAVObject* pRoot = pActor->GetNiNode();
            aOut.FormId = pActor->formID;
            aOut.BaseFormId = pActor->baseForm ? pActor->baseForm->formID : 0;
            const auto* pExt = pActor->GetExtension();
            aOut.IsCopy = pExt && pExt->IsCopy();
            aOut.ActorPos[0] = pActor->position.x;
            aOut.ActorPos[1] = pActor->position.y;
            aOut.ActorPos[2] = pActor->position.z;
            if (pRoot)
            {
                aOut.RootWorld[0] = pRoot->world.translate.x;
                aOut.RootWorld[1] = pRoot->world.translate.y;
                aOut.RootWorld[2] = pRoot->world.translate.z;
            }
            if (pHead)
            {
                aOut.HeadWorld[0] = pHead->world.translate.x;
                aOut.HeadWorld[1] = pHead->world.translate.y;
                aOut.HeadWorld[2] = pHead->world.translate.z;
                aOut.HeadLocal[0] = pHead->local.translate.x;
                aOut.HeadLocal[1] = pHead->local.translate.y;
                aOut.HeadLocal[2] = pHead->local.translate.z;
                aOut.HeadScale = pHead->world.scale;
            }
            return pHead != nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    };
    auto isBad3 = [](const float v[3]) { return !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]); };

    BadHeadReport before{};
    const bool cHadBefore = s_watching.load(std::memory_order_relaxed) && readActorHead(apGraph, before);
    const bool cRet = RealLoadGraphState(apGraph, apStream);
    if (cHadBefore)
    {
        BadHeadReport after{};
        if (readActorHead(apGraph, after))
        {
            const bool cBadBefore = isBad3(before.HeadWorld) || isBad3(before.HeadLocal) || isBad3(before.RootWorld);
            const bool cBadAfter = isBad3(after.HeadWorld) || isBad3(after.HeadLocal) || isBad3(after.RootWorld);
            if (cBadBefore || cBadAfter)
            {
                spdlog::error(
                    "AudioWatch LoadGraphState(63602): form={:08X} copy={} ret={} badBefore={} badAfter={} "
                    "beforeHead=({},{},{}) afterHead=({},{},{}) afterLocal=({},{},{})",
                    after.FormId, after.IsCopy, cRet, cBadBefore, cBadAfter, before.HeadWorld[0], before.HeadWorld[1],
                    before.HeadWorld[2], after.HeadWorld[0], after.HeadWorld[1], after.HeadWorld[2],
                    after.HeadLocal[0], after.HeadLocal[1], after.HeadLocal[2]);
            }
        }
    }
    return cRet;
}

float HookComputeFreqRatio(void* apSound)
{
    const float cRatio = RealComputeFreqRatio(apSound);
    if (s_watching.load(std::memory_order_relaxed))
    {
        s_freqCalls.fetch_add(1, std::memory_order_relaxed);
        if (!std::isfinite(cRatio) || cRatio <= 0.0f || cRatio > 2.0f)
        {
            s_freqBad.fetch_add(1, std::memory_order_relaxed);
            const auto* pSound = static_cast<const BSXAudio2GameSound*>(apSound);
            RecordAnomaly({.Kind = "freq_ratio",
                           .ResourceFile = pSound ? pSound->resourceFile : 0,
                           .SoundId = pSound ? pSound->soundId : 0,
                           .Value = cRatio});
        }
    }
    return cRatio;
}

float HookComputeLinearVolume(BSXAudio2GameSound* apSound)
{
    const float cVol = RealComputeLinearVolume(apSound);
    if (s_watching.load(std::memory_order_relaxed))
    {
        s_volumeCalls.fetch_add(1, std::memory_order_relaxed);
        if (!std::isfinite(cVol) || cVol < 0.0f || cVol > 10.0f)
        {
            s_volumeBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "volume_ratio",
                           .ResourceFile = apSound ? apSound->resourceFile : 0,
                           .SoundId = apSound ? apSound->soundId : 0,
                           .Value = cVol});
        }
    }
    return cVol;
}

uintptr_t HookSetDistanceRange(BSXAudio2GameSound* apSound, float aMinDist, float aMaxDist)
{
    if (s_watching.load(std::memory_order_relaxed))
    {
        s_distRangeCalls.fetch_add(1, std::memory_order_relaxed);
        if (!std::isfinite(aMinDist) || !std::isfinite(aMaxDist) || aMaxDist <= 0.0f)
        {
            s_distRangeBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "dist_range",
                           .ResourceFile = apSound ? apSound->resourceFile : 0,
                           .SoundId = apSound ? apSound->soundId : 0,
                           .Value = aMaxDist});
        }
    }
    return RealSetDistanceRange(apSound, aMinDist, aMaxDist);
}

void HookOnCriticalError(void* apCallback, HRESULT aError)
{
    if (s_watching.load(std::memory_order_relaxed))
    {
        s_criticalErrors.fetch_add(1, std::memory_order_relaxed);
        RecordAnomaly({.Kind = "xaudio_critical_error", .DetailCode = static_cast<uint32_t>(aError)});
        RecordEvent(AudioEventKind::CriticalError, static_cast<uint32_t>(aError));
    }
    RealOnCriticalError(apCallback, aError);
}

void TapVoice(void* apVoice, const XAudio2WaveFormatEx* apFormat) noexcept;

void* HookCreateSourceVoice(BSXAudio2Audio* apAudio, void* apFormat, void* apRequests, void* apCallback, uint8_t aIsMusic)
{
    void* pVoice = RealCreateSourceVoice(apAudio, apFormat, apRequests, apCallback, aIsMusic);
    if (pVoice && !s_sourceVtable.load(std::memory_order_relaxed))
        s_sourceVtable.store(*static_cast<void***>(pVoice), std::memory_order_relaxed);
    if (s_watching.load(std::memory_order_relaxed))
    {
        TapVoice(pVoice, static_cast<const XAudio2WaveFormatEx*>(apFormat));
        s_voiceCreateCalls.fetch_add(1, std::memory_order_relaxed);
        if (!pVoice)
        {
            s_voiceCreateNull.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "create_source_voice_null"});
        }
        const uint32_t cCount = BSAudioManager::SoundCount();
        if (const auto* pFmt = static_cast<const XAudio2WaveFormatEx*>(apFormat))
        {
            const uint32_t cChBits = (static_cast<uint32_t>(pFmt->nChannels) << 16) | pFmt->wBitsPerSample;
            RecordEvent(AudioEventKind::VoiceCreate, pFmt->wFormatTag, cChBits, pFmt->nSamplesPerSec,
                        static_cast<float>(cCount), pVoice ? 1.0f : 0.0f);
        }
        uint32_t peak = s_peakSoundCount.load(std::memory_order_relaxed);
        while (cCount > peak && !s_peakSoundCount.compare_exchange_weak(peak, cCount, std::memory_order_relaxed))
        {
        }
        const uint64_t cNowMs = GetTickCount64();
        const uint64_t cWinMs = s_voiceWindowTickMs.load(std::memory_order_relaxed);
        uint32_t winCount = 1;
        if (cNowMs - cWinMs < 1000)
            winCount = s_voiceWindowCount.fetch_add(1, std::memory_order_relaxed) + 1;
        else
        {
            s_voiceWindowTickMs.store(cNowMs, std::memory_order_relaxed);
            s_voiceWindowCount.store(1, std::memory_order_relaxed);
        }
        uint32_t peakPerSec = s_peakVoicesPerSec.load(std::memory_order_relaxed);
        while (winCount > peakPerSec &&
               !s_peakVoicesPerSec.compare_exchange_weak(peakPerSec, winCount, std::memory_order_relaxed))
        {
        }
    }
    return pVoice;
}

void HookListenerSetPos(BSXAudio2AudioListener* apListener, const NiPoint3* apPos)
{
    const bool cWatch = s_watching.load(std::memory_order_relaxed);
    const bool cSameTick = cWatch && apListener && GetTickCount() == apListener->lastTick;
    RealListenerSetPos(apListener, apPos);
    if (!cWatch || !apListener)
        return;

    s_listenerPosCalls.fetch_add(1, std::memory_order_relaxed);
    if (cSameTick)
    {
        s_listenerSameTickDiv0.fetch_add(1, std::memory_order_relaxed);
        if (s_sameTickSamplesLogged.fetch_add(1, std::memory_order_relaxed) < 3)
            RecordAnomaly({.Kind = "listener_same_tick_div0", .DetailCode = 1u, .Value = apListener->speed});
    }
    if (!apPos || !Reasonable3(&apPos->x) || !Finite3(apListener->x3d.Velocity))
    {
        s_listenerPosBad.fetch_add(1, std::memory_order_relaxed);
        RecordAnomaly({.Kind = "listener_pos_or_vel",
                       .DetailCode = cSameTick ? 1u : 0u,
                       .Value = apPos ? apPos->x : apListener->speed});
    }
}

void HookListenerSetOrient(BSXAudio2AudioListener* apListener, const NiPoint3* apFront, const NiPoint3* apTop)
{
    RealListenerSetOrient(apListener, apFront, apTop);
    if (!s_watching.load(std::memory_order_relaxed) || !apListener)
        return;

    s_listenerOrientCalls.fetch_add(1, std::memory_order_relaxed);
    const bool cFinite = Finite3(apListener->x3d.OrientFront) && Finite3(apListener->x3d.OrientTop);
    const float cCross = cFinite ? CrossMag(apListener->x3d.OrientFront, apListener->x3d.OrientTop) : 0.0f;
    if (!cFinite || cCross < 1e-4f)
    {
        s_listenerOrientBad.fetch_add(1, std::memory_order_relaxed);
        RecordAnomaly({.Kind = "listener_orient", .Value = cCross});
    }
}

void HookConvertReverb(const float* apIn, uint8_t* apOut)
{
    const bool cWatch = s_watching.load(std::memory_order_relaxed);
    bool inBad = false;
    if (cWatch && apIn)
    {
        s_reverbConvertCalls.fetch_add(1, std::memory_order_relaxed);
        inBad = !std::isfinite(apIn[0]) || !std::isfinite(apIn[4]) || !std::isfinite(apIn[5]) || apIn[5] <= 0.0f ||
                !std::isfinite(apIn[7]) || !std::isfinite(apIn[9]) || apIn[9] < 0.0f ||
                !std::isfinite(apIn[10]) || !std::isfinite(apIn[11]) || !std::isfinite(apIn[12]);
        if (inBad)
        {
            s_reverbConvertBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "reverb_params_in", .Value = apIn[5]});
        }
    }
    RealConvertReverb(apIn, apOut);
    if (cWatch && !inBad && apOut)
    {
        auto f = [&](size_t aOff) {
            float v{};
            std::memcpy(&v, apOut + aOff, sizeof(v));
            return v;
        };
        const bool cOutBad = !std::isfinite(f(0)) || !std::isfinite(f(20)) || !std::isfinite(f(24)) ||
                             !std::isfinite(f(28)) || !std::isfinite(f(32)) || !std::isfinite(f(36)) ||
                             !std::isfinite(f(40)) || !std::isfinite(f(44)) || !std::isfinite(f(48)) ||
                             apOut[8] > 85 || apOut[16] > 12 || apOut[18] > 12;
        if (cOutBad)
        {
            s_reverbConvertBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "reverb_params_out", .DetailCode = apOut[8], .Value = f(40)});
        }
    }
}

void HookApplyReverbType(BSXAudio2Audio* apAudio, void* apReverbType, int32_t aDurationMs)
{
    if (s_watching.load(std::memory_order_relaxed))
    {
        s_reverbApplyCalls.fetch_add(1, std::memory_order_relaxed);
        RecordEvent(AudioEventKind::ReverbApply, static_cast<uint32_t>(aDurationMs), 0, 0, static_cast<float>(aDurationMs));
        if (aDurationMs <= 0)
        {
            s_reverbApplyBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "reverb_apply_duration", .DetailCode = static_cast<uint32_t>(aDurationMs)});
        }
    }
    RealApplyReverbType(apAudio, apReverbType, aDurationMs);
}

uint32_t HookKillAll(BSAudioManager* apMgr, bool aWait, uint32_t aTimeoutMs)
{
    if (s_watching.load(std::memory_order_relaxed))
        RecordEvent(AudioEventKind::KillAll, BSAudioManager::SoundCount(), aWait ? 1u : 0u, aTimeoutMs);
    return RealKillAll(apMgr, aWait, aTimeoutMs);
}

double HookOutputModelChanged(BSXAudio2GameSound* apSound)
{
    t_currentSound = apSound;
    const double cRet = RealOutputModelChanged(apSound);
    t_currentSound = nullptr;
    if (s_watching.load(std::memory_order_relaxed) && apSound && apSound->sourceVoice && apSound->outputModel)
    {
        s_outputModelCalls.fetch_add(1, std::memory_order_relaxed);
        const auto& cDsp = apSound->dspSettings;
        using TUsesMatrix = uint8_t (*)(const void*);
        auto* pVtable = *reinterpret_cast<TUsesMatrix**>(apSound->outputModel);
        const bool cUsesMatrix = pVtable && pVtable[2] && pVtable[2](apSound->outputModel) != 0;
        if (cDsp.SrcChannelCount > 2 && BSAudioManager::ReverbSubmixVoice())
        {
            s_outputModelBad.fetch_add(1, std::memory_order_relaxed);
            RecordAnomaly({.Kind = "output_model_reverb_oob",
                           .ResourceFile = apSound->resourceFile,
                           .SoundId = apSound->soundId,
                           .DetailCode = cDsp.SrcChannelCount});
        }
        else if (cUsesMatrix && cDsp.pMatrixCoefficients)
        {
            const uint32_t cCount = cDsp.SrcChannelCount * cDsp.DstChannelCount;
            if (cCount <= 64)
            {
                for (uint32_t i = 0; i < cCount; ++i)
                {
                    const float cCoeff = cDsp.pMatrixCoefficients[i];
                    if (!std::isfinite(cCoeff) || std::abs(cCoeff) > 1e5f)
                    {
                        s_outputModelBad.fetch_add(1, std::memory_order_relaxed);
                        RecordAnomaly({.Kind = "output_model_matrix",
                                       .ResourceFile = apSound->resourceFile,
                                       .SoundId = apSound->soundId,
                                       .DetailCode = (cDsp.SrcChannelCount << 16) | cDsp.DstChannelCount,
                                       .Value = cCoeff});
                        break;
                    }
                }
            }
        }
        if (!CheckReverbSend(apSound, "output_model_reverb_send"))
            s_outputModelBad.fetch_add(1, std::memory_order_relaxed);
    }
    return cRet;
}


// The XAudio2 boundary: the first non-finite values voices receive, with the engine function that passed them.
// IXAudio2Voice / IXAudio2SourceVoice slots (CommonLibSSE RE/I/IXAudio2Voice.h): XAudio2_7 checks none of these.
using TSetEffectParams = int32_t(COOP_XAUDIO_CALL*)(void*, uint32_t, const void*, uint32_t, uint32_t);
using TSetFilterParams = int32_t(COOP_XAUDIO_CALL*)(void*, const float*, uint32_t);
using TSetOutputFilterParams = int32_t(COOP_XAUDIO_CALL*)(void*, void*, const float*, uint32_t);
using TSetVolumeF = int32_t(COOP_XAUDIO_CALL*)(void*, float, uint32_t);
using TSetChannelVolumes = int32_t(COOP_XAUDIO_CALL*)(void*, uint32_t, const float*, uint32_t);
using TSetOutputMatrix = int32_t(COOP_XAUDIO_CALL*)(void*, void*, uint32_t, uint32_t, const float*, uint32_t);
using TSetFrequencyRatio = int32_t(COOP_XAUDIO_CALL*)(void*, float, uint32_t);

constexpr size_t cSlotSetEffectParameters = 6;
constexpr size_t cSlotSetFilterParameters = 8;
constexpr size_t cSlotSetOutputFilterParameters = 10;
constexpr size_t cSlotSetVolume = 12;
constexpr size_t cSlotSetChannelVolumes = 14;
constexpr size_t cSlotSetOutputMatrix = 16;
constexpr size_t cSlotSetFrequencyRatio = 26;

TSetEffectParams RealSetEffectParams{};
TSetFilterParams RealSetFilterParams{};
TSetOutputFilterParams RealSetOutputFilterParams{};
TSetVolumeF RealSetVolumeF{};
TSetChannelVolumes RealSetChannelVolumes{};
TSetOutputMatrix RealSetOutputMatrix{};
TSetFrequencyRatio RealSetFrequencyRatio{};

std::atomic<bool> s_boundaryHooked{};
std::atomic<uint64_t> s_boundaryCalls{};
std::atomic<uint64_t> s_boundaryBad{};
std::atomic<uint32_t> s_boundaryLogged{};

void ReportBoundary(const char* apCall, void* apReturn, void* apVoice, void* apDest, uint32_t aIndex, float aValue,
                    const float* apValues, uint32_t aCount) noexcept
{
    s_boundaryBad.fetch_add(1, std::memory_order_relaxed);
    if (s_boundaryLogged.fetch_add(1, std::memory_order_relaxed) >= 16)
        return;
    const auto cBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto cCaller = reinterpret_cast<uintptr_t>(apReturn) - cBase;
    std::string values;
    for (uint32_t i = 0; i < std::min(aCount, 16u); ++i)
        values += std::format("{}{}", i ? "," : "", apValues[i]);
    const auto* pSound = t_currentSound;
    const X3DAudioListener* pListener = BSAudioManager::Listener();
    const float cNan = std::numeric_limits<float>::quiet_NaN();
    const float* pFront = pListener ? pListener->OrientFront : nullptr;
    const float* pTop = pListener ? pListener->OrientTop : nullptr;
    const float* pPos = pListener ? pListener->Position : nullptr;
    spdlog::error("AudioWatch BOUNDARY {}: index={} value={} values=[{}] caller=SkyrimSE+{:#x} voice={} dest={} "
                  "reverb={} sound(file={:08X} id={} emitter=({},{},{}) dist={}) listener(pos=({},{},{}) "
                  "front=({},{},{}) top=({},{},{})) reverbTicks=({},{})",
                  apCall, aIndex, aValue, values, cCaller, apVoice, apDest,
                  apVoice == BSAudioManager::ReverbSubmixVoice() || apDest == BSAudioManager::ReverbSubmixVoice(),
                  pSound ? pSound->resourceFile : 0, pSound ? pSound->soundId : 0,
                  pSound ? pSound->emitterPosition[0] : cNan, pSound ? pSound->emitterPosition[1] : cNan,
                  pSound ? pSound->emitterPosition[2] : cNan, pSound ? pSound->listenerDistance : cNan,
                  pPos ? pPos[0] : cNan, pPos ? pPos[1] : cNan, pPos ? pPos[2] : cNan, pFront ? pFront[0] : cNan,
                  pFront ? pFront[1] : cNan, pFront ? pFront[2] : cNan, pTop ? pTop[0] : cNan, pTop ? pTop[1] : cNan,
                  pTop ? pTop[2] : cNan, BSAudioManager::ReverbTransitionStartTick(),
                  BSAudioManager::ReverbTransitionEndTick());
}

// First non-finite float of apValues, or -1.
int FirstNonFinite(const float* apValues, uint32_t aCount) noexcept
{
    if (!apValues)
        return -1;
    for (uint32_t i = 0; i < aCount; ++i)
        if (!std::isfinite(apValues[i]))
            return static_cast<int>(i);
    return -1;
}

void CheckBoundary(const char* apCall, void* apReturn, void* apVoice, void* apDest, const float* apValues,
                   uint32_t aCount) noexcept
{
    s_boundaryCalls.fetch_add(1, std::memory_order_relaxed);
    if (const int cBad = FirstNonFinite(apValues, aCount); cBad >= 0)
        ReportBoundary(apCall, apReturn, apVoice, apDest, cBad, apValues[cBad], apValues, aCount);
}

int32_t COOP_XAUDIO_CALL HookSetEffectParams(void* apVoice, uint32_t aEffect, const void* apParams, uint32_t aSize,
                                             uint32_t aOpSet)
{
    // XAUDIO2FX_REVERB_PARAMETERS (52 bytes): floats at 0 and 20..48, the rest ints and bytes.
    if (apParams && aSize == 52)
    {
        const auto* pBytes = static_cast<const uint8_t*>(apParams);
        float floats[10];
        std::memcpy(&floats[0], pBytes, 4);
        std::memcpy(&floats[1], pBytes + 20, 36);
        CheckBoundary("SetEffectParameters(reverb)", _ReturnAddress(), apVoice, nullptr, floats, 10);
    }
    return RealSetEffectParams(apVoice, aEffect, apParams, aSize, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetFilterParams(void* apVoice, const float* apParams, uint32_t aOpSet)
{
    // XAUDIO2_FILTER_PARAMETERS: int Type, float Frequency, float OneOverQ.
    CheckBoundary("SetFilterParameters", _ReturnAddress(), apVoice, nullptr, apParams ? apParams + 1 : nullptr, 2);
    return RealSetFilterParams(apVoice, apParams, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetOutputFilterParams(void* apVoice, void* apDest, const float* apParams, uint32_t aOpSet)
{
    CheckBoundary("SetOutputFilterParameters", _ReturnAddress(), apVoice, apDest, apParams ? apParams + 1 : nullptr, 2);
    return RealSetOutputFilterParams(apVoice, apDest, apParams, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetVolumeF(void* apVoice, float aVolume, uint32_t aOpSet)
{
    CheckBoundary("SetVolume", _ReturnAddress(), apVoice, nullptr, &aVolume, 1);
    return RealSetVolumeF(apVoice, aVolume, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetChannelVolumes(void* apVoice, uint32_t aChannels, const float* apVolumes, uint32_t aOpSet)
{
    CheckBoundary("SetChannelVolumes", _ReturnAddress(), apVoice, nullptr, apVolumes, std::min(aChannels, 64u));
    return RealSetChannelVolumes(apVoice, aChannels, apVolumes, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetOutputMatrix(void* apVoice, void* apDest, uint32_t aSrc, uint32_t aDst,
                                             const float* apMatrix, uint32_t aOpSet)
{
    CheckBoundary("SetOutputMatrix", _ReturnAddress(), apVoice, apDest, apMatrix, std::min(aSrc * aDst, 64u));
    return RealSetOutputMatrix(apVoice, apDest, aSrc, aDst, apMatrix, aOpSet);
}

int32_t COOP_XAUDIO_CALL HookSetFrequencyRatio(void* apVoice, float aRatio, uint32_t aOpSet)
{
    CheckBoundary("SetFrequencyRatio", _ReturnAddress(), apVoice, nullptr, &aRatio, 1);
    return RealSetFrequencyRatio(apVoice, aRatio, aOpSet);
}

// Hooks the functions behind a source voice's vtable and the reverb submix's SetEffectParameters, once, from Poll.
void HookVoiceBoundary() noexcept
{
    void** pSource = s_sourceVtable.load(std::memory_order_relaxed);
    auto* pReverb = BSAudioManager::ReverbSubmixVoice();
    if (s_boundaryHooked.load(std::memory_order_relaxed) || !pSource || !pReverb)
        return;
    void** pSubmix = *reinterpret_cast<void***>(pReverb);
    struct Slot
    {
        void* Target;
        void* Detour;
        void** Original;
    };
    // Submix and source voices may share an implementation (one hook then covers both).
    const Slot cSlots[] = {
        {pSubmix[cSlotSetEffectParameters], reinterpret_cast<void*>(&HookSetEffectParams), reinterpret_cast<void**>(&RealSetEffectParams)},
        {pSource[cSlotSetFilterParameters], reinterpret_cast<void*>(&HookSetFilterParams), reinterpret_cast<void**>(&RealSetFilterParams)},
        {pSource[cSlotSetOutputFilterParameters], reinterpret_cast<void*>(&HookSetOutputFilterParams), reinterpret_cast<void**>(&RealSetOutputFilterParams)},
        {pSource[cSlotSetVolume], reinterpret_cast<void*>(&HookSetVolumeF), reinterpret_cast<void**>(&RealSetVolumeF)},
        {pSource[cSlotSetChannelVolumes], reinterpret_cast<void*>(&HookSetChannelVolumes), reinterpret_cast<void**>(&RealSetChannelVolumes)},
        {pSource[cSlotSetOutputMatrix], reinterpret_cast<void*>(&HookSetOutputMatrix), reinterpret_cast<void**>(&RealSetOutputMatrix)},
        {pSource[cSlotSetFrequencyRatio], reinterpret_cast<void*>(&HookSetFrequencyRatio), reinterpret_cast<void**>(&RealSetFrequencyRatio)},
    };
    for (const auto& cSlot : cSlots)
        if (MH_CreateHook(cSlot.Target, cSlot.Detour, cSlot.Original) != MH_OK || MH_QueueEnableHook(cSlot.Target) != MH_OK)
        {
            spdlog::error("AudioWatch: could not hook XAudio2 voice function {}", cSlot.Target);
            return;
        }
    s_boundaryHooked.store(MH_ApplyQueued() == MH_OK, std::memory_order_relaxed);
    spdlog::info("AudioWatch: XAudio2 voice boundary hooked: {}", s_boundaryHooked.load(std::memory_order_relaxed));
}

class MonitorXapo
{
public:
    virtual int32_t __stdcall QueryInterface(const void* apIid, void** appInterface)
    {
        if (!appInterface)
            return E_POINTER;
        const auto* pQ = static_cast<const uint64_t*>(apIid);
        const bool cIUnknown = pQ[0] == 0x0000000000000000ULL && pQ[1] == 0x46000000000000C0ULL;
        const bool cIXapo27 = pQ[0] == 0xE897E897A90BC001ULL && pQ[1] == 0x00000000479EE455ULL;
        const bool cIXapo28 = pQ[0] == 0x48199839A410B984ULL && pQ[1] == 0xDB3A6BAE5628BEA0ULL;
        if (cIUnknown || cIXapo27 || cIXapo28)
        {
            *appInterface = this;
            AddRef();
            return 0;
        }
        *appInterface = nullptr;
        return static_cast<int32_t>(0x80004002u); // E_NOINTERFACE
    }

    virtual uint32_t __stdcall AddRef() { return m_refs.fetch_add(1, std::memory_order_relaxed) + 1; }

    virtual uint32_t __stdcall Release()
    {
        uint32_t cur = m_refs.load(std::memory_order_relaxed);
        while (cur > 1 && !m_refs.compare_exchange_weak(cur, cur - 1, std::memory_order_relaxed))
        {
        }
        return cur > 0 ? cur - 1 : 0;
    }

    virtual int32_t __stdcall GetRegistrationProperties(XapoRegistrationProperties** appProps)
    {
        if (!appProps)
            return E_POINTER;
        auto* pProps = static_cast<XapoRegistrationProperties*>(CoTaskMemAlloc(sizeof(XapoRegistrationProperties)));
        if (!pProps)
            return E_OUTOFMEMORY;
        std::memset(pProps, 0, sizeof(XapoRegistrationProperties));
        static constexpr char16_t cName[] = u"AudioWatchMonitor";
        std::copy_n(cName, std::size(cName), pProps->FriendlyName);
        pProps->MajorVersion = 1;
        pProps->MinorVersion = 0;
        pProps->Flags = 0x3F; // channels/framecount/bps/buffercount must match | inplace required & supported
        pProps->MinInputBufferCount = 1;
        pProps->MaxInputBufferCount = 1;
        pProps->MinOutputBufferCount = 1;
        pProps->MaxOutputBufferCount = 1;
        *appProps = pProps;
        return 0;
    }

    virtual int32_t __stdcall IsInputFormatSupported(const XAudio2WaveFormatEx*, const XAudio2WaveFormatEx* apReq,
                                                     XAudio2WaveFormatEx** appSupported)
    {
        return CheckFloat32Format(apReq, appSupported);
    }

    virtual int32_t __stdcall IsOutputFormatSupported(const XAudio2WaveFormatEx*, const XAudio2WaveFormatEx* apReq,
                                                      XAudio2WaveFormatEx** appSupported)
    {
        return CheckFloat32Format(apReq, appSupported);
    }

    virtual int32_t __stdcall Initialize(const void*, uint32_t) { return 0; }

    virtual void __stdcall Reset() {}

    virtual int32_t __stdcall LockForProcess(uint32_t aInCount, const XapoLockForProcessBufferParameters* apIn, uint32_t,
                                             const XapoLockForProcessBufferParameters*)
    {
        if (aInCount >= 1 && apIn && apIn[0].pFormat && apIn[0].pFormat->nChannels > 0)
            s_masterChannels.store(apIn[0].pFormat->nChannels, std::memory_order_relaxed);
        return 0;
    }

    virtual void __stdcall UnlockForProcess() {}

    virtual void __stdcall Process(uint32_t aInCount, const XapoProcessBufferParameters* apIn, uint32_t,
                                   XapoProcessBufferParameters*, int32_t aIsEnabled)
    {
        if (!s_watching.load(std::memory_order_relaxed) || !aIsEnabled || aInCount < 1 || !apIn)
            return;

        s_masterCallbacks.fetch_add(1, std::memory_order_relaxed);
        if (apIn[0].BufferFlags != 1 || !apIn[0].pBuffer || apIn[0].ValidFrameCount == 0)
        {
            s_masterSilentCallbacks.fetch_add(1, std::memory_order_relaxed);
            const uint32_t cStreak = s_masterSilentStreak.fetch_add(1, std::memory_order_relaxed) + 1;
            UpdateMaxU32(s_masterMaxSilentStreak, cStreak);
            StoreFloatAtomic(s_masterLastRmsBits, 0.0f);
            return;
        }

        const uint32_t cChannels = s_masterChannels.load(std::memory_order_relaxed);
        const uint32_t cFrames = apIn[0].ValidFrameCount;
        s_masterFrames.fetch_add(cFrames, std::memory_order_relaxed);
        const size_t cTotal = static_cast<size_t>(cFrames) * cChannels;
        const float* pSamples = static_cast<const float*>(apIn[0].pBuffer);

        const PcmScan cScan = ScanPcmBuffer(pSamples, cTotal);
        if (cScan.Nan)
            s_masterNan.fetch_add(cScan.Nan, std::memory_order_relaxed);
        if (cScan.Inf)
            s_masterInf.fetch_add(cScan.Inf, std::memory_order_relaxed);
        if (cScan.Over10)
            s_masterOver10.fetch_add(cScan.Over10, std::memory_order_relaxed);
        if (cScan.Over1e6)
            s_masterOver1e6.fetch_add(cScan.Over1e6, std::memory_order_relaxed);

        const float cStoredRms = cScan.Nan ? std::numeric_limits<float>::quiet_NaN()
                                           : (cScan.Inf ? std::numeric_limits<float>::infinity() : cScan.Rms);
        StoreFloatAtomic(s_masterLastRmsBits, cStoredRms);
        if (cScan.PeakAbs > 0.0f)
            UpdateMaxFloatAtomic(s_masterPeakAbsBits, cScan.PeakAbs);

        if (cScan.AllZero)
        {
            s_masterSilentCallbacks.fetch_add(1, std::memory_order_relaxed);
            const uint32_t cStreak = s_masterSilentStreak.fetch_add(1, std::memory_order_relaxed) + 1;
            UpdateMaxU32(s_masterMaxSilentStreak, cStreak);
        }
        else
        {
            s_masterSilentStreak.store(0, std::memory_order_relaxed);
        }

        if ((cScan.Nan || cScan.Inf || cScan.Over10) &&
            s_masterAnomaliesLogged.fetch_add(1, std::memory_order_relaxed) < 16)
        {
            const char* pBadKind = cScan.Nan ? "master_pcm_nan" : (cScan.Inf ? "master_pcm_inf" : "master_pcm_clip");
            const uint32_t cBadCount = cScan.Nan ? cScan.Nan : (cScan.Inf ? cScan.Inf : cScan.Over10);
            RecordAnomaly({.Kind = pBadKind, .DetailCode = cBadCount, .Value = cScan.PeakAbs});
        }
    }

    virtual uint32_t __stdcall CalcInputFrames(uint32_t aOutputFrameCount) { return aOutputFrameCount; }
    virtual uint32_t __stdcall CalcOutputFrames(uint32_t aInputFrameCount) { return aInputFrameCount; }

private:
    static int32_t CheckFloat32Format(const XAudio2WaveFormatEx* apReq, XAudio2WaveFormatEx** appSupported) noexcept
    {
        if (!apReq)
            return E_POINTER;
        const bool cFloat32 = (apReq->wFormatTag == 3 || apReq->wFormatTag == 0xFFFE) && apReq->wBitsPerSample == 32;
        if (cFloat32)
        {
            if (appSupported)
                *appSupported = nullptr;
            return 0;
        }
        if (appSupported)
        {
            auto* pOut = static_cast<XAudio2WaveFormatEx*>(CoTaskMemAlloc(sizeof(XAudio2WaveFormatEx)));
            if (pOut)
            {
                pOut->wFormatTag = 3; // WAVE_FORMAT_IEEE_FLOAT
                pOut->nChannels = apReq->nChannels;
                pOut->nSamplesPerSec = apReq->nSamplesPerSec;
                pOut->wBitsPerSample = 32;
                pOut->nBlockAlign = static_cast<uint16_t>(apReq->nChannels * 4);
                pOut->nAvgBytesPerSec = apReq->nSamplesPerSec * pOut->nBlockAlign;
                pOut->cbSize = 0;
            }
            *appSupported = pOut;
        }
        return static_cast<int32_t>(0x88970001u); // XAPO_E_FORMAT_UNSUPPORTED
    }

    std::atomic<uint32_t> m_refs{1};
};

MonitorXapo s_monitorXapo;

// A source voice's own monitor: its decoded float output, before mixing. The first voice that yields NaN or Inf names
// the sound whose data or decode went bad (PCM16 cannot; xWMA decodes to floats).
std::atomic<uint64_t> s_tapVoices{};
std::atomic<uint64_t> s_tapBadVoices{};
std::atomic<uint32_t> s_tapLogged{};

class VoiceTap final : public MonitorXapo
{
public:
    VoiceTap(uint16_t aFormatTag, uint32_t aRate, uint16_t aChannels, uint32_t aFile, uint32_t aSoundId) noexcept
        : m_formatTag(aFormatTag)
        , m_rate(aRate)
        , m_channels(aChannels)
        , m_file(aFile)
        , m_soundId(aSoundId)
    {
    }

    uint32_t __stdcall AddRef() override { return m_tapRefs.fetch_add(1, std::memory_order_relaxed) + 1; }

    uint32_t __stdcall Release() override
    {
        const uint32_t cLeft = m_tapRefs.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (cLeft == 0)
            delete this;
        return cLeft;
    }

    int32_t __stdcall LockForProcess(uint32_t aInCount, const XapoLockForProcessBufferParameters* apIn, uint32_t,
                                     const XapoLockForProcessBufferParameters*) override
    {
        if (aInCount >= 1 && apIn && apIn[0].pFormat)
            m_channels = apIn[0].pFormat->nChannels;
        return 0;
    }

    void __stdcall Process(uint32_t aInCount, const XapoProcessBufferParameters* apIn, uint32_t,
                           XapoProcessBufferParameters*, int32_t aIsEnabled) override
    {
        if (m_reported || !aIsEnabled || aInCount < 1 || !apIn || apIn[0].BufferFlags != 1 || !apIn[0].pBuffer)
            return;
        const auto cScan = ScanPcmBuffer(static_cast<const float*>(apIn[0].pBuffer),
                                         static_cast<size_t>(apIn[0].ValidFrameCount) * m_channels);
        ++m_passes;
        if (!cScan.Nan && !cScan.Inf)
            return;
        m_reported = true;
        s_tapBadVoices.fetch_add(1, std::memory_order_relaxed);
        if (s_tapLogged.fetch_add(1, std::memory_order_relaxed) < 16)
            spdlog::error("AudioWatch VOICE NAN: format={:#x} rate={} channels={} file={:08X} id={} nan={} inf={} "
                          "after {} clean passes",
                          m_formatTag, m_rate, m_channels, m_file, m_soundId, cScan.Nan, cScan.Inf, m_passes - 1);
    }

private:
    std::atomic<uint32_t> m_tapRefs{1};
    uint16_t m_formatTag;
    uint32_t m_rate;
    uint16_t m_channels;
    uint32_t m_file;
    uint32_t m_soundId;
    uint64_t m_passes{};
    bool m_reported{};
};

// Gives a new source voice its tap; the voice holds the only reference and frees it with itself.
void TapVoice(void* apVoice, const XAudio2WaveFormatEx* apFormat) noexcept
{
    if (!apVoice || !apFormat)
        return;
    const auto* pSound = t_currentSound;
    auto* pTap = new VoiceTap(apFormat->wFormatTag, apFormat->nSamplesPerSec, apFormat->nChannels,
                              pSound ? pSound->resourceFile : 0, pSound ? pSound->soundId : 0);
    XAudio2EffectDescriptor desc{.pEffect = pTap, .InitialState = 1, .OutputChannels = apFormat->nChannels};
    XAudio2EffectChain chain{.EffectCount = 1, .pEffectDescriptors = &desc};
    if (static_cast<IXAudio2VoiceMin*>(apVoice)->SetEffectChain(&chain) >= 0)
        s_tapVoices.fetch_add(1, std::memory_order_relaxed);
    pTap->Release();
}

uint8_t HookPrepare(BSXAudio2GameSound* apSound)
{
    t_currentSound = apSound;
    const uint8_t cRet = RealPrepare(apSound);
    t_currentSound = nullptr;
    return cRet;
}

void AttachMasterXapo() noexcept
{
    if (s_masterXapoAttached.load(std::memory_order_relaxed))
        return;
    BSXAudio2Audio* pPlat = BSAudioManager::Platform();
    if (!pPlat || !pPlat->masteringVoice)
    {
        s_masterXapoHr.store(E_POINTER, std::memory_order_relaxed);
        return;
    }
    XAudio2VoiceDetails details{};
    pPlat->masteringVoice->GetVoiceDetails(&details);
    const uint32_t cOutCh = details.InputChannels ? details.InputChannels : (pPlat->speakerChannels ? pPlat->speakerChannels : 2);
    s_masterChannels.store(cOutCh, std::memory_order_relaxed);
    XAudio2EffectDescriptor desc{.pEffect = &s_monitorXapo, .InitialState = 1, .OutputChannels = cOutCh};
    XAudio2EffectChain chain{.EffectCount = 1, .pEffectDescriptors = &desc};
    const int32_t cHr = pPlat->masteringVoice->SetEffectChain(&chain);
    s_masterXapoHr.store(cHr, std::memory_order_relaxed);
    s_masterXapoAttached.store(cHr >= 0, std::memory_order_relaxed);
}

void DetachMasterXapo() noexcept
{
    if (!s_masterXapoAttached.exchange(false, std::memory_order_relaxed))
        return;
    if (BSXAudio2Audio* pPlat = BSAudioManager::Platform(); pPlat && pPlat->masteringVoice)
        pPlat->masteringVoice->SetEffectChain(nullptr);
}

void HookAudioShutdown(BSXAudio2Audio* apAudio)
{
    s_watching.store(false, std::memory_order_relaxed);
    DetachMasterXapo();
    OsAudioMonitor::Stop();
    RealAudioShutdown(apAudio);
}

uint64_t TotalEngineBad() noexcept
{
    return s_emitterBad.load(std::memory_order_relaxed) + s_emitterSetPosBad.load(std::memory_order_relaxed) +
           s_freqBad.load(std::memory_order_relaxed) + s_volumeBad.load(std::memory_order_relaxed) +
           s_distRangeBad.load(std::memory_order_relaxed) + s_voiceCreateNull.load(std::memory_order_relaxed) +
           s_listenerPosBad.load(std::memory_order_relaxed) + s_listenerOrientBad.load(std::memory_order_relaxed) +
           s_reverbConvertBad.load(std::memory_order_relaxed) + s_reverbApplyBad.load(std::memory_order_relaxed) +
           s_outputModelBad.load(std::memory_order_relaxed) + s_boundaryBad.load(std::memory_order_relaxed);
}

float ReadClockSpeed() noexcept
{
    VersionDbPtr<void> clockSpeed(388442);
    return clockSpeed.GetPtr() ? *static_cast<const float*>(clockSpeed.GetPtr()) : 1.0f;
}

nlohmann::json MasterXapoJson();

bool Install()
{
    static bool s_installed = false;
    if (s_installed)
        return true;

    VersionDbPtr<void> is3D(67879);
    s_is3DSound = reinterpret_cast<TIs3DSound*>(is3D.GetPtr());
    if (!s_is3DSound)
        return false;

    struct HookSpec
    {
        uint64_t Id;
        void* Detour;
        void** Original;
    } const cSpecs[] = {
        {68005, reinterpret_cast<void*>(&HookUpdateEmitterPos), reinterpret_cast<void**>(&RealUpdateEmitterPos)},
        {67890, reinterpret_cast<void*>(&HookComputeFreqRatio), reinterpret_cast<void**>(&RealComputeFreqRatio)},
        {67873, reinterpret_cast<void*>(&HookComputeLinearVolume), reinterpret_cast<void**>(&RealComputeLinearVolume)},
        {68009, reinterpret_cast<void*>(&HookSetDistanceRange), reinterpret_cast<void**>(&RealSetDistanceRange)},
        {67946, reinterpret_cast<void*>(&HookOnCriticalError), reinterpret_cast<void**>(&RealOnCriticalError)},
        {67955, reinterpret_cast<void*>(&HookCreateSourceVoice), reinterpret_cast<void**>(&RealCreateSourceVoice)},
        {67992, reinterpret_cast<void*>(&HookListenerSetPos), reinterpret_cast<void**>(&RealListenerSetPos)},
        {67993, reinterpret_cast<void*>(&HookListenerSetOrient), reinterpret_cast<void**>(&RealListenerSetOrient)},
        {67988, reinterpret_cast<void*>(&HookConvertReverb), reinterpret_cast<void**>(&RealConvertReverb)},
        {67958, reinterpret_cast<void*>(&HookApplyReverbType), reinterpret_cast<void**>(&RealApplyReverbType)},
        {68021, reinterpret_cast<void*>(&HookOutputModelChanged), reinterpret_cast<void**>(&RealOutputModelChanged)},
        {67668, reinterpret_cast<void*>(&HookKillAll), reinterpret_cast<void**>(&RealKillAll)},
        {67953, reinterpret_cast<void*>(&HookAudioShutdown), reinterpret_cast<void**>(&RealAudioShutdown)},
        {67717, reinterpret_cast<void*>(&HookComposeMessage), reinterpret_cast<void**>(&RealComposeMessage)},
        {63602, reinterpret_cast<void*>(&HookLoadGraphState), reinterpret_cast<void**>(&RealLoadGraphState)},
        {68003, reinterpret_cast<void*>(&HookPrepare), reinterpret_cast<void**>(&RealPrepare)},
    };
    for (const auto& cSpec : cSpecs)
    {
        VersionDbPtr<void> target(cSpec.Id);
        if (!target.GetPtr() || MH_CreateHook(target.GetPtr(), cSpec.Detour, cSpec.Original) != MH_OK ||
            MH_QueueEnableHook(target.GetPtr()) != MH_OK)
            return false;
    }
    if (MH_ApplyQueued() != MH_OK)
        return false;
    s_installed = true;
    return true;
}

nlohmann::json Vec3Json(const float* apVec)
{
    auto val = [](float aV) -> nlohmann::json { return std::isfinite(aV) ? nlohmann::json(aV) : nlohmann::json(aV > 0 ? "inf" : (aV < 0 ? "-inf" : "nan")); };
    return {val(apVec[0]), val(apVec[1]), val(apVec[2])};
}

nlohmann::json FloatJson(float aV)
{
    if (std::isfinite(aV))
        return aV;
    return std::isnan(aV) ? "nan" : (aV > 0 ? "inf" : "-inf");
}

nlohmann::json MasterXapoJson()
{
    return {
        {"attached", s_masterXapoAttached.load(std::memory_order_relaxed)},
        {"hr", s_masterXapoHr.load(std::memory_order_relaxed)},
        {"channels", s_masterChannels.load(std::memory_order_relaxed)},
        {"callbacks", s_masterCallbacks.load(std::memory_order_relaxed)},
        {"frames", s_masterFrames.load(std::memory_order_relaxed)},
        {"last_rms", FloatJson(LoadFloatAtomic(s_masterLastRmsBits))},
        {"peak_abs", FloatJson(LoadFloatAtomic(s_masterPeakAbsBits))},
        {"nan", s_masterNan.load(std::memory_order_relaxed)},
        {"inf", s_masterInf.load(std::memory_order_relaxed)},
        {"over_10", s_masterOver10.load(std::memory_order_relaxed)},
        {"over_1e6", s_masterOver1e6.load(std::memory_order_relaxed)},
        {"silent_callbacks", s_masterSilentCallbacks.load(std::memory_order_relaxed)},
        {"silent_streak", s_masterSilentStreak.load(std::memory_order_relaxed)},
        {"max_silent_streak", s_masterMaxSilentStreak.load(std::memory_order_relaxed)},
    };
}

nlohmann::json EventsJson(const std::vector<AudioEvent>& acEvents)
{
    auto out = nlohmann::json::array();
    for (const auto& cEv : acEvents)
    {
        out.push_back({
            {"t_us", cEv.TimeUs},
            {"kind", AudioEventKindName(cEv.Kind)},
            {"a", cEv.A},
            {"b", cEv.B},
            {"c", cEv.C},
            {"f0", FloatJson(cEv.F0)},
            {"f1", FloatJson(cEv.F1)},
        });
    }
    return out;
}

nlohmann::json RecentEventsJson()
{
    std::vector<AudioEvent> events;
    {
        std::scoped_lock _{s_mutex};
        events = s_eventRing.Snapshot();
    }
    return EventsJson(events);
}

nlohmann::json OsAudioJson(const OsAudioSnapshot& acOs)
{
    return {
        {"hr", acOs.Hr},
        {"device_name", acOs.DeviceName},
        {"device_state", acOs.DeviceState},
        {"mix_sample_rate", acOs.MixSampleRate},
        {"mix_channels", acOs.MixChannels},
        {"endpoint_muted", acOs.EndpointMuted},
        {"endpoint_volume", FloatJson(acOs.EndpointVolume)},
        {"session_found", acOs.SessionFound},
        {"session_muted", acOs.SessionMuted},
        {"session_volume", FloatJson(acOs.SessionVolume)},
        {"session_state", acOs.SessionState},
        {"last_disconnect_reason", acOs.LastDisconnectReason},
        {"event_count", acOs.EventCount},
    };
}

struct ActiveSoundSample
{
    uint32_t SoundId{};
    uint32_t ResourceFile{};
    uint32_t Flags{};
    float Volume{};
    float ListenerDist{};
    float Emitter[3]{};
    bool HasVoice{};
};

bool TryReadActiveEntry(const BSSoundHashEntry* apEntry, const void* apSentinel, ActiveSoundSample* apOut) noexcept
{
    __try
    {
        if (!apEntry->next || apEntry->next == apSentinel || !apEntry->value)
            return false;
        const BSXAudio2GameSound* pSnd = apEntry->value;
        apOut->SoundId = pSnd->soundId;
        apOut->ResourceFile = pSnd->resourceFile;
        apOut->Flags = pSnd->flags;
        apOut->Volume = pSnd->volume;
        apOut->ListenerDist = pSnd->listenerDistance;
        std::copy_n(pSnd->emitterPosition, 3, apOut->Emitter);
        apOut->HasVoice = pSnd->sourceVoice != nullptr;
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

nlohmann::json SampleActiveSounds(const BSAudioManager* apMgr)
{
    auto out = nlohmann::json::array();
    if (!apMgr || !apMgr->activeSounds.entries || apMgr->activeSounds.capacity == 0 ||
        apMgr->activeSounds.capacity > 4096)
        return out;
    const auto* pEntries = static_cast<const BSSoundHashEntry*>(apMgr->activeSounds.entries);
    const uint32_t cLimit = std::min(apMgr->activeSounds.capacity, 2048u);
    for (uint32_t i = 0; i < cLimit && out.size() < 32; ++i)
    {
        ActiveSoundSample sample{};
        if (TryReadActiveEntry(pEntries + i, apMgr->activeSounds.sentinel, &sample))
        {
            out.push_back({
                {"sound_id", sample.SoundId},
                {"resource_file", std::format("{:08X}", sample.ResourceFile)},
                {"flags", sample.Flags},
                {"volume", FloatJson(sample.Volume)},
                {"listener_dist", FloatJson(sample.ListenerDist)},
                {"emitter", Vec3Json(sample.Emitter)},
                {"has_voice", sample.HasVoice},
            });
        }
    }
    return out;
}

nlohmann::json ReadState(Harness&, const nlohmann::json&)
{
    BSAudioManager* pMgr = BSAudioManager::Get();
    BSXAudio2Audio* pPlat = BSAudioManager::Platform();
    nlohmann::json out = {
        {"ok", true},
        {"clock_speed", FloatJson(ReadClockSpeed())},
        {"sound_count", BSAudioManager::SoundCount()},
        {"load_task_count", BSAudioManager::LoadTaskCount()},
        {"has_reverb_voice", BSAudioManager::ReverbSubmixVoice() != nullptr},
        {"master_xapo", MasterXapoJson()},
    };
    if (pMgr)
    {
        out["manager"] = {
            {"flags", pMgr->flags},
            {"master_volume", FloatJson(pMgr->masterVolume)},
            {"active_sounds", pMgr->activeSounds.capacity - pMgr->activeSounds.free},
            {"active_capacity", pMgr->activeSounds.capacity},
            {"state_map", pMgr->stateMap.capacity - pMgr->stateMap.free},
            {"moving_sounds", pMgr->movingSounds.capacity - pMgr->movingSounds.free},
            {"cache_size", pMgr->audioCacheSize},
            {"thread_stop", pMgr->ownerThread ? pMgr->ownerThread->stopRequested : false},
            {"thread_suspended", pMgr->ownerThread ? pMgr->ownerThread->suspended : false},
            {"thread_sleep_ms", pMgr->ownerThread ? pMgr->ownerThread->sleepMs : 0},
        };
    }
    if (pPlat)
    {
        nlohmann::json xaudioJson = {
            {"sample_rate", pPlat->outputFormat.Format.nSamplesPerSec},
            {"channels", pPlat->outputFormat.Format.nChannels},
            {"speaker_channels", pPlat->speakerChannels},
            {"has_xaudio", pPlat->xaudio != nullptr},
            {"has_mastering_voice", pPlat->masteringVoice != nullptr},
        };
        if (pPlat->xaudio)
        {
            XAudio2DeviceDetails details{};
            if (pPlat->xaudio->GetDeviceDetails(0, &details) >= 0)
                xaudioJson["device_name"] = Wide16ToUtf8(details.DisplayName);
            XAudio2PerformanceData perf{};
            pPlat->xaudio->GetPerformanceData(&perf);
            xaudioJson["perf"] = {
                {"active_source_voices", perf.ActiveSourceVoiceCount},
                {"total_source_voices", perf.TotalSourceVoiceCount},
                {"active_submix_voices", perf.ActiveSubmixVoiceCount},
                {"active_resamplers", perf.ActiveResamplerCount},
                {"active_matrix_mix", perf.ActiveMatrixMixCount},
                {"glitches", perf.GlitchesSinceEngineStarted},
                {"memory_bytes", perf.MemoryUsageInBytes},
                {"latency_samples", perf.CurrentLatencyInSamples},
                {"audio_cycles", perf.AudioCyclesSinceLastQuery},
                {"total_cycles", perf.TotalCyclesSinceLastQuery},
            };
        }
        out["xaudio2"] = std::move(xaudioJson);
        if (const BSXAudio2AudioListener* pListener = pPlat->audioListener)
        {
            const bool cFinite = Finite3(pListener->x3d.OrientFront) && Finite3(pListener->x3d.OrientTop) &&
                                 Finite3(pListener->x3d.Position) && Finite3(pListener->x3d.Velocity) && std::isfinite(pListener->speed);
            out["listener"] = {
                {"pos", Vec3Json(pListener->x3d.Position)},
                {"front", Vec3Json(pListener->x3d.OrientFront)},
                {"top", Vec3Json(pListener->x3d.OrientTop)},
                {"vel", Vec3Json(pListener->x3d.Velocity)},
                {"speed", FloatJson(pListener->speed)},
                {"last_tick", pListener->lastTick},
                {"cross_mag", FloatJson(CrossMag(pListener->x3d.OrientFront, pListener->x3d.OrientTop))},
                {"finite", cFinite},
            };
        }
    }
    out["os_audio"] = OsAudioJson(OsAudioMonitor::Query());
    out["active_sounds_sample"] = SampleActiveSounds(pMgr);
    out["recent_events"] = RecentEventsJson();
    return out;
}

// Resets the counters and starts watching: audio_watch start, and Poll once the engine's audio is up.
bool StartWatching() noexcept
{
    if (!Install())
        return false;
    {
        std::scoped_lock _{s_mutex};
        s_anomalies.clear();
        s_eventRing.Clear();
    }
    s_dropped = 0;
    s_emitterUpdates = s_emitterBad = 0;
    s_emitterSetPosBad = EmitterGuard::Last().Count;
    s_freqCalls = s_freqBad = 0;
    s_volumeCalls = s_volumeBad = 0;
    s_distRangeCalls = s_distRangeBad = 0;
    s_criticalErrors = 0;
    s_voiceCreateCalls = s_voiceCreateNull = 0;
    s_peakSoundCount = BSAudioManager::SoundCount();
    s_peakVoicesPerSec = 0;
    s_voiceWindowTickMs = GetTickCount64();
    s_voiceWindowCount = 0;
    s_listenerPosCalls = s_listenerSameTickDiv0 = s_listenerPosBad = 0;
    s_sameTickSamplesLogged = 0;
    s_listenerOrientCalls = s_listenerOrientBad = 0;
    s_reverbConvertCalls = s_reverbConvertBad = 0;
    s_reverbApplyCalls = s_reverbApplyBad = 0;
    s_outputModelCalls = s_outputModelBad = 0;
    s_masterCallbacks = s_masterFrames = 0;
    StoreFloatAtomic(s_masterLastRmsBits, 0.0f);
    StoreFloatAtomic(s_masterPeakAbsBits, 0.0f);
    s_masterNan = s_masterInf = s_masterOver10 = s_masterOver1e6 = 0;
    s_masterSilentCallbacks = 0;
    s_masterSilentStreak = s_masterMaxSilentStreak = 0;
    s_masterAnomaliesLogged = 0;
    s_lastClockSpeed = ReadClockSpeed();
    s_lastWatchdogMs = NowMs();
    s_watchdog.Reset(s_lastWatchdogMs);
    OsAudioMonitor::Start(&OnOsAudioEvent);
    AttachMasterXapo();
    s_watching.store(true, std::memory_order_relaxed);
    return true;
}

nlohmann::json WatchCmd(Harness&, const nlohmann::json& acRequest)
{
    const std::string cAction = acRequest.value("action", "read");
    if (cAction == "start")
    {
        if (!StartWatching())
            return Error("could not install AudioWatch hooks");
    }
    else if (cAction == "stop")
    {
        s_watching.store(false, std::memory_order_relaxed);
        DetachMasterXapo();
        OsAudioMonitor::Stop();
    }
    else if (cAction != "read")
    {
        return Error("action must be start, read, or stop");
    }

    std::vector<Anomaly> taken;
    {
        std::scoped_lock _{s_mutex};
        taken = std::exchange(s_anomalies, {});
    }
    auto anomaliesJson = nlohmann::json::array();
    for (const auto& cEntry : taken)
    {
        anomaliesJson.push_back({
            {"t_us", cEntry.TimeUs},
            {"kind", cEntry.Kind ? cEntry.Kind : ""},
            {"resource_file", std::format("{:08X}", cEntry.ResourceFile)},
            {"sound_id", cEntry.SoundId},
            {"detail", cEntry.DetailCode},
            {"value", FloatJson(cEntry.Value)},
            {"emitter", Vec3Json(cEntry.Emitter.data())},
            {"listener_pos", Vec3Json(cEntry.ListenerPos.data())},
            {"listener_front", Vec3Json(cEntry.ListenerFront.data())},
            {"listener_top", Vec3Json(cEntry.ListenerTop.data())},
            {"listener_vel", Vec3Json(cEntry.ListenerVel.data())},
        });
    }
    return {
        {"ok", true},
        {"watching", s_watching.load(std::memory_order_relaxed)},
        {"counters",
         {
             {"emitter_updates", s_emitterUpdates.load(std::memory_order_relaxed)},
             {"emitter_bad", s_emitterBad.load(std::memory_order_relaxed)},
             {"emitter_set_pos_bad", s_emitterSetPosBad.load(std::memory_order_relaxed)},
             {"freq_calls", s_freqCalls.load(std::memory_order_relaxed)},
             {"freq_bad", s_freqBad.load(std::memory_order_relaxed)},
             {"volume_calls", s_volumeCalls.load(std::memory_order_relaxed)},
             {"volume_bad", s_volumeBad.load(std::memory_order_relaxed)},
             {"dist_range_calls", s_distRangeCalls.load(std::memory_order_relaxed)},
             {"dist_range_bad", s_distRangeBad.load(std::memory_order_relaxed)},
             {"critical_errors", s_criticalErrors.load(std::memory_order_relaxed)},
             {"voice_create_calls", s_voiceCreateCalls.load(std::memory_order_relaxed)},
             {"boundary_hooked", s_boundaryHooked.load(std::memory_order_relaxed)},
             {"boundary_calls", s_boundaryCalls.load(std::memory_order_relaxed)},
             {"boundary_bad", s_boundaryBad.load(std::memory_order_relaxed)},
             {"voice_create_null", s_voiceCreateNull.load(std::memory_order_relaxed)},
             {"peak_sound_count", s_peakSoundCount.load(std::memory_order_relaxed)},
             {"peak_voices_per_sec", s_peakVoicesPerSec.load(std::memory_order_relaxed)},
             {"listener_pos_calls", s_listenerPosCalls.load(std::memory_order_relaxed)},
             {"listener_same_tick_div0", s_listenerSameTickDiv0.load(std::memory_order_relaxed)},
             {"listener_pos_bad", s_listenerPosBad.load(std::memory_order_relaxed)},
             {"listener_orient_calls", s_listenerOrientCalls.load(std::memory_order_relaxed)},
             {"listener_orient_bad", s_listenerOrientBad.load(std::memory_order_relaxed)},
             {"reverb_convert_calls", s_reverbConvertCalls.load(std::memory_order_relaxed)},
             {"reverb_convert_bad", s_reverbConvertBad.load(std::memory_order_relaxed)},
             {"reverb_apply_calls", s_reverbApplyCalls.load(std::memory_order_relaxed)},
             {"reverb_apply_bad", s_reverbApplyBad.load(std::memory_order_relaxed)},
             {"output_model_calls", s_outputModelCalls.load(std::memory_order_relaxed)},
             {"output_model_bad", s_outputModelBad.load(std::memory_order_relaxed)},
             {"dropped", s_dropped.exchange(0, std::memory_order_relaxed)},
         }},
        {"master_xapo", MasterXapoJson()},
        {"os_audio", OsAudioJson(OsAudioMonitor::Query())},
        {"recent_events", RecentEventsJson()},
        {"anomalies", std::move(anomaliesJson)},
    };
}

// audio_stress: every sound descriptor (SNDR) played at the player in turn, a few a frame, each stopped after hold_ms,
// so sound files load, decode and unload as fast as the engine takes them.
struct StressSound
{
    BSSoundHandle Handle;
    int64_t StartMs;
};
struct Stress
{
    bool Active{};
    uint32_t PerFrame{4};
    int64_t HoldMs{300};
    uint32_t Next{};
    uint64_t Played{};
    uint64_t Failed{};
    uint32_t Laps{};
    std::vector<StressSound> Playing;
    // Voice mode: `actor` stops its line and says the next of `voices` every hold_ms, as a copy does on each
    // NotifyDialogue (SpeechService: StopCurrentDialogue, then Actor::SpeakSound 37542).
    uint32_t VoiceActor{};
    std::vector<std::string> Voices;
    uint32_t NextVoice{};
    int64_t LastVoiceMs{};
    uint64_t Said{};
} s_stress;

void VoiceStep(int64_t aNow) noexcept
{
    if (!s_stress.VoiceActor || s_stress.Voices.empty() || aNow - s_stress.LastVoiceMs < s_stress.HoldMs)
        return;
    auto* pActor = Cast<Actor>(TESForm::GetById(s_stress.VoiceActor));
    if (!pActor || !pActor->currentProcess || !pActor->GetNiNode())
        return;
    s_stress.LastVoiceMs = aNow;
    pActor->StopCurrentDialogue(true);
    pActor->SpeakSound(s_stress.Voices[s_stress.NextVoice++ % s_stress.Voices.size()].c_str());
    ++s_stress.Said;
}

void StressStep() noexcept
{
    if (!s_stress.Active)
        return;
    const int64_t cNow = NowMs();
    VoiceStep(cNow);
    if (s_stress.PerFrame == 0)
        return;
    std::erase_if(s_stress.Playing, [&](StressSound& aSound) {
        if (cNow - aSound.StartMs < s_stress.HoldMs)
            return false;
        aSound.Handle.Stop();
        return true;
    });
    auto* pMods = ModManager::Get();
    auto* pMgr = BSAudioManager::Get();
    auto* pPlayer = PlayerCharacter::Get();
    if (!pMods || !pMgr || !pPlayer || pMods->soundDescriptors.length == 0)
        return;
    const auto& cAll = pMods->soundDescriptors;
    for (uint32_t i = 0; i < s_stress.PerFrame; ++i)
    {
        if (s_stress.Next >= cAll.length)
        {
            s_stress.Next = 0;
            ++s_stress.Laps;
        }
        TESForm* pForm = cAll[s_stress.Next++];
        if (!pForm)
            continue;
        StressSound sound{.StartMs = cNow};
        // The BSISoundDescriptor base of BGSSoundDescriptorForm (CommonLibSSE-NG: TESForm 0x00, BSISoundDescriptor 0x20).
        void* pDescriptor = reinterpret_cast<uint8_t*>(pForm) + 0x20;
        const auto& cPos = pPlayer->position;
        if (!pMgr->GetSoundHandle(sound.Handle, pDescriptor, 0x1A) ||
            !sound.Handle.SetPosition(cPos.x + 64.f * static_cast<float>(i % 3), cPos.y + 64.f, cPos.z + 100.f) ||
            !sound.Handle.Play())
        {
            ++s_stress.Failed;
            continue;
        }
        ++s_stress.Played;
        s_stress.Playing.push_back(sound);
    }
}

nlohmann::json StressCmd(Harness&, const nlohmann::json& acRequest)
{
    const std::string cAction = acRequest.value("action", "read");
    if (cAction == "start")
    {
        s_stress.PerFrame = acRequest.value("per_frame", 4u);
        s_stress.HoldMs = acRequest.value("hold_ms", 300);
        s_stress.VoiceActor = static_cast<uint32_t>(std::stoul(acRequest.value("actor", std::string("0")), nullptr, 16));
        s_stress.Voices = acRequest.value("voices", std::vector<std::string>{});
        s_stress.Active = true;
    }
    else if (cAction == "stop")
    {
        s_stress.Active = false;
        for (auto& sound : s_stress.Playing)
            sound.Handle.Stop();
        s_stress.Playing.clear();
    }
    const auto* pMods = ModManager::Get();
    return {{"ok", true},
            {"active", s_stress.Active},
            {"descriptors", pMods ? pMods->soundDescriptors.length : 0},
            {"next", s_stress.Next},
            {"laps", s_stress.Laps},
            {"played", s_stress.Played},
            {"failed", s_stress.Failed},
            {"said", s_stress.Said},
            {"playing", s_stress.Playing.size()},
            {"tapped_voices", s_tapVoices.load(std::memory_order_relaxed)},
            {"nan_voices", s_tapBadVoices.load(std::memory_order_relaxed)},
            {"master_nan", s_masterNan.load(std::memory_order_relaxed)},
            {"boundary_bad", s_boundaryBad.load(std::memory_order_relaxed)}};
}

constexpr TestHarness::Command cCommands[] = {
    {"audio_state", false, &ReadState},
    {"audio_watch", false, &WatchCmd},
    {"audio_stress", true, &StressCmd},
};
} // namespace

std::span<const TestHarness::Command> Commands()
{
    return cCommands;
}

void Poll()
{
    // Armed in every test build once XAudio2 and the reverb voice exist (67952), so a mute anywhere is caught.
    static bool s_armTried = false;
    if (!s_armTried && !s_watching.load(std::memory_order_relaxed))
    {
        const BSXAudio2Audio* pPlat = BSAudioManager::Platform();
        if (pPlat && pPlat->masteringVoice && BSAudioManager::ReverbSubmixVoice())
        {
            s_armTried = true;
            spdlog::info("AudioWatch: armed: {}", StartWatching());
        }
    }
    if (!s_watching.load(std::memory_order_relaxed))
        return;
    HookVoiceBoundary();
    StressStep();
    ReportRefusedEmitters();

    const float cClk = ReadClockSpeed();
    if (std::abs(cClk - s_lastClockSpeed) > 1e-4f)
    {
        RecordEvent(AudioEventKind::TimeScale, 0, 0, 0, s_lastClockSpeed, cClk);
        s_lastClockSpeed = cClk;
    }

    if (s_nanHeadLogged.load(std::memory_order_relaxed) < 32)
    {
        BadHeadReport reports[8]{};
        const size_t cFound = ScanHighActorsHeadNodesSeh(reports, 8);
        for (size_t i = 0; i < cFound && s_nanHeadLogged.fetch_add(1, std::memory_order_relaxed) < 32; ++i)
        {
            const auto& r = reports[i];
            spdlog::error(
                "AudioWatch NAN HEADNODE: form={:08X} base={:08X} copy={} actorPos=({},{},{}) "
                "rootWorld=({},{},{}) headWorld=({},{},{}) headLocal=({},{},{}) headScale={} | first bad '{}' ({} up) "
                "localRotBad={} localPosBad={} localScale={} localRot=[{},{},{} {},{},{} {},{},{}] parent '{}' "
                "parentWorldBad={} parentWorldScale={}",
                r.FormId, r.BaseFormId, r.IsCopy, r.ActorPos[0], r.ActorPos[1], r.ActorPos[2], r.RootWorld[0],
                r.RootWorld[1], r.RootWorld[2], r.HeadWorld[0], r.HeadWorld[1], r.HeadWorld[2], r.HeadLocal[0],
                r.HeadLocal[1], r.HeadLocal[2], r.HeadScale, r.FirstBad, r.Depth, r.LocalRotBad, r.LocalPosBad, r.LocalScale, r.LocalRot[0],
                r.LocalRot[1], r.LocalRot[2], r.LocalRot[3], r.LocalRot[4], r.LocalRot[5], r.LocalRot[6], r.LocalRot[7],
                r.LocalRot[8], r.FirstBadParent, r.ParentWorldBad, r.ParentWorldScale);
        }
    }

    const int64_t cNowMs = NowMs();
    if (cNowMs - s_lastWatchdogMs < 500)
        return;
    s_lastWatchdogMs = cNowMs;

    const BSAudioManager* pMgr = BSAudioManager::Get();
    const BSXAudio2Audio* pPlat = BSAudioManager::Platform();
    uint32_t activeVoices = 0;
    if (pPlat && pPlat->xaudio)
    {
        XAudio2PerformanceData perf{};
        pPlat->xaudio->GetPerformanceData(&perf);
        activeVoices = perf.ActiveSourceVoiceCount;
    }
    const AudioWatchdogSample cSample{
        .NowMs = cNowMs,
        .XapoAttached = s_masterXapoAttached.load(std::memory_order_relaxed),
        .ThreadStop = pMgr && pMgr->ownerThread ? pMgr->ownerThread->stopRequested : false,
        .ThreadSuspended = pMgr && pMgr->ownerThread ? pMgr->ownerThread->suspended : false,
        .XapoCallbacks = s_masterCallbacks.load(std::memory_order_relaxed),
        .XapoNan = s_masterNan.load(std::memory_order_relaxed),
        .XapoInf = s_masterInf.load(std::memory_order_relaxed),
        .XapoOver10 = s_masterOver10.load(std::memory_order_relaxed),
        .CriticalErrors = s_criticalErrors.load(std::memory_order_relaxed),
        .EngineBadTotal = TotalEngineBad(),
        .SilentStreak = s_masterSilentStreak.load(std::memory_order_relaxed),
        .ActiveSourceVoices = activeVoices,
        .OsEventSeq = OsAudioMonitor::EventSeq(),
        .MasterVolume = pMgr ? pMgr->masterVolume : 0.0f,
        .ClockSpeed = cClk,
    };

    const auto cFaults = s_watchdog.Step(cSample);
    if (cFaults.empty())
        return;

    const OsAudioSnapshot cOs = OsAudioMonitor::Query();
    const std::string cRecent = RecentEventsJson().dump();
    for (const auto& cFault : cFaults)
    {
        RecordEvent(AudioEventKind::Fault, static_cast<uint32_t>(cFault.Detail), 0, 0,
                    static_cast<float>(cFault.Detail), 0.0f);
        spdlog::error(
            "AudioWatch FAULT [{}]: detail={} xapo(cb={},nan={},inf={},o10={},sil={}) "
            "mgr(vol={:.2f},voices={}) clk={:.2f} os(hr={:#x},state={},ep_mute={},sess_mute={},disc={},ev={})",
            cFault.Kind, cFault.Detail, cSample.XapoCallbacks, cSample.XapoNan, cSample.XapoInf, cSample.XapoOver10,
            cSample.SilentStreak, cSample.MasterVolume, cSample.ActiveSourceVoices, cSample.ClockSpeed, cOs.Hr,
            cOs.DeviceState, cOs.EndpointMuted, cOs.SessionMuted, cOs.LastDisconnectReason, cOs.EventCount);
    }
    spdlog::error("AudioWatch recent events: {}", cRecent);
}

void Shutdown()
{
    s_watching.store(false, std::memory_order_relaxed);
    DetachMasterXapo();
    OsAudioMonitor::Stop();
}
} // namespace TestHarness::AudioWatch
