#pragma once

#include <Primitives.h>

#include <cstddef>
#include <cstdint>

// The rooms a culler accumulates around the camera (CommonLibSSE BSPortalGraphEntry.h).
struct BSPortalGraphEntry
{
    struct RoomList // BSTArray<NiPointer<BSMultiBoundRoom>>
    {
        NiRefObject** pData;
        uint32_t Capacity;
        uint32_t Pad;
        uint32_t Size;
    };

    void* pVTable;
    uint32_t RefCount;
    uint32_t Pad;
    void* pPortalGraph;    // 10
    RoomList Rooms;        // 18 multiBoundRoomAccumList
    NiRefObject* pRoot;    // 30 multiBoundRoomRoot
};
static_assert(offsetof(BSPortalGraphEntry, Rooms) == 0x18 && offsetof(BSPortalGraphEntry, pRoot) == 0x30);
static_assert(offsetof(BSPortalGraphEntry::RoomList, Size) == 0x10);

struct ShadowSceneNode
{
    std::byte opaque[0x228];
    void* portalGraph;
};
static_assert(offsetof(ShadowSceneNode, portalGraph) == 0x228);

// Accumulating camera culler in TES::UpdateCameraRoom (13408).
struct CameraCuller
{
    std::byte opaque[0x30190];
    BSPortalGraphEntry* entry;
};
static_assert(offsetof(CameraCuller, entry) == 0x30190);
