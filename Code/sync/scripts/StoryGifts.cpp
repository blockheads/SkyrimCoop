#include <scripts/StoryGifts.h>

#include <mutex>
#include <unordered_set>

namespace StoryGifts
{
namespace
{
// The functors queued from a story's gift, shared by the threads that queue and run them.
struct Marked
{
    std::mutex Lock;
    std::unordered_set<const void*> Functors;
};
Marked& Shared() noexcept
{
    static Marked s_marked;
    return s_marked;
}
// Whether this thread is running a story's gift now.
bool& GivingHere() noexcept
{
    thread_local bool t_giving = false;
    return t_giving;
}
} // namespace

void Queued(Queue, const void* apFunctor, bool aAddItem, bool aFromStory) noexcept
{
    // Either queue: AddItem defers on the post-render one (re/systems/inventory-changes.md).
    if (!apFunctor)
        return;
    // Not the story's: erase, as a functor at a freed one's address must not keep its mark.
    std::scoped_lock _{Shared().Lock};
    if (aAddItem && aFromStory)
        Shared().Functors.insert(apFunctor);
    else
        Shared().Functors.erase(apFunctor);
}

Run::Run(const void* apFunctor) noexcept
    : m_outer(GivingHere())
{
    std::scoped_lock _{Shared().Lock};
    GivingHere() = Shared().Functors.erase(apFunctor) != 0;
}

Run::~Run()
{
    GivingHere() = m_outer;
}

bool Giving() noexcept
{
    return GivingHere();
}
} // namespace StoryGifts
