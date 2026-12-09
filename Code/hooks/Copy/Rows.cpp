#include <Copy/Rows.h>

#include <Actor.h>
#include <Forms/TESForm.h>

template <> std::optional<std::variant<OwnedRef, CopyRef>> SideAt<OwnedRef, CopyRef>::At(uint32_t aFormId) noexcept
{
    return SideOf(Cast<Actor>(TESForm::GetById(aFormId)));
}
