#pragma once
#include <Functions/References.h>
#include <NoCopyMove.h>

namespace Coop::Native
{
// The reference a handle names, held (17201) for as long as this lives. Null when it names none.
class HeldRef
{
  public:
    explicit HeldRef(uint32_t aHandle)
    {
        ENGINE_FUNCTION(resolve, 17201);
        if (aHandle)
            resolve(aHandle, m_ref);
    }
    NO_COPY_MOVE(HeldRef);
    ~HeldRef()
    {
        if (m_ref)
            m_ref->handleRefObject.DecRefHandle();
    }
    [[nodiscard]] TESObjectREFR* Get() const&
    {
        return m_ref;
    }
    [[nodiscard]] TESObjectREFR* Get() const&& = delete;

  private:
    TESObjectREFR* m_ref{};
};
} // namespace Coop::Native
