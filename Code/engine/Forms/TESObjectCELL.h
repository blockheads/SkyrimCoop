#pragma once

#include <Forms/TESForm.h>

struct Actor;
struct TESObjectREFR;
struct TESWorldSpace;
struct BGSEncounterZone;
struct LoadedCellData;
struct NavMeshArray;
struct NiNode;
#include <ExtraData/ExtraDataList.h>

struct TESObjectCELL : TESForm
{
    std::vector<TESObjectREFR*> GetRefsByFormTypes(const std::vector<FormType>& aFormTypes) const noexcept;
    // Every reference in the cell, taken under its lock (as the engine's own walks do, e.g. OnCellLoad's 53964).
    [[nodiscard]] std::vector<TESObjectREFR*> GetReferences() noexcept;

    bool IsValid() const { return cellFlags[4] == 7; }
    bool IsInterior() const { return (cellFlags[0] & 1) != 0; }
    // Its grid cell outdoors (cellData's XCLC, CommonLibSSE-NG EXTERIOR_DATA); false indoors.
    bool GetGrid(int32_t& aX, int32_t& aY) const noexcept;
    // Its owner (ExtraOwnership: a house's faction or NPC), or none.
    [[nodiscard]] TESForm* GetOwner() const noexcept;
    // As Cell.SetFactionOwner/SetActorOwner do on its extra data (ExtraDataList::SetOwnerForm 11609).
    void SetOwner(TESForm* apOwner) noexcept;
    // TESObjectCELL::GetbhkWorld (18995): its physics world.
    [[nodiscard]] void* GetbhkWorld() noexcept;
    // The flags a save keeps (FormChangeRows::cCellSavedFlags), and setting them as the engine's setters do (19014,
    // 19015, 19017: each records the cell's flags change).
    [[nodiscard]] uint16_t GetSavedFlags() const noexcept;
    void SetSavedFlags(uint16_t aFlags) noexcept;
    // 18909: apActor trespasses here (an owner, not public, apActor no owner; the player only while flagged).
    [[nodiscard]] bool IsTrespassing(Actor* apActor) noexcept;
    // Attached and done loading (a reset included): what its references hold is this game's state.
    bool IsFullyLoaded() const { return IsValid() && loadedCellData && loadedCellData->fullyLoaded; }

    struct ReferenceData
    {
        struct Reference
        {
            TESObjectREFR* ref;
            void* unk08;

            TESObjectREFR* Get() { return unk08 != nullptr ? ref : nullptr; }
        };

        uint64_t unk0;
        uint32_t unk8;
        uint32_t capacity;
        uint32_t available;
        uint32_t unkC;
        void* unk10;
        void* unk18;
        Reference* refArray;

        uint32_t Count() { return capacity - available; }
    };
    static_assert(sizeof(ReferenceData) == 0x30);

    struct LoadedCellData
    {
        uint8_t pad0[0x8];
        NiNode* cell3D; // 08: its children by CELL_NODE_TYPE, kDynamic (4) the moving references' (19339)
        uint8_t pad10[0x160 - 0x10];
        BGSEncounterZone* encounterZone;
        uint8_t pad168[0x17C - 0x168];
        bool fullyLoaded; // 17C: TESCellFullyLoadedEvent sent (19146), its references all in
    };
    static_assert(offsetof(LoadedCellData, cell3D) == 0x8);
    static_assert(offsetof(LoadedCellData, encounterZone) == 0x160);
    static_assert(offsetof(LoadedCellData, fullyLoaded) == 0x17C);

    uint8_t pad20[0x40 - 0x20];
    uint8_t cellFlags[5];
    bool autoWaterLoaded;
    bool cellDetached;
    uint8_t pad47;
    ExtraDataList extraData;
    uint64_t cellData;
    void* pCellLand;
    float waterHeight;
    NavMeshArray* pNavMeshes;
    ReferenceData refData;
    void* pUnkB8;
    GameArray<TESObjectREFR*> objectList;
    GameArray<void*> unkD8;
    GameArray<void*> unkF0;
    GameArray<void*> unk108;
    BSRecursiveLock lock;
    TESWorldSpace* worldspace;
    LoadedCellData* loadedCellData;
    void* pLightingTemplate;
    uint64_t unk140;
};

static_assert(offsetof(TESObjectCELL, cellFlags) == 0x40);
static_assert(offsetof(TESObjectCELL, pNavMeshes) == 0x80);
static_assert(offsetof(TESObjectCELL, refData) == 0x88);
static_assert(offsetof(TESObjectCELL, lock) == 0x120);
static_assert(offsetof(TESObjectCELL, worldspace) == 0x128);
static_assert(offsetof(TESObjectCELL, loadedCellData) == 0x130);
static_assert(sizeof(TESObjectCELL) == 0x148);
