#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <adapters/World/Cells.h>

namespace Coop::Native
{
std::optional<uint32_t> Cells::Space(SubjectId aCell) const
{
    // An unload keeps the cell's form (13721), so this also answers for cells far from here.
    if (!m_canAct() || aCell == SubjectId{} || aCell >= SubjectId{0xff000000})
        return {};
    const auto* form = TESForm::GetById(static_cast<uint32_t>(aCell));
    if (!form || form->formType != FormType::Cell || form->IsDeleted())
        return {};
    const auto* cell = static_cast<const TESObjectCELL*>(form);
    if (cell->IsInterior())
        return 0;
    if (cell->worldspace)
        return cell->worldspace->formID;
    return {};
}
} // namespace Coop::Native
