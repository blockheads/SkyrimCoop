#pragma once

#include <Primitives.h>

struct BSThreadStub
{
    void* vftable;
    uint8_t pad08[0x48];
    void* semaphore1;  // 50
    void* semaphore2;  // 58
    bool stopRequested; // 60 (67746, 67726 case 2)
    bool suspended;     // 61 (67746, 67726 case 0x27)
    uint8_t pad62[2];
    uint32_t sleepMs;   // 64 (67746)
};
static_assert(sizeof(BSThreadStub) == 0x68);
static_assert(offsetof(BSThreadStub, stopRequested) == 0x60);
static_assert(offsetof(BSThreadStub, suspended) == 0x61);
static_assert(offsetof(BSThreadStub, sleepMs) == 0x64);

// XAudio2_7 (DirectX SDK June 2010) ABI used by Skyrim SE (BSXAudio2Audio::Init 67952).
#pragma pack(push, 1)
struct XAudio2WaveFormatEx
{
    uint16_t wFormatTag;
    uint16_t nChannels;
    uint32_t nSamplesPerSec;
    uint32_t nAvgBytesPerSec;
    uint16_t nBlockAlign;
    uint16_t wBitsPerSample;
    uint16_t cbSize;
};
static_assert(sizeof(XAudio2WaveFormatEx) == 0x12);

struct XAudio2WaveFormatExtensible
{
    XAudio2WaveFormatEx Format; // 00
    uint16_t ValidBitsPerSample; // 12
    uint32_t dwChannelMask;      // 14
    uint8_t SubFormat[16];       // 18
};
static_assert(sizeof(XAudio2WaveFormatExtensible) == 0x28);

// XAUDIO2_DEVICE_DETAILS (BSXAudio2Audio::Init 67952 at 0x140cd71d0).
struct XAudio2DeviceDetails
{
    char16_t DeviceID[256];                   // 000
    char16_t DisplayName[256];                // 200
    uint32_t Role;                            // 400
    XAudio2WaveFormatExtensible OutputFormat; // 404
};
static_assert(sizeof(XAudio2DeviceDetails) == 0x42C);

struct XAudio2PerformanceData
{
    uint64_t AudioCyclesSinceLastQuery;  // 00
    uint64_t TotalCyclesSinceLastQuery;  // 08
    uint32_t MinimumCyclesPerQuantum;    // 10
    uint32_t MaximumCyclesPerQuantum;    // 14
    uint32_t MemoryUsageInBytes;         // 18
    uint32_t CurrentLatencyInSamples;    // 1C
    uint32_t GlitchesSinceEngineStarted; // 20
    uint32_t ActiveSourceVoiceCount;     // 24
    uint32_t TotalSourceVoiceCount;      // 28
    uint32_t ActiveSubmixVoiceCount;     // 2C
    uint32_t ActiveResamplerCount;       // 30
    uint32_t ActiveMatrixMixCount;       // 34
    uint32_t ActiveXmaSourceVoices;      // 38
    uint32_t ActiveXmaStreams;           // 3C
};
static_assert(sizeof(XAudio2PerformanceData) == 0x40);

struct X3DAudioListener
{
    float OrientFront[3]; // 00
    float OrientTop[3];   // 0C
    float Position[3];    // 18
    float Velocity[3];    // 24
    void* pCone;          // 30
};
static_assert(sizeof(X3DAudioListener) == 0x38);

struct X3DAudioDspSettings
{
    float* pMatrixCoefficients;     // 00
    float* pDelayTimes;             // 08
    uint32_t SrcChannelCount;       // 10
    uint32_t DstChannelCount;       // 14
    float LPFDirectCoefficient;     // 18
    float LPFReverbCoefficient;     // 1C
    float ReverbLevel;              // 20
    float DopplerFactor;            // 24
    float EmitterToListenerAngle;   // 28
    float EmitterToListenerDistance; // 2C
    float EmitterVelocityComponent; // 30
    float ListenerVelocityComponent; // 34
};
static_assert(sizeof(X3DAudioDspSettings) == 0x38);

struct XAudio2VoiceDetails
{
    uint32_t CreationFlags;   // 00
    uint32_t InputChannels;   // 04
    uint32_t InputSampleRate; // 08
};
static_assert(sizeof(XAudio2VoiceDetails) == 0x0C);

struct XAudio2EffectDescriptor
{
    void* pEffect;           // 00 (IUnknown*)
    int32_t InitialState;    // 08 (BOOL)
    uint32_t OutputChannels; // 0C
};
static_assert(sizeof(XAudio2EffectDescriptor) == 0x10);

struct XAudio2EffectChain
{
    uint32_t EffectCount;                        // 00
    XAudio2EffectDescriptor* pEffectDescriptors; // 04
};
static_assert(sizeof(XAudio2EffectChain) == 0x0C);

struct XapoRegistrationProperties
{
    uint8_t Clsid[16];              // 000
    char16_t FriendlyName[256];     // 010
    char16_t CopyrightInfo[256];    // 210
    uint32_t MajorVersion;          // 410
    uint32_t MinorVersion;          // 414
    uint32_t Flags;                 // 418
    uint32_t MinInputBufferCount;   // 41C
    uint32_t MaxInputBufferCount;   // 420
    uint32_t MinOutputBufferCount;  // 424
    uint32_t MaxOutputBufferCount;  // 428
};
static_assert(sizeof(XapoRegistrationProperties) == 0x42C);

struct XapoLockForProcessBufferParameters
{
    const XAudio2WaveFormatEx* pFormat; // 00
    uint32_t MaxFrameCount;             // 08
};
static_assert(sizeof(XapoLockForProcessBufferParameters) == 0x0C);

struct XapoProcessBufferParameters
{
    void* pBuffer;            // 00
    uint32_t BufferFlags;     // 08 (0 = SILENT, 1 = VALID)
    uint32_t ValidFrameCount; // 0C
};
static_assert(sizeof(XapoProcessBufferParameters) == 0x10);
#pragma pack(pop)

#ifdef _WIN32
#define COOP_XAUDIO_CALL __stdcall
#else
#define COOP_XAUDIO_CALL
#endif

struct IXAudio2VoiceMin
{
    // XAudio2_7 IXAudio2Voice vtable slots 0 and 2 (CommonLibSSE RE/I/IXAudio2Voice.h).
    void GetVoiceDetails(XAudio2VoiceDetails* apDetails) noexcept
    {
        using TGetDetails = void(COOP_XAUDIO_CALL*)(IXAudio2VoiceMin*, XAudio2VoiceDetails*);
        auto* pVtable = *reinterpret_cast<TGetDetails**>(this);
        pVtable[0](this, apDetails);
    }

    int32_t SetEffectChain(const XAudio2EffectChain* apChain) noexcept
    {
        using TSetChain = int32_t(COOP_XAUDIO_CALL*)(IXAudio2VoiceMin*, const XAudio2EffectChain*);
        auto* pVtable = *reinterpret_cast<TSetChain**>(this);
        return pVtable[2](this, apChain);
    }
};

struct IXAudio2Engine7
{
    // XAudio2_7 IXAudio2::GetDeviceDetails is vtable slot 4 (+0x20, BSXAudio2Audio::Init 67952 at 0x140cd71d0).
    int32_t GetDeviceDetails(uint32_t aIndex, XAudio2DeviceDetails* apDetails) noexcept
    {
        using TGetDetails = int32_t(COOP_XAUDIO_CALL*)(IXAudio2Engine7*, uint32_t, XAudio2DeviceDetails*);
        auto* pVtable = *reinterpret_cast<TGetDetails**>(this);
        return pVtable[4](this, aIndex, apDetails);
    }

    // XAudio2_7 IXAudio2::GetPerformanceData is vtable slot 14 (+0x70, CommonLibSSE RE/I/IXAudio2.h).
    void GetPerformanceData(XAudio2PerformanceData* apData) noexcept
    {
        using TGetPerf = void(COOP_XAUDIO_CALL*)(IXAudio2Engine7*, XAudio2PerformanceData*);
        auto* pVtable = *reinterpret_cast<TGetPerf**>(this);
        pVtable[14](this, apData);
    }
};

// BSXAudio2AudioListener (CommonLibSSE + IDA 67990/67992/67993/67994).
struct BSXAudio2AudioListener
{
    void* vftable;             // 00
    NiPoint3 listenerPosition; // 08
    NiPoint3 orientFront;      // 14
    NiPoint3 orientTop;        // 20
    NiPoint3 velocity;         // 2C
    uint32_t lastTick;         // 38 (GetTickCount, 67992)
    float speed;               // 3C (67992)
    X3DAudioListener x3d;      // 40 (g_x3dAudioListener 410150)
};
static_assert(sizeof(BSXAudio2AudioListener) == 0x78);
static_assert(offsetof(BSXAudio2AudioListener, listenerPosition) == 0x08);
static_assert(offsetof(BSXAudio2AudioListener, lastTick) == 0x38);
static_assert(offsetof(BSXAudio2AudioListener, speed) == 0x3C);
static_assert(offsetof(BSXAudio2AudioListener, x3d) == 0x40);

// BSXAudio2Audio (CommonLibSSE + IDA 67952).
struct BSXAudio2Audio
{
    void* vftable;                             // 00
    uint64_t unk08;                            // 08
    BSXAudio2AudioListener* audioListener;     // 10
    XAudio2WaveFormatExtensible outputFormat;  // 18
    uint32_t unk40;                            // 40
    uint32_t unk44;                            // 44
    uint64_t unk48;                            // 48
    IXAudio2Engine7* xaudio;                   // 50
    IXAudio2VoiceMin* masteringVoice;          // 58
    uint8_t x3dAudioHandle[20];                // 60
    uint32_t speakerChannels;                  // 74
};
static_assert(sizeof(BSXAudio2Audio) == 0x78);
static_assert(offsetof(BSXAudio2Audio, audioListener) == 0x10);
static_assert(offsetof(BSXAudio2Audio, outputFormat) == 0x18);
static_assert(offsetof(BSXAudio2Audio, xaudio) == 0x50);
static_assert(offsetof(BSXAudio2Audio, masteringVoice) == 0x58);
static_assert(offsetof(BSXAudio2Audio, speakerChannels) == 0x74);

// BSTHashMap scalar header (CommonLibSSE BSTScatterTableStandardParent + allocator, 0x30 bytes).
struct BSSoundHashTable
{
    uint64_t pad00;
    uint32_t pad08;
    uint32_t capacity; // 0C
    uint32_t free;     // 10
    uint32_t good;     // 14
    void* sentinel;    // 18
    uint64_t pad20;    // 20
    void* entries;     // 28
};
static_assert(sizeof(BSSoundHashTable) == 0x30);
static_assert(offsetof(BSSoundHashTable, capacity) == 0x0C);
static_assert(offsetof(BSSoundHashTable, free) == 0x10);

struct BSXAudio2GameSound;
struct BSSoundHashEntry
{
    uint32_t key;              // 00
    uint32_t pad04;            // 04
    BSXAudio2GameSound* value; // 08
    BSSoundHashEntry* next;    // 10
};
static_assert(sizeof(BSSoundHashEntry) == 0x18);

// BSXAudio2GameSound layout subset verified in IDA (68003, 68005, 68007, 68009).
struct BSXAudio2GameSound
{
    void* vftable;                 // 000
    uint8_t pad008[0x40 - 0x08];   // 008
    uint32_t resourceFile;         // 040
    uint32_t resourceExt;          // 044
    uint32_t resourceDir;          // 048
    uint32_t soundId;              // 04C
    uint32_t soundType;            // 050
    uint8_t pad054[0x5C - 0x54];   // 054
    uint32_t flags;                // 05C
    uint8_t pad060[0x70 - 0x60];   // 060
    float volume;                  // 070
    float maxDistance;             // 074
    float minDistance;             // 078
    uint32_t pad07C;               // 07C
    float listenerDistance;        // 080
    uint8_t pad084[0xB8 - 0x84];   // 084
    void* outputModel;             // 0B8
    uint8_t pad0C0[0x128 - 0xC0];  // 0C0
    void* sourceVoice;             // 128
    X3DAudioDspSettings dspSettings; // 130
    uint8_t pad168[0x188 - 0x168]; // 168
    float emitterPosition[3];      // 188 (X3DAUDIO_EMITTER.Position)
    uint8_t pad194[0x1E0 - 0x194]; // 194
    float curveDistanceScalar;     // 1E0
    uint8_t pad1E4[0x220 - 0x1E4]; // 1E4
};
static_assert(sizeof(BSXAudio2GameSound) == 0x220);
static_assert(offsetof(BSXAudio2GameSound, resourceFile) == 0x40);
static_assert(offsetof(BSXAudio2GameSound, soundType) == 0x50);
static_assert(offsetof(BSXAudio2GameSound, flags) == 0x5C);
static_assert(offsetof(BSXAudio2GameSound, volume) == 0x70);
static_assert(offsetof(BSXAudio2GameSound, maxDistance) == 0x74);
static_assert(offsetof(BSXAudio2GameSound, listenerDistance) == 0x80);
static_assert(offsetof(BSXAudio2GameSound, outputModel) == 0xB8);
static_assert(offsetof(BSXAudio2GameSound, sourceVoice) == 0x128);
static_assert(offsetof(BSXAudio2GameSound, dspSettings) == 0x130);
static_assert(offsetof(BSXAudio2GameSound, emitterPosition) == 0x188);
static_assert(offsetof(BSXAudio2GameSound, curveDistanceScalar) == 0x1E0);

// BSSoundHandle (CommonLibSSE-NG RE/B/BSSoundHandle.h): a sound's id in BSAudioManager's tables.
struct BSSoundHandle
{
    uint32_t soundID{0xFFFFFFFF}; // 00
    bool assumeSuccess{};         // 04
    uint8_t pad05{};
    uint16_t pad06{};
    uint32_t state{};             // 08

    bool Play() noexcept;                                 // 67616
    bool Stop() noexcept;                                 // 67619
    bool SetPosition(float aX, float aY, float aZ) noexcept; // 67631
};
static_assert(sizeof(BSSoundHandle) == 0xC);

// BSAudioManager (CommonLibSSE + IDA 67652/67653/67668/67727).
struct BSAudioManager
{
    // A handle for a BSISoundDescriptor (a BGSSoundDescriptorForm's base at +0x20); flags 0x1A as CommonLibSSE-NG.
    bool GetSoundHandle(BSSoundHandle& aHandle, void* apDescriptor, uint32_t aFlags) noexcept; // 67666

    static BSAudioManager* Get() noexcept;     // 67652
    static BSXAudio2Audio* Platform() noexcept; // 67653
    static uint32_t SoundCount() noexcept;      // 410147 (g_xaudio2SoundCount)
    static int32_t LoadTaskCount() noexcept;    // 410105 (g_audioLoadTaskCount)
    static void* ReverbSubmixVoice() noexcept;  // 410140 (g_reverbSubmixVoice)
    static X3DAudioListener* Listener() noexcept; // 410150 (g_x3dAudioListener)
    static uint32_t ReverbTransitionStartTick() noexcept; // 410142, written by ApplyReverbType (67958)
    static uint32_t ReverbTransitionEndTick() noexcept;   // 410141, 0 when no transition runs

    uint32_t frontQueue;                // 000
    uint32_t backQueue;                 // 004
    void* messageQueues[2];             // 008
    void* freeMessages;                 // 018
    void* processedMessages;            // 020
    BSSoundHashTable activeSounds;      // 028
    BSSoundHashTable stateMap;          // 058
    BSSoundHashTable movingSounds;      // 088
    BSSoundHashTable objectOutputOverrides; // 0B8
    void* audioCacheHead;               // 0E8
    uint32_t audioCacheSize;            // 0F0
    uint32_t ownerThreadID;             // 0F4
    BSThreadStub* ownerThread;          // 0F8
    uint32_t unk100;                    // 100
    uint32_t audioHWThread;             // 104
    uint8_t initSettings[0x58];         // 108
    uint32_t maxCacheSize;              // 160
    uint32_t maxAudioCacheSize;         // 164
    uint32_t maxSizeForCachedSound;     // 168
    uint32_t flags;                     // 16C
    float masterVolume;                 // 170
    uint32_t asyncReadPriorityThreshold; // 174
    uint8_t audioCallbacks[0x18];       // 178
};
static_assert(sizeof(BSAudioManager) == 0x190);
static_assert(offsetof(BSAudioManager, activeSounds) == 0x28);
static_assert(offsetof(BSAudioManager, stateMap) == 0x58);
static_assert(offsetof(BSAudioManager, movingSounds) == 0x88);
static_assert(offsetof(BSAudioManager, audioCacheSize) == 0xF0);
static_assert(offsetof(BSAudioManager, ownerThread) == 0xF8);
static_assert(offsetof(BSAudioManager, flags) == 0x16C);
static_assert(offsetof(BSAudioManager, masterVolume) == 0x170);
