#pragma once

#include <Memory.h>

template <typename T> struct NiTObjectArray
{
    T* data{nullptr};
    uint16_t length{0};
    uint16_t unk1{0};
    uint16_t size{0};
    uint16_t capacity{};

    NiTObjectArray() = default;

    virtual ~NiTObjectArray() = default;

    T& operator[](uint32_t aIndex) { return data[aIndex]; }
    const T& operator[](uint32_t aIndex) const { return data[aIndex]; }

    // Range for loop compatibility
    struct Iterator
    {
        explicit Iterator(T* apEntry)
            : m_pEntry(apEntry)
        {
        }
        Iterator operator++()
        {
            ++m_pEntry;
            return *this;
        }
        bool operator!=(const Iterator& acRhs) const { return m_pEntry != acRhs.m_pEntry; }
        const T& operator*() const { return *m_pEntry; }

    private:
        T* m_pEntry;
    };

    Iterator begin() { return Iterator(&data[0]); }

    Iterator end() { return Iterator(&data[length]); }

    [[nodiscard]] bool Empty() const noexcept { return length == 0; }
};

static_assert(sizeof(NiTObjectArray<uintptr_t>) == 24);
