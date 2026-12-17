#pragma once
#include <ScopedSet.h>

namespace Coop
{
// 12728 can re-enter 12047 on other lists. Only defer destruction of the actual
// array on the stack, until its outermost reader returns. A list never escapes that call.
template <class Array, class List> class AliasArrayWalks
{
  public:
    struct Frame
    {
        Array* array{};
        List* list{};
        Frame* previous{};
    };

    [[nodiscard]] bool Active() const { return m_head != nullptr; }

    void Begin(Frame& aFrame, Array* apArray)
    {
        aFrame = {apArray, nullptr, m_head};
        m_head = &aFrame;
    }

    [[nodiscard]] List* End(Frame& aFrame)
    {
        m_head = aFrame.previous;
        return aFrame.list;
    }

    template <class Read> [[nodiscard]] List* Visit(Array* apArray, Read aRead)
    {
        Frame here{apArray, nullptr, m_head};
        const ScopedSet hold(m_head, &here);
        aRead();
        return here.list;
    }

    [[nodiscard]] bool Defer(Array* apArray, List* apList)
    {
        Frame* owner = nullptr;
        for (auto* it = m_head; it; it = it->previous)
            if (it->array == apArray)
                owner = it;
        if (!owner)
            return false;
        owner->list = apList;
        return true;
    }

  private:
    Frame* m_head{};
};
} // namespace Coop
