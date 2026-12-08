#pragma once

#include <NoCopyMove.h>

#include <utility>

// Sets a variable for its own lifetime, then puts the old value back: a flag a hook raises around the engine's call,
// right when the call nests.
template <class T> struct ScopedSet
{
    ScopedSet(T& aTarget, T aValue) noexcept
        : m_target(aTarget)
        , m_saved(std::exchange(aTarget, std::move(aValue)))
    {
    }
    ~ScopedSet() noexcept { m_target = std::move(m_saved); }
    NO_COPY_MOVE(ScopedSet);

private:
    T& m_target;
    T m_saved;
};
