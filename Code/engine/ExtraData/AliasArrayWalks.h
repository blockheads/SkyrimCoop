#pragma once

#include <algorithm>
#include <utility>
#include <vector>

// The engine's stale-alias check on a loaded reference (12728) walks its alias array while clearing entries; an array
// one of them empties is removed after the walk, not under it (docs/re/systems/form-state.md, "A stale alias").
template <class TList> struct AliasArrayWalks
{
    void Begin() noexcept { ++m_depth; }

    // Whether aList's emptied array must wait for the walk to end; it is then kept for End.
    [[nodiscard]] bool Defers(TList* apList)
    {
        if (!m_depth)
            return false;
        if (std::find(m_lists.begin(), m_lists.end(), apList) == m_lists.end())
            m_lists.push_back(apList);
        return true;
    }

    // The lists to look at again: those deferred, once the outermost walk ends.
    [[nodiscard]] std::vector<TList*> End()
    {
        if (!m_depth)
            return {};
        --m_depth;
        if (m_depth)
            return {};
        return std::exchange(m_lists, {});
    }

private:
    int m_depth = 0;
    std::vector<TList*> m_lists;
};
