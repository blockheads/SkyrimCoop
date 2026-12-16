#pragma once
#include <Actor.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <core/ActorTypes.h>

namespace Coop::Native
{
// Hold the reference returned by GetSmartPointer through the call. A form id alone
// can name an unrelated reference after deletion or a load.
class Reference
{
  public:
    Reference() = default;
    explicit Reference(const ActorSource& aSource)
    {
        if (!aSource.handle)
            m_pActor = PlayerCharacter::Get();
        else
            Resolve(aSource.handle, nullptr, aSource.form);
    }
    explicit Reference(uint32_t aHandle)
    {
        Resolve(aHandle, nullptr, 0);
    }
    Reference(uint32_t aHandle, const Actor* apIdentity, uint32_t aForm)
    {
        Resolve(aHandle, apIdentity, aForm);
    }

  private:
    void Resolve(uint32_t aHandle, const Actor* apIdentity, uint32_t aForm)
    {
        ENGINE_FUNCTION(resolve, 17201);
        resolve(aHandle, m_pRef);
        if (m_pRef && m_pRef->formType == Actor::Type && (!apIdentity || m_pRef == apIdentity) &&
            (!aForm || m_pRef->formID == aForm) && !m_pRef->IsDeleted())
            m_pActor = static_cast<Actor*>(m_pRef);
    }

  public:
    Reference(const Reference&) = delete;
    Reference& operator=(const Reference&) = delete;
    Reference(Reference&&) = delete;
    Reference& operator=(Reference&&) = delete;
    ~Reference()
    {
        if (m_pRef)
            m_pRef->handleRefObject.DecRefHandle();
    }
    // The VM can still serialize this handle after the actor has the deleted flag.
    [[nodiscard]] bool StillNames(const Actor* apActor, uint32_t aForm) const
    {
        return m_pRef && m_pRef == apActor && m_pRef->formID == aForm;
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
