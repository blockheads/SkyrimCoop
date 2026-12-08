#include <Havok/hkbNode.h>

#include <VersionDb.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): the engine's constructor fills it
hkbNodeIterator::hkbNodeIterator(uint32_t aFlags, hkbNode* apRoot) noexcept
{
    ENGINE_FUNCTION(s_ctor, 63865);
    s_ctor.Get()(this, aFlags, apRoot);
}

hkbNodeIterator::~hkbNodeIterator() noexcept
{
    // As the engine's own walk frees it (63948): the bucket array, then the node lists.
    ENGINE_FUNCTION(s_freeBuckets, 68109);
    ENGINE_FUNCTION(s_freeLists, 63895);
    s_freeBuckets.Get()(storage + 0x40);
    s_freeLists.Get()(this);
}

hkbNode* hkbNodeIterator::Next() noexcept
{
    ENGINE_FUNCTION(s_next, 63867);
    return s_next.Get()(this);
}

