#include <Havok/hkbNode.h>

#include <VersionDb.h>

hkbNodeIterator::hkbNodeIterator(uint32_t aFlags, hkbNode* apRoot) noexcept
{
    using TCtor = hkbNodeIterator*(hkbNodeIterator*, uint32_t, hkbNode*);
    POINTER_SKYRIMSE(TCtor, s_ctor, 63865);
    s_ctor.Get()(this, aFlags, apRoot);
}

hkbNodeIterator::~hkbNodeIterator() noexcept
{
    // As the engine's own walk frees it (63948): the bucket array, then the node lists.
    using TFree = void(void*);
    POINTER_SKYRIMSE(TFree, s_freeBuckets, 68109);
    POINTER_SKYRIMSE(TFree, s_freeLists, 63895);
    s_freeBuckets.Get()(storage + 0x40);
    s_freeLists.Get()(this);
}

hkbNode* hkbNodeIterator::Next() noexcept
{
    using TNext = hkbNode*(hkbNodeIterator*);
    POINTER_SKYRIMSE(TNext, s_next, 63867);
    return s_next.Get()(this);
}

