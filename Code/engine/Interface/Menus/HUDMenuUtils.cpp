#include <Interface/Menus/HUDMenuUtils.h>
#include <NetImmerse/NiCamera.h>
#include <VersionDb.h>

namespace HUDMenuUtils
{
bool WorldPtToScreenPt3(const NiPoint3& aWorldPt, NiPoint3& aScreenPt)
{
    POINTER_SKYRIMSE(float[4][4], s_matrix, 406126);
    POINTER_SKYRIMSE(NiRect<float>, s_port, 406160);

    return NiCamera::WorldPtToScreenPt3(reinterpret_cast<float*>(s_matrix.Get()), s_port.Get(), &aWorldPt, &aScreenPt.x, &aScreenPt.y, &aScreenPt.z, 1e-5f);
}
} // namespace HUDMenuUtils
