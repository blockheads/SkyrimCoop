#include <NetImmerse/NiCamera.h>
#include <VersionDb.h>
#include <Functions/Core.h>
#include <Functions/Graphics.h>

NiCamera* NiCamera::WorldRoot() noexcept
{
    ENGINE_FUNCTION(s_worldRootCamera, 36609);
    return s_worldRootCamera.Get()();
}

bool NiCamera::WorldPtToScreenPt3(const NiPoint3& in, NiPoint3& out, float tolerance)
{
    ENGINE_FUNCTION(s_w2s, 70639);

    return s_w2s(this, &in, &out.x, &out.y, &out.z, tolerance);
}

bool NiCamera::WorldPtToScreenPt3(float* matrix, const NiRect<float>* port, const NiPoint3* p_in, float* x_out, float* y_out, float* z_out, float zeroTolerance)
{
    ENGINE_FUNCTION(s_w2s, 70640);

    return s_w2s(matrix, port, p_in, x_out, y_out, z_out, zeroTolerance);
}
