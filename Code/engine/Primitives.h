#pragma once

#include <Memory.h>
#include <BSIntrusiveRefCounted.h>
#include <NoCopyMove.h>
#include <array>
#include <cstddef>
#include <vector>
#include <Interface/IMenu.h>

template <class T> struct GameArray
{
    T* data{nullptr};
    alignas(sizeof(void*)) uint32_t capacity{}; // Might be size_t
    alignas(sizeof(void*)) uint32_t length{0};   // Might be size_t

    GameArray() = default;
    ~GameArray() = default;

    T& operator[](uint32_t aIndex) { return data[aIndex]; }
    const T& operator[](uint32_t aIndex) const { return data[aIndex]; }

    void Resize(size_t aLength) noexcept;

    // Range for and the standard algorithms.
    T* begin() { return data; }
    T* end() { return data ? data + length : nullptr; }
    [[nodiscard]] const T* begin() const { return data; }
    [[nodiscard]] const T* end() const { return data ? data + length : nullptr; }

    [[nodiscard]] bool Empty() const noexcept { return length == 0; }
};

template <class T> void GameArray<T>::Resize(size_t aLength) noexcept
{
    if (capacity >= aLength)
    {
        length = aLength & 0xFFFFFFFF;
    }
    else
    {
        T* pNewData = reinterpret_cast<T*>(Memory::Allocate(sizeof(T) * aLength));
        std::copy(data, data + length, pNewData);
        Memory::Free(data);
        data = pNewData;
        capacity = length = aLength;
    }
}

static_assert(offsetof(GameArray<int>, length) == 0x10);
static_assert(sizeof(GameArray<int>) == 0x18);

template <class T> struct BSTSmallArray
{
    int32_t capacity; // 0
    T** data;         // 8
    uint32_t size;    // 10

    T* Get(uint32_t aIndex)
    {
        auto pData = reinterpret_cast<T**>(&data);
        if (capacity >= 0)
            pData = data;

        return pData[aIndex]; // NOLINT(clang-analyzer-security.ArrayBound): inline storage
    }

    // Replaces the items; the capacity's top bit says they sit inline (one pointer, CommonLib BSTSmallArrayHeapAllocator<8>).
    void Assign(const std::vector<T*>& acItems) noexcept
    {
        const uint32_t cCount = static_cast<uint32_t>(acItems.size());
        if (cCount > static_cast<uint32_t>(capacity & 0x7FFFFFFF))
        {
            auto** pItems = static_cast<T**>(Memory::Allocate(sizeof(T*) * cCount));
            if (capacity >= 0)
                Memory::Free(data);
            data = pItems;
            capacity = static_cast<int32_t>(cCount);
        }
        auto** pData = capacity >= 0 ? data : reinterpret_cast<T**>(&data);
        std::copy(acItems.begin(), acItems.end(), pData);
        size = cCount;
    }
};

static_assert(offsetof(BSTSmallArray<int>, size) == 0x10);
static_assert(sizeof(BSTSmallArray<int>) == 0x18);

template <class T> struct GameList
{
    struct Entry
    {
        T* data;
        Entry* next;
    };

    Entry entry;

    [[nodiscard]] bool Empty() const noexcept { return entry.data == nullptr; }
    [[nodiscard]] size_t Size() const noexcept
    {
        if (entry.data == nullptr)
            return 0ULL;

        size_t size = 0;
        for (const Entry* current = &entry; current; current = current->next)
            size++;

        return size;
    }

    // Range for, past the empty entries.
    struct Iterator
    {
        explicit Iterator(const Entry* apEntry)
            : m_pEntry(apEntry)
        {
            Skip();
        }
        Iterator& operator++()
        {
            m_pEntry = m_pEntry->next;
            Skip();
            return *this;
        }
        bool operator==(const Iterator&) const = default;
        T* operator*() const { return m_pEntry->data; }

    private:
        void Skip()
        {
            while (m_pEntry && !m_pEntry->data)
                m_pEntry = m_pEntry->next;
        }
        const Entry* m_pEntry;
    };

    [[nodiscard]] Iterator begin() const { return Iterator(&entry); }
    [[nodiscard]] Iterator end() const { return Iterator(nullptr); }
};

// A list that may be missing, as an empty one.
template <class T> [[nodiscard]] const GameList<T>& OrEmpty(const GameList<T>* apList) noexcept
{
    static constexpr GameList<T> s_none{};
    return apList ? *apList : s_none;
}

struct NiRefObject
{
    virtual ~NiRefObject();

    virtual void Destroy();

    void IncRef();
    void DecRef();
    bool Release();

    volatile long refCount;
    uint32_t padC;
};

static_assert(sizeof(NiRefObject) == 0x10);

struct BSHandleRefObject : NiRefObject
{
    void DecRefHandle()
    {
        if ((InterlockedDecrement(&refCount) & 0x3FF) == 0)
            Destroy();
    }
};

struct NiPoint3 : glm::vec3
{
    NiPoint3()
        : glm::vec3()
    {
    }
    explicit NiPoint3(const glm::vec3& acRhs)
        : glm::vec3(acRhs)
    {
    }
    NiPoint3(float aX, float aY, float aZ)
        : glm::vec3(aX, aY, aZ)
    {
    }
    explicit NiPoint3(const std::array<float, 3>& acValues)
        : glm::vec3(acValues[0], acValues[1], acValues[2])
    {
    }

    float* AsArray() { return &x; }
    [[nodiscard]] std::array<float, 3> Values() const { return {x, y, z}; }
};

static_assert(sizeof(NiPoint3) == 12);
static_assert(offsetof(NiPoint3, x) == 0);
static_assert(offsetof(NiPoint3, y) == 4);
static_assert(offsetof(NiPoint3, z) == 8);

struct NiPoint2 : glm::vec2
{
    float* AsArray() { return &x; }
};

static_assert(sizeof(NiPoint2) == 8);
static_assert(offsetof(NiPoint2, x) == 0);
static_assert(offsetof(NiPoint2, y) == 4);

struct BSRecursiveLock
{
    volatile DWORD m_tid;
    volatile LONG m_counter;

    void Lock();
    void Unlock();
};

// The engine's reader/writer lock ({writer thread id, lock word}): goes through the engine's own
// functions (and so through the lock-order checker). ExtraDataList uses one in 1.6.1170.
struct BSReadWriteLock
{
    volatile DWORD m_writerThread;
    volatile LONG m_lockCount;

    void LockForRead();
    void UnlockForRead();
    void LockForWrite();
    bool TryLockForWrite();
    void UnlockForWrite();
};

struct BSReadLockGuard
{
    explicit BSReadLockGuard(BSReadWriteLock& aLock) : m_lock(aLock) { m_lock.LockForRead(); }
    ~BSReadLockGuard() { m_lock.UnlockForRead(); }
    NO_COPY_MOVE(BSReadLockGuard);

private:
    BSReadWriteLock& m_lock;
};

struct BSWriteLockGuard
{
    explicit BSWriteLockGuard(BSReadWriteLock& aLock) : m_lock(aLock) { m_lock.LockForWrite(); }
    ~BSWriteLockGuard() { m_lock.UnlockForWrite(); }
    NO_COPY_MOVE(BSWriteLockGuard);

private:
    BSReadWriteLock& m_lock;
};

template <class T> struct BSScopedLock
{
    explicit BSScopedLock(T& aLock)
        : m_lock(aLock)
    {
        m_lock.Lock();
    }
    ~BSScopedLock() { m_lock.Unlock(); }
    NO_COPY_MOVE(BSScopedLock);

private:
    T& m_lock;
};

template <class T> struct GamePtr
{
    GamePtr()
        : m_pPointer(nullptr)
    {
    }

    GamePtr(T* apPointer) // NOLINT(misc-explicit-constructor,google-explicit-constructor): takes the pointer it holds
        : m_pPointer(apPointer)
    {
        if (m_pPointer)
            m_pPointer->handleRefObject.IncRef();
    }

    GamePtr(const GamePtr<T>& acRhs)
        : m_pPointer(acRhs.m_pPointer)
    {
        if (m_pPointer)
            m_pPointer->handleRefObject.IncRef();
    }

    GamePtr(GamePtr<T>&& aRhs)  noexcept { std::swap(m_pPointer, aRhs.m_pPointer); }

    GamePtr& operator=(const GamePtr<T>& acRhs)
    {
        if (this == &acRhs)
            return *this;

        Release();

        m_pPointer = acRhs.m_pPointer;

        if (m_pPointer)
            m_pPointer->handleRefObject.IncRef();

        return *this;
    }

    GamePtr& operator=(T* apPointer)
    {
        Release();

        m_pPointer = apPointer;

        if (m_pPointer)
            m_pPointer->handleRefObject.IncRef();

        return *this;
    }

    GamePtr& operator=(GamePtr<T>&& aRhs)
 noexcept     {
        std::swap(m_pPointer, aRhs.m_pPointer);

        return *this;
    }

    T* operator->() { return m_pPointer; }

    T* operator*() { return m_pPointer; }

    operator T*() { return m_pPointer; } // NOLINT(misc-explicit-constructor,google-explicit-constructor): the pointer it holds

    ~GamePtr() { Release(); }

    void Release()
    {
        if (m_pPointer)
            m_pPointer->handleRefObject.DecRefHandle();

        m_pPointer = nullptr;
    }

private:
    T* m_pPointer;
};

template <class Target, class Source> Target* niptr_cast(const Source& acSrc)
{
    return static_cast<Target*>(acSrc.object);
}

template <uint32_t FREE_LIST_BITS = 21, uint32_t AGE_SHIFT = 5> struct BSUntypedPointerHandle
{
    uint32_t iBits = 0;
};

template <class T, class THandle = BSUntypedPointerHandle<>> struct BSPointerHandle
{
    BSPointerHandle() = default;

    explicit operator bool() const { return handle.iBits != 0; }

    THandle handle{};
};

