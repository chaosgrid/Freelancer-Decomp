// The room camera: projection, viewport and frustum setup of the ICamera every RoomObject owns,
// including the port's Hor+ widescreen adjustment. Declared in RoomCamera.h.
//
// Retail: freelancer.exe, the room camera class (FUN_00556280).

#include "RoomCamera.h"

#include "Common/Csys.h"
#include "Common/RichText.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"   // port-only (Hor+)
#include "X86Math/X86Math.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// Layout: every field sits where FUN_00556280 / FUN_005564b0 write it.
struct CRoomCamera::LayoutCheck
{
    static_assert(offsetof(CRoomCamera, m_Viewport) == 0x04, "room camera ViewRect +0x04");
    static_assert(offsetof(CRoomCamera, m_HalfFovXDeg) == 0x14, "room camera +0x14");
    static_assert(offsetof(CRoomCamera, m_ZNear) == 0x1c, "room camera +0x1c");
    static_assert(offsetof(CRoomCamera, m_TanHalfFovX) == 0x24, "room camera +0x24");
    static_assert(offsetof(CRoomCamera, m_HalfWidth) == 0x30, "room camera +0x30");
    static_assert(offsetof(CRoomCamera, m_PlaneX) == 0x40, "room camera +0x40");
    static_assert(offsetof(CRoomCamera, m_PlaneY) == 0x4c, "room camera +0x4c");
    static_assert(offsetof(CRoomCamera, m_RefCount) == 0x58, "room camera +0x58");
    static_assert(offsetof(CRoomCamera, m_Orient) == 0x5c, "room camera Orient +0x5c");
    static_assert(offsetof(CRoomCamera, m_Pos) == 0x80, "room camera Pos +0x80");
    static_assert(offsetof(CRoomCamera, m_View) == 0x8c, "room camera View +0x8c");
};
static_assert(sizeof(CRoomCamera) == 0xbc, "room camera operator_new(0xbc)");

// Helpers local to this file.
namespace
{
    // .rdata 0x005c901c (0x3c0efa35) -- pi / 360, used on a DOUBLED half-angle.
    const float PI_OVER360 = 0.008726646192371845f;
    // .rdata 0x005c77f4 (0x3c8efa35) -- pi / 180.
    const float PI_OVER180 = 0.01745329238474369f;
    // .rdata 0x005c8928 (double) -- 180 / pi.
    const double RAD_TO_DEG = 57.29577791868205;
    // .rdata 0x005e139c (0xbfaaaaab) -- -4/3, FUN_005564b0's provisional Y scale.
    const float MINUS_FOUR_THIRDS = -1.3333333730697632f;
    // .rdata 0x005dbc98 (double) -- ClassifySphere's "centre on the eye plane" epsilon.
    const double CLASSIFY_EPSILON = 0.0001;
    // .rdata 0x005df814 (0xc0490fdb) -- -pi.
    const float MINUS_PI = -3.1415927410125732f;


    // FUN_0041a390 -- normalise in place. Sum order (x*x + y*y) + z*z; 1/len is kept unrounded
    // on the x87 stack and each component is multiplied by it.
    void NormalizeXyz(float* v)
    {
        const double len = sqrt(((double)v[0] * v[0] +
                                 (double)v[1] * v[1]) +
                                (double)v[2] * v[2]);
        const double inv = 1.0 / len;
        v[0] = (float)(inv * v[0]);
        v[1] = (float)(inv * v[1]);
        v[2] = (float)(inv * v[2]);
    }

    // FUN_00556e00's second normalise loads the same three floats but sums
    // (y*y + z*z) + x*x.
    void NormalizeYzx(Vector* v)
    {
        const double len = sqrt(((double)v->y * v->y +
                                 (double)v->z * v->z) +
                                (double)v->x * v->x);
        const double inv = 1.0 / len;
        v->x = (float)(inv * v->x);
        v->y = (float)(inv * v->y);
        v->z = (float)(inv * v->z);
    }

    // Port-only Hor+ (Widescreen.h): +0x14 keeps the horizontal half-angle on a 4:3 surface,
    // +0x24 / the X plane / m_XScale take its tangent times this factor.
    double HorPlusScale(CRoomCamera const* camera)
    {
        return WidescreenHorPlusScale((long long)camera->GetViewportEdge(2) -
                                      camera->GetViewportEdge(0) + 1);
    }
} // namespace

// DAT_006799bc (RoomCamera.h).
CI3DMathEngine* g_LightsCameraMath = nullptr;

CI3DMathEngine* LightsCameraMath()
{
    if (g_LightsCameraMath == nullptr)
        g_LightsCameraMath = Acquire3DMathEngine();
    return g_LightsCameraMath;
}

CRoomCamera::CRoomCamera(ViewRect const& viewport)
    : m_RefCount(1)
{
    // FUN_00556280's head: FUN_004215b0 on +0x5c, FUN_004b5150 on +0x8c.
    MatrixSetIdentity(m_Orient);
    m_Pos.x = 0.0f;
    m_Pos.y = 0.0f;
    m_Pos.z = 0.0f;
    TransformSetIdentity(m_View);

    InitFromViewRect(&viewport.left);
}

CRoomCamera::~CRoomCamera()
{
    // FUN_00556bd0: restamps the abstract base vtable (.rdata 0x005e1354) and returns.
}

void CRoomCamera::InitFromViewRect(int const* viewRect4)
{
    // FUN_005564b0.
    m_YScale = 1.0f;
    m_XScale = -1.0f;
    m_ZNear = 1.0f;
    m_ZFar = 100000.0f;
    m_Aspect = 1.3333333730697632f;       // 0x3faaaaab
    m_TanHalfFovX = 1.0f;
    m_TanHalfFovY = 0.75f;
    if (viewRect4 != nullptr)
    {
        m_Viewport[0] = viewRect4[0];
        m_Viewport[1] = viewRect4[1];
        m_Viewport[2] = viewRect4[2];
        m_Viewport[3] = viewRect4[3];
    }
    else
    {
        m_Viewport[0] = 0;
        m_Viewport[1] = 0;
        m_Viewport[2] = 0x27f;
        m_Viewport[3] = 0x1df;
    }

    // The extents are right-left and bottom-top, no +1 here.
    m_HalfWidth = (float)(m_Viewport[2] - m_Viewport[0]) * 0.5f;
    m_HalfHeight = (float)(m_Viewport[3] - m_Viewport[1]) * 0.5f;
    m_XScale = m_HalfWidth;
    m_YScale = m_HalfHeight * MINUS_FOUR_THIRDS;

    m_HalfFovXDeg = (float)(atan2(1.0, 1.0) * RAD_TO_DEG);
    m_PlaneX.x = 1.0f;
    m_PlaneX.y = 0.0f;
    m_PlaneX.z = 1.0f;
    NormalizeXyz(&m_PlaneX.x);
    m_XScale = m_HalfWidth / m_TanHalfFovX;

    m_HalfFovYDeg = (float)(atan2((double)m_TanHalfFovY, 1.0) * RAD_TO_DEG);
    m_PlaneY.x = 0.0f;
    m_PlaneY.z = m_TanHalfFovY;
    m_PlaneY.y = 1.0f;
    NormalizeXyz(&m_PlaneY.x);
    m_YScale = -(m_HalfHeight / m_TanHalfFovY);
}

void CRoomCamera::RebuildPlaneX()
{
    // FUN_005566a0.
    // Port-only Hor+: +0x14 is the 4:3 angle the widened +0x24 came from (retail: the angle of
    // +0x24 itself, atan2(m_TanHalfFovX, 1)).
    m_HalfFovXDeg = (float)(
        atan2((double)m_TanHalfFovX / HorPlusScale(this), 1.0) * RAD_TO_DEG);
    m_PlaneX.x = 1.0f;
    m_PlaneX.z = m_TanHalfFovX;
    m_PlaneX.y = 0.0f;
    NormalizeXyz(&m_PlaneX.x);
    m_XScale = m_HalfWidth / m_TanHalfFovX;
}

void CRoomCamera::RebuildPlaneY()
{
    // FUN_00556710.
    m_HalfFovYDeg = (float)(atan2((double)m_TanHalfFovY, 1.0) * RAD_TO_DEG);
    m_PlaneY.x = 0.0f;
    m_PlaneY.z = m_TanHalfFovY;
    m_PlaneY.y = 1.0f;
    NormalizeXyz(&m_PlaneY.x);
    m_YScale = -(m_HalfHeight / m_TanHalfFovY);
}

Genresult DACOM_API CRoomCamera::QueryInterface(char const* iid, void** out)
{
    // LAB_00558600: one-entry table at .rdata 0x005e143c {"1.11_ICamera", offset 0}.
    if (strcmp(Iids::g_Camera, iid) == 0)
    {
        AddRef();
        *out = this;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CRoomCamera::AddRef()
{
    // LAB_005586b0.
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CRoomCamera::Release()
{
    // LAB_005586c0: the decrement stops at zero; at zero the count is set back to 1 and slot 17
    // (the scalar deleting destructor FUN_005585e0) runs.
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return m_RefCount;
}

const Vector* DACOM_API CRoomCamera::GetPosition()
{
    return &m_Pos;
}

const Matrix* DACOM_API CRoomCamera::GetOrientation()
{
    return &m_Orient;
}

int const* DACOM_API CRoomCamera::GetViewport()
{
    return m_Viewport;
}

float DACOM_API CRoomCamera::GetHalfFovXDeg()
{
    return m_HalfFovXDeg;
}

float DACOM_API CRoomCamera::GetFovYDeg()
{
    return m_HalfFovYDeg;
}

float DACOM_API CRoomCamera::GetZNear()
{
    return m_ZNear;
}

float DACOM_API CRoomCamera::GetZFar()
{
    return m_ZFar;
}

float DACOM_API CRoomCamera::GetAspect()
{
    return m_Aspect;
}

// LAB_00556680 / LAB_00556690: the quotient is returned unrounded on the x87 stack.
double DACOM_API CRoomCamera::GetXScaleOverNear()
{
    return (double)m_XScale / m_ZNear;
}

double DACOM_API CRoomCamera::GetYScaleOverNear()
{
    return (double)m_YScale / m_ZNear;
}

int DACOM_API CRoomCamera::Project(float* outX, float* outY, float* outZ, const Vector* world)
{
    // LAB_005568b0. Slot 4 hands back +0x5c, which retail passes to the math
    // engine's InverseTransform (+0x3c) as a whole Transform: the orientation and the
    // position that follows it at +0x80.
    Transform const* xform = reinterpret_cast<Transform const*>(GetOrientation());
    CI3DMathEngine* math = LightsCameraMath();
    Vector local;
    math->InverseTransform(local, *xform, *world);

    // Fails when -near < z or the compare is unordered.
    if (!(-m_ZNear >= local.z))
        return 0;

    // DAT_005c7500 = -1.0f.
    const double k = -1.0 / (double)local.z;
    *outX = (float)(((double)local.x * m_XScale * k + m_Viewport[0]) +
                               m_HalfWidth);
    *outY = (float)(((double)local.y * m_YScale * k + m_Viewport[1]) +
                               m_HalfHeight);
    *outZ = -local.z;
    return 1;
}

void DACOM_API CRoomCamera::Unproject(Vector* outWorld3, float screenX, float screenY)
{
    // LAB_00556950. Both screen offsets are rounded to float in their argument
    // slots before the orientation is fetched through slot 4.
    const float a =
        (float)((screenX - ((double)m_Viewport[0] + m_HalfWidth)) / m_XScale);
    const float b =
        (float)((screenY - ((double)m_Viewport[1] + m_HalfHeight)) / m_YScale);
    const Matrix* m = GetOrientation();

    // out = M * (A, B, -1), row by row, with retail's temporaries: M01*B, M00*A and M20*A are
    // rounded to floats; M11*B, M10*A and M21*B stay on the x87 stack.
    const float m1B = (float)((double)m->e[0][1] * (double)b);
    const double m4B = (double)m->e[1][1] * (double)b;
    const double m7B = (double)m->e[2][1] * (double)b;
    const float m0A = (float)((double)m->e[0][0] * (double)a);
    const double m3A = (double)m->e[1][0] * (double)a;
    const float m6A = (float)((double)m->e[2][0] * (double)a);
    const float r0 = (float)((double)m0A + (double)m1B);
    const float r1 = (float)(m3A + m4B);
    const float r2 = (float)((double)m6A + m7B);
    outWorld3->x = (float)((double)r0 - (double)m->e[0][2]);
    outWorld3->y = (float)((double)r1 - (double)m->e[1][2]);
    outWorld3->z = (float)((double)r2 - (double)m->e[2][2]);

    outWorld3->x = m_ZNear * outWorld3->x;
    outWorld3->y = m_ZNear * outWorld3->y;
    outWorld3->z = m_ZNear * outWorld3->z;
}

int DACOM_API CRoomCamera::ClassifySphere(const Vector* center, float radius)
{
    // LAB_00556780. Centre is already in camera space (-Z forward).
    // 1 = outside, 2 = too small on screen, 3 = straddling a plane, 4 = inside. Every sum and
    // product below stays on the x87 stack in retail (double here); only the -R temporary is
    // stored as a float.
    const double z = center->z;
    const double r = radius;

    // Each compare below keeps retail's polarity, so a NaN takes the same branch as on the x87.
    if (r - (double)m_ZNear < z)
        return SPHERE_OUTSIDE;

    int result = SPHERE_INSIDE;
    const double s = r + z;
    if (!(s < -(double)m_ZNear))
        result = SPHERE_STRADDLING;
    if (s < -(double)m_ZFar)
        return SPHERE_OUTSIDE;
    if (!(r - (double)m_ZFar < z))
        result = SPHERE_STRADDLING;

    // Side planes, against the float -R.
    const float negRadius = -radius;
    double dist = fabs((double)center->x) * (double)m_PlaneX.x +
                  (double)m_PlaneX.z * z;
    if (dist > r)
        return SPHERE_OUTSIDE;
    if (!(dist < (double)negRadius))
        result = SPHERE_STRADDLING;

    dist = fabs((double)center->y) * (double)m_PlaneY.y +
           (double)m_PlaneY.z * z;
    if (dist > r)
        return SPHERE_OUTSIDE;
    if (!(dist < (double)negRadius))
        result = SPHERE_STRADDLING;

    // |z| below 1e-4 (or a NaN) skips the size test.
    if (!(fabs(z) >= CLASSIFY_EPSILON))
        return result;

    // The projected area ((YScale*m_XScale)*Q)*Q * -pi against 1.0f.
    const double q = -(r / z);
    const double area = (double)m_YScale * (double)m_XScale * q * q *
                        (double)MINUS_PI;
    if (area < 1.0)
        return SPHERE_TOO_SMALL;
    return result;
}

const Transform* DACOM_API CRoomCamera::GetViewTransform()
{
    // LAB_00556aa0.
    CI3DMathEngine* math = LightsCameraMath();
    Vector rotated;
    math->TransposeTransform(rotated, m_Orient, m_Pos);

    m_View.rotation.e[0][0] = m_Orient.e[0][0];
    m_View.rotation.e[0][1] = m_Orient.e[1][0];
    m_View.rotation.e[0][2] = m_Orient.e[2][0];
    m_View.rotation.e[1][0] = m_Orient.e[0][1];
    m_View.rotation.e[1][1] = m_Orient.e[1][1];
    m_View.rotation.e[1][2] = m_Orient.e[2][1];
    m_View.rotation.e[2][0] = m_Orient.e[0][2];
    m_View.rotation.e[2][1] = m_Orient.e[1][2];
    m_View.rotation.e[2][2] = m_Orient.e[2][2];
    m_View.translation.x = -rotated.x;
    m_View.translation.y = -rotated.y;
    m_View.translation.z = -rotated.z;
    return &m_View;
}

int DACOM_API CRoomCamera::ProjectVec(Vector* /*Out3*/, const Vector* /*World*/)
{
    // This class's slot 17 is its scalar deleting destructor (FUN_005585e0), not a
    // ProjectVec; see RoomCamera.h. Destruction goes through Release / RoomCameraDestroy.
    // The int return only follows the shared header (space camera slot 17 returns Project's
    // result); nothing in the port reaches this override.
    return 0;
}

void CRoomCamera::GetVelocity(Vector* /*Out3*/)
{
    // This class's slot 18 is LAB_00556a90 (GetOrientation again); see RoomCamera.h.
}

int CRoomCamera::SetProperty(char const* /*Key*/, char const* /*Value*/)
{
    // This class's slot 19 is SetPosition (FUN_00556b70); see RoomCamera.h.
    return 0;
}

void DACOM_API CRoomCamera::Slot20()
{
    // This class's slot 20 is SetOrientation (FUN_00556b90); see RoomCamera.h.
}

void DACOM_API CRoomCamera::Slot21()
{
    // This class's slot 21 is SetTransform (LAB_00556bb0); see RoomCamera.h.
}

void CRoomCamera::SetPosition(Vector const* pos3)
{
    // FUN_00556b70.
    m_Pos.x = pos3->x;
    m_Pos.y = pos3->y;
    m_Pos.z = pos3->z;
}

void CRoomCamera::SetOrientation(Matrix const* orient9)
{
    // FUN_00556b90.
    m_Orient = *orient9;
}

void CRoomCamera::SetTransform(Transform const* transform)
{
    // LAB_00556bb0: 0xc dwords into +0x5c -- the orientation and then the position.
    m_Orient = transform->rotation;
    m_Pos = transform->translation;
}

CRoomCamera* RoomCameraConstruct(float const* posOrient12, Rect const& viewport,
                                 float halfFovXDeg, float zNear, float zFar)
{
    // FUN_00556280.
    const ViewRect edges = RectToViewRect(viewport);
    CRoomCamera* cam = new CRoomCamera(edges);

    // Tan of the doubled angle times pi/360, rounded to float in the argument slot.
    const float tanValue = (float)(
        tan(((double)halfFovXDeg + halfFovXDeg) * PI_OVER360));
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 and the X plane the widened tangent
    // (retail: +0x24 = Tan itself).
    cam->m_TanHalfFovX = (float)((double)tanValue * HorPlusScale(cam));
    cam->m_HalfFovXDeg = (float)(atan2((double)tanValue, 1.0) * RAD_TO_DEG);
    // FUN_00556480(+0x40, 1.0, 0, tan) then FUN_0041a390.
    cam->m_PlaneX.x = 1.0f;
    cam->m_PlaneX.y = 0.0f;
    cam->m_PlaneX.z = cam->m_TanHalfFovX;
    NormalizeXyz(&cam->m_PlaneX.x);
    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;
    cam->m_Aspect = cam->m_TanHalfFovX / cam->m_TanHalfFovY;

    // Width / Height of the Rect argument (extents, not edges), unrounded.
    const double rectAspect =
        (double)viewport.m_Width / (double)viewport.m_Height;
    cam->m_Aspect = (float)rectAspect;
    const double tanY = (double)cam->m_TanHalfFovX / rectAspect;
    cam->m_TanHalfFovY = (float)tanY;
    cam->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    cam->m_PlaneY.x = 0.0f;
    cam->m_PlaneY.z = cam->m_TanHalfFovY;
    cam->m_PlaneY.y = 1.0f;
    // FUN_00410190 returns the length; the ctor divides and scales inline.
    NormalizeXyz(&cam->m_PlaneY.x);
    cam->m_ZNear = zNear;
    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);

    // (x + x) * 0.5 is stored back, then tan(x * pi/180) and FUN_005566a0.
    const double halfX = ((double)cam->m_HalfFovXDeg + cam->m_HalfFovXDeg) * 0.5;
    cam->m_HalfFovXDeg = (float)halfX;
    // Port-only Hor+: retail stores tan(HalfX * pi/180) unscaled.
    cam->m_TanHalfFovX = (float)(tan(halfX * PI_OVER180) * HorPlusScale(cam));
    cam->RebuildPlaneX();
    cam->m_Aspect = cam->m_TanHalfFovX / cam->m_TanHalfFovY;

    const double halfY = ((double)cam->m_HalfFovYDeg + cam->m_HalfFovYDeg) * 0.5;
    cam->m_HalfFovYDeg = (float)halfY;
    cam->m_TanHalfFovY = (float)tan(halfY * PI_OVER180);
    cam->RebuildPlaneY();
    cam->m_Aspect = cam->m_TanHalfFovX / cam->m_TanHalfFovY;
    cam->m_ZFar = zFar;

    cam->SetPosition(reinterpret_cast<Vector const*>(posOrient12));
    cam->SetOrientation(reinterpret_cast<Matrix const*>(posOrient12 + 3));
    return cam;
}

CRoomCamera* RoomCameraCreate()
{
    // FUN_00556be0.
    float posOrient[12];
    int index = 0;
    for (index = 0; index < 12; ++index)
        posOrient[index] = 0.0f;
    posOrient[3] = 1.0f;
    posOrient[7] = 1.0f;
    posOrient[11] = 1.0f;
    const Rect viewport(0, 0, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight);
    return RoomCameraConstruct(posOrient, viewport, 35.0f, 0.25f, 1000000.0f);
}

void RoomCameraDestroy(CRoomCamera* camera)
{
    // FUN_00556ca0.
    if (camera != nullptr)
        delete camera;
}

void RoomCameraSetPosition(CRoomCamera* camera, Vector const* pos3)
{
    // FUN_00556cb0.
    camera->SetPosition(pos3);
}

void RoomCameraSetOrientation(CRoomCamera* camera, Matrix const* orient9)
{
    // FUN_00556cc0.
    camera->SetOrientation(orient9);
}

void RoomCameraSetTransform(CRoomCamera* camera, Transform const* transform)
{
    // FUN_00556cd0.
    camera->SetTransform(transform);
}

void RoomCameraSetHalfFovX(CRoomCamera* camera, float halfFovXDeg)
{
    RoomCameraSetHalfFovXValue(camera, &halfFovXDeg);
}

void RoomCameraSetHalfFovXValue(CRoomCamera* camera, const float* halfFovXDeg)
{
    // FUN_00556ce0.
    int const* edges = camera->GetViewport();
    const double tanValue = tan(((double)(*halfFovXDeg) + *halfFovXDeg) * PI_OVER360);
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 and the X plane the widened tangent
    // (retail: TanX = Tan).
    const double tanX = tanValue * HorPlusScale(camera);
    camera->m_TanHalfFovX = (float)tanX;
    camera->m_HalfFovXDeg = (float)(atan2(tanValue, 1.0) * RAD_TO_DEG);
    camera->m_PlaneX.x = 1.0f;
    camera->m_PlaneX.y = 0.0f;
    camera->m_PlaneX.z = (float)tanX;
    NormalizeXyz(&camera->m_PlaneX.x);
    camera->m_XScale = camera->m_HalfWidth / camera->m_TanHalfFovX;

    // Inclusive edges, so both extents get +1 here.
    const int width = edges[2] - edges[0] + 1;
    const int height = edges[3] - edges[1] + 1;
    const double edgeAspect = (double)width / (double)height;
    camera->m_Aspect = (float)edgeAspect;
    const double tanY = (double)camera->m_TanHalfFovX / edgeAspect;
    camera->m_TanHalfFovY = (float)tanY;
    camera->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    camera->m_PlaneY.x = 0.0f;
    camera->m_PlaneY.y = 1.0f;
    camera->m_PlaneY.z = (float)tanY;
    NormalizeXyz(&camera->m_PlaneY.x);
    camera->m_YScale = -(camera->m_HalfHeight / camera->m_TanHalfFovY);
}

void RoomCameraSetZNear(CRoomCamera* camera, float zNear)
{
    RoomCameraSetZNearValue(camera, &zNear);
}

void RoomCameraSetZNearValue(CRoomCamera* camera, const float* zNear)
{
    // FUN_00556e00.
    // Retail consumes the raw argument with FLD/FSTP at this callee boundary.
    camera->m_ZNear = *zNear;

    const double tanX =
        tan(((double)camera->m_HalfFovXDeg + camera->m_HalfFovXDeg) * PI_OVER360);
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 (and the X plane built from it) widens
    // (retail: +0x24 = TanX).
    camera->m_TanHalfFovX = (float)(tanX * HorPlusScale(camera));
    camera->m_HalfFovXDeg = (float)(atan2(tanX, 1.0) * RAD_TO_DEG);
    camera->m_PlaneX.x = 1.0f;
    camera->m_PlaneX.z = camera->m_TanHalfFovX;
    camera->m_PlaneX.y = 0.0f;
    NormalizeXyz(&camera->m_PlaneX.x);
    camera->m_XScale = camera->m_HalfWidth / camera->m_TanHalfFovX;
    camera->m_Aspect = camera->m_TanHalfFovX / camera->m_TanHalfFovY;

    const double tanY =
        tan(((double)camera->m_HalfFovYDeg + camera->m_HalfFovYDeg) * PI_OVER360);
    camera->m_TanHalfFovY = (float)tanY;
    camera->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    camera->m_PlaneY.x = 0.0f;
    camera->m_PlaneY.z = camera->m_TanHalfFovY;
    camera->m_PlaneY.y = 1.0f;
    NormalizeYzx(&camera->m_PlaneY);

    // 1 / m_TanHalfFovY is kept unrounded for both products.
    const double invTanY = 1.0 / (double)camera->m_TanHalfFovY;
    camera->m_YScale = (float)(-(invTanY * camera->m_HalfHeight));
    camera->m_Aspect = (float)(invTanY * camera->m_TanHalfFovX);
}

void RoomCameraSetZFar(CRoomCamera* camera, float zFar)
{
    RoomCameraSetZFarValue(camera, &zFar);
}

void RoomCameraSetZFarValue(CRoomCamera* camera, const float* zFar)
{
    // FUN_00556f10: ordinary floating assignment at the raw input boundary.
    camera->m_ZFar = *zFar;
}

void RoomVec3Normalize(Vector* v)
{
    // FUN_0041a390.
    NormalizeXyz(&v->x);
}
