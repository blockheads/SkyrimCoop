#pragma once
#include <Actor.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/HeldRef.h>
#include <core/ActorTypes.h>

namespace Coop::Native
{
// Hold the reference returned by GetSmartPointer through the call. A form id alone
// can name an unrelated reference after deletion or a load.
class Reference
{
  public:
    Reference() : m_ref(0)
    {
    }
    explicit Reference(const ActorSource& aSource) : Reference(aSource.handle, nullptr, aSource.form)
    {
        if (!aSource.handle)
            m_pActor = PlayerCharacter::Get();
    }
    explicit Reference(uint32_t aHandle) : Reference(aHandle, nullptr, 0)
    {
    }
    Reference(uint32_t aHandle, const Actor* apIdentity, uint32_t aForm) : m_ref(aHandle)
    {
        auto* ref = m_ref.Get();
        if (ref && ref->formType == Actor::Type && (!apIdentity || ref == apIdentity) &&
            (!aForm || ref->formID == aForm) && !ref->IsDeleted())
            m_pActor = static_cast<Actor*>(ref);
    }
    // The VM can still serialize this handle after the actor has the deleted flag.
    [[nodiscard]] bool StillNames(const Actor* apActor, uint32_t aForm) const
    {
        return apActor && m_ref.Get() == apActor && apActor->formID == aForm;
    }
    [[nodiscard]] Actor* Get() const&& = delete;
    [[nodiscard]] Actor* Get() const&
    {
        return m_pActor;
    }

  private:
    HeldRef m_ref;
    Actor* m_pActor{};
};
} // namespace Coop::Native
