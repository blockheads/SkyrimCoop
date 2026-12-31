#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/World/Sites.h>

namespace Coop::Native
{
DropSite SiteIn(const TESObjectCELL& aCell, const std::array<float, 3>& aPosition,
                const std::array<float, 3>& aRotation)
{
    const auto* world = aCell.worldspace;
    return {world ? 0 : aCell.formID, world ? world->formID : 0, aPosition, aRotation};
}

uint32_t CreateAt(TESForm& aBase, const DropSite& aSite)
{
    auto* manager = ModManager::Get();
    auto* cell = aSite.cell ? Cast<TESObjectCELL>(TESForm::GetById(aSite.cell)) : nullptr;
    auto* world = aSite.world ? Cast<TESWorldSpace>(TESForm::GetById(aSite.world)) : nullptr;
    if (!manager || (!cell && !world))
        return 0;
    ENGINE_FUNCTION(create, 13723);
    NiPoint3 position(aSite.position);
    NiPoint3 rotation(aSite.rotation);
    uint32_t handle{}, noRoom{};
    create(manager, handle, &aBase, &position, &rotation, cell, world, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom),
           0, 1);
    return handle;
}

void Shift(TESObjectREFR& aRef, const std::array<float, 3>& aPosition, const std::array<float, 3>& aRotation)
{
    constexpr std::array axes{'X', 'Y', 'Z'};
    for (std::size_t axis = 0; axis < axes.size(); ++axis)
    {
        const auto index = static_cast<int>(axis);
        if (aRef.position[index] != aPosition[axis])
            aRef.SetPositionOnAxis(axes[axis], aPosition[axis]);
        if (aRef.rotation[index] != aRotation[axis])
            aRef.SetAngleOnAxis(axes[axis], glm::degrees(aRotation[axis]));
    }
}
} // namespace Coop::Native
