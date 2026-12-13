#pragma once

#include <ScopedSet.h>

// One per thread. 16059 can call itself twice with the list freed by its own unequip.
// See docs/re/systems/inventory-changes.md, "the list freed twice".
class FreedWornList
{
    struct Frame
    {
        Frame* previous;
        const void* freed{};
    };

  public:
    class Removal
    {
      public:
        explicit Removal(FreedWornList& aLists) noexcept
            : m_frame{aLists.m_current}
            , m_hold(aLists.m_current, &m_frame)
        {
        }

        template <class List> [[nodiscard]] List* Forward(List* apList) const noexcept
        {
            for (const auto* call = m_frame.previous; apList && call; call = call->previous)
                if (call->freed == apList)
                    return nullptr;
            return apList;
        }

      private:
        mutable Frame m_frame; // 19694 records its result in the enclosing removal.
        ScopedSet<Frame*> m_hold;
    };

    // Read the entry once after 19694. Even a removal by count can pass a list to its nested calls.
    template <class Missing> void Unequipped(const void* apList, const Missing& aMissing)
    {
        if (m_current && apList)
            m_current->freed = aMissing() ? apList : nullptr;
    }

  private:
    Frame* m_current{};
};
