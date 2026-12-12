#pragma once
#include <Actor.h>
#include <Functions/References.h>

namespace Coop::Native
{
// Hold the reference returned by GetSmartPointer through the call. A form id alone
// can name an unrelated reference after deletion or a load.
class Reference
{
  public:
    Reference() = default;
    Reference(uint32_t aHandle, const Actor* apIdentity, uint32_t aForm)
    {
        ENGINE_FUNCTION(resolve, 17201);
        resolve(aHandle, m_pRef);
        if (m_pRef && m_pRef == apIdentity && m_pRef->formID == aForm && !m_pRef->IsDeleted())
            m_pActor = static_cast<Actor*>(m_pRef);
    }
    Reference(const Reference&) = delete;
    Reference& operator=(const Reference&) = delete;
    Reference(Reference&&) = delete;
    Reference& operator=(Reference&&) = delete;
    ~Reference()
    {
        if (m_pRef)
            m_pRef->handleRefObject.DecRefHandle();
    }
    [[nodiscard]] Actor* Get() const&& = delete;
    [[nodiscard]] Actor* Get() const&
    {
        return m_pActor;
    }

  private:
    TESObjectREFR* m_pRef{};
    Actor* m_pActor{};
};
} // namespace Coop::Native
