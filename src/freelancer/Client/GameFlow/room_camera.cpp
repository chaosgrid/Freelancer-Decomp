// The room camera: projection, viewport and frustum setup of the ICamera every RoomObject owns,
// including the port's Hor+ widescreen adjustment. Declared in room_camera.h.
//
// Retail: freelancer.exe, the room camera class (FUN_00556280).

#include "GameFlow/room_camera.h"

#include "common_csys.h"
#include "common_text.h"
#include "dacom.h"
#include "Core/globals.h"
#include "Core/widescreen.h"   // port-only (Hor+)
#include "x86math.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// Layout: every field sits where FUN_00556280 / FUN_005564b0 write it.
static_assert(offsetof(FRoomCamera, Viewport) == 0x04, "room camera ViewRect +0x04");
static_assert(offsetof(FRoomCamera, HalfFovXDeg) == 0x14, "room camera +0x14");
static_assert(offsetof(FRoomCamera, ZNear) == 0x1c, "room camera +0x1c");
static_assert(offsetof(FRoomCamera, TanHalfFovX) == 0x24, "room camera +0x24");
static_assert(offsetof(FRoomCamera, HalfWidth) == 0x30, "room camera +0x30");
static_assert(offsetof(FRoomCamera, PlaneX) == 0x40, "room camera +0x40");
static_assert(offsetof(FRoomCamera, PlaneY) == 0x4c, "room camera +0x4c");
static_assert(offsetof(FRoomCamera, RefCount) == 0x58, "room camera +0x58");
static_assert(offsetof(FRoomCamera, Orient) == 0x5c, "room camera Orient +0x5c");
static_assert(offsetof(FRoomCamera, Pos) == 0x80, "room camera Pos +0x80");
static_assert(offsetof(FRoomCamera, View) == 0x8c, "room camera View +0x8c");
static_assert(sizeof(FRoomCamera) == 0xbc, "room camera operator_new(0xbc)");

namespace
{
    // .rdata 0x005c901c (0x3c0efa35) -- pi / 360, used on a DOUBLED half-angle.
    const float kPiOver360 = 0.008726646192371845f;
    // .rdata 0x005c77f4 (0x3c8efa35) -- pi / 180.
    const float kPiOver180 = 0.01745329238474369f;
    // .rdata 0x005c8928 (double) -- 180 / pi.
    const double kRadToDeg = 57.29577791868205;
    // .rdata 0x005e139c (0xbfaaaaab) -- -4/3, FUN_005564b0's provisional Y scale.
    const float kMinusFourThirds = -1.3333333730697632f;
    // .rdata 0x005dbc98 (double) -- ClassifySphere's "centre on the eye plane" epsilon.
    const double kClassifyEpsilon = 0.0001;
    // .rdata 0x005df814 (0xc0490fdb) -- -pi.
    const float kMinusPi = -3.1415927410125732f;


    // FUN_0041a390 -- normalise in place. Sum order (x*x + y*y) + z*z; 1/len is kept unrounded
    // on the x87 stack and each component is multiplied by it.
    void NormalizeXyz(float* V)
    {
        const double Len = sqrt(((double)V[0] * V[0] +
                                 (double)V[1] * V[1]) +
                                (double)V[2] * V[2]);
        const double Inv = 1.0 / Len;
        V[0] = (float)(Inv * V[0]);
        V[1] = (float)(Inv * V[1]);
        V[2] = (float)(Inv * V[2]);
    }

    // FUN_00556e00's second normalise loads the same three floats but sums
    // (y*y + z*z) + x*x.
    void NormalizeYzx(Vector* V)
    {
        const double Len = sqrt(((double)V->y * V->y +
                                 (double)V->z * V->z) +
                                (double)V->x * V->x);
        const double Inv = 1.0 / Len;
        V->x = (float)(Inv * V->x);
        V->y = (float)(Inv * V->y);
        V->z = (float)(Inv * V->z);
    }

    // Port-only Hor+ (widescreen.h): +0x14 keeps the horizontal half-angle on a 4:3 surface,
    // +0x24 / the X plane / XScale take its tangent times this factor.
    double HorPlusScale(FRoomCamera const* Camera)
    {
        return WidescreenHorPlusScale((long long)Camera->Viewport[2] -
                                      Camera->Viewport[0] + 1);
    }
}

// DAT_006799bc (room_camera.h).
I3DMathEngine* G_LightsCameraMath = nullptr;

I3DMathEngine* LightsCameraMath()
{
    if (G_LightsCameraMath == nullptr)
        G_LightsCameraMath = Acquire3DMathEngine();
    return G_LightsCameraMath;
}

FRoomCamera::FRoomCamera(ViewRect const& Viewport)
    : RefCount(1)
{
    // FUN_00556280's head: FUN_004215b0 on +0x5c, FUN_004b5150 on +0x8c.
    int Index = 0;
    MatrixSetIdentity(Orient);
    Pos.x = 0.0f;
    Pos.y = 0.0f;
    Pos.z = 0.0f;
    for (Index = 0; Index < 12; ++Index)
        View[Index] = 0.0f;
    View[0] = 1.0f;
    View[4] = 1.0f;
    View[8] = 1.0f;

    InitFromViewRect(&Viewport.Left);
}

FRoomCamera::~FRoomCamera()
{
    // FUN_00556bd0: restamps the abstract base vtable (.rdata 0x005e1354) and returns.
}

void FRoomCamera::InitFromViewRect(int const* ViewRect4)
{
    // FUN_005564b0.
    YScale = 1.0f;
    XScale = -1.0f;
    ZNear = 1.0f;
    ZFar = 100000.0f;
    Aspect = 1.3333333730697632f;       // 0x3faaaaab
    TanHalfFovX = 1.0f;
    TanHalfFovY = 0.75f;
    if (ViewRect4 != nullptr)
    {
        Viewport[0] = ViewRect4[0];
        Viewport[1] = ViewRect4[1];
        Viewport[2] = ViewRect4[2];
        Viewport[3] = ViewRect4[3];
    }
    else
    {
        Viewport[0] = 0;
        Viewport[1] = 0;
        Viewport[2] = 0x27f;
        Viewport[3] = 0x1df;
    }

    // The extents are right-left and bottom-top, no +1 here.
    HalfWidth = (float)(Viewport[2] - Viewport[0]) * 0.5f;
    HalfHeight = (float)(Viewport[3] - Viewport[1]) * 0.5f;
    XScale = HalfWidth;
    YScale = HalfHeight * kMinusFourThirds;

    HalfFovXDeg = (float)(atan2(1.0, 1.0) * kRadToDeg);
    PlaneX.x = 1.0f;
    PlaneX.y = 0.0f;
    PlaneX.z = 1.0f;
    NormalizeXyz(&PlaneX.x);
    XScale = HalfWidth / TanHalfFovX;

    HalfFovYDeg = (float)(atan2((double)TanHalfFovY, 1.0) * kRadToDeg);
    PlaneY.x = 0.0f;
    PlaneY.z = TanHalfFovY;
    PlaneY.y = 1.0f;
    NormalizeXyz(&PlaneY.x);
    YScale = -(HalfHeight / TanHalfFovY);
}

void FRoomCamera::RebuildPlaneX()
{
    // FUN_005566a0.
    // Port-only Hor+: +0x14 is the 4:3 angle the widened +0x24 came from (retail: the angle of
    // +0x24 itself, atan2(TanHalfFovX, 1)).
    HalfFovXDeg = (float)(
        atan2((double)TanHalfFovX / HorPlusScale(this), 1.0) * kRadToDeg);
    PlaneX.x = 1.0f;
    PlaneX.z = TanHalfFovX;
    PlaneX.y = 0.0f;
    NormalizeXyz(&PlaneX.x);
    XScale = HalfWidth / TanHalfFovX;
}

void FRoomCamera::RebuildPlaneY()
{
    // FUN_00556710.
    HalfFovYDeg = (float)(atan2((double)TanHalfFovY, 1.0) * kRadToDeg);
    PlaneY.x = 0.0f;
    PlaneY.z = TanHalfFovY;
    PlaneY.y = 1.0f;
    NormalizeXyz(&PlaneY.x);
    YScale = -(HalfHeight / TanHalfFovY);
}

GENRESULT DACOM_API FRoomCamera::QueryInterface(char const* Iid, void** Out)
{
    // LAB_00558600: one-entry table at .rdata 0x005e143c {"1.11_ICamera", offset 0}.
    if (strcmp(Iids::Camera, Iid) == 0)
    {
        AddRef();
        *Out = this;
        return GR_OK;
    }
    *Out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API FRoomCamera::AddRef()
{
    // LAB_005586b0.
    RefCount += 1;
    return RefCount;
}

unsigned long DACOM_API FRoomCamera::Release()
{
    // LAB_005586c0: the decrement stops at zero; at zero the count is set back to 1 and slot 17
    // (the scalar deleting destructor FUN_005585e0) runs.
    if (RefCount > 0)
        RefCount -= 1;
    if (RefCount == 0)
    {
        RefCount = 1;
        delete this;
        return 0;
    }
    return RefCount;
}

const Vector* DACOM_API FRoomCamera::GetPosition()
{
    return &Pos;
}

const Matrix* DACOM_API FRoomCamera::GetOrientation()
{
    return &Orient;
}

int const* DACOM_API FRoomCamera::GetViewport()
{
    return Viewport;
}

float DACOM_API FRoomCamera::GetHalfFovXDeg()
{
    return HalfFovXDeg;
}

float DACOM_API FRoomCamera::GetFovYDeg()
{
    return HalfFovYDeg;
}

float DACOM_API FRoomCamera::GetZNear()
{
    return ZNear;
}

float DACOM_API FRoomCamera::GetZFar()
{
    return ZFar;
}

float DACOM_API FRoomCamera::GetAspect()
{
    return Aspect;
}

// LAB_00556680 / LAB_00556690: the quotient is returned unrounded on the x87 stack.
double DACOM_API FRoomCamera::GetXScaleOverNear()
{
    return (double)XScale / ZNear;
}

double DACOM_API FRoomCamera::GetYScaleOverNear()
{
    return (double)YScale / ZNear;
}

int DACOM_API FRoomCamera::Project(float* OutX, float* OutY, float* OutZ, const Vector* World)
{
    // LAB_005568b0. Slot 4 hands back +0x5c, which retail passes to the math
    // engine's InverseTransform (+0x3c) as a whole Transform: the orientation and the
    // position that follows it at +0x80.
    Transform const* Xform = reinterpret_cast<Transform const*>(GetOrientation());
    I3DMathEngine* Math = LightsCameraMath();
    Vector Local;
    Math->InverseTransform(Local, *Xform, *World);

    // Fails when -near < z or the compare is unordered.
    if (!(-ZNear >= Local.z))
        return 0;

    // DAT_005c7500 = -1.0f.
    const double K = -1.0 / (double)Local.z;
    *OutX = (float)(((double)Local.x * XScale * K + Viewport[0]) +
                               HalfWidth);
    *OutY = (float)(((double)Local.y * YScale * K + Viewport[1]) +
                               HalfHeight);
    *OutZ = -Local.z;
    return 1;
}

void DACOM_API FRoomCamera::Unproject(Vector* OutWorld3, float ScreenX, float ScreenY)
{
    // LAB_00556950. Both screen offsets are rounded to float in their argument
    // slots before the orientation is fetched through slot 4.
    const float A =
        (float)((ScreenX - ((double)Viewport[0] + HalfWidth)) / XScale);
    const float B =
        (float)((ScreenY - ((double)Viewport[1] + HalfHeight)) / YScale);
    const float* M = reinterpret_cast<const float*>(GetOrientation());

    // out = M * (A, B, -1), row by row, with retail's temporaries: M1*B, M0*A and M6*A are
    // rounded to floats; M4*B, M3*A and M7*B stay on the x87 stack.
    const float M1B = (float)((double)M[1] * (double)B);
    const double M4B = (double)M[4] * (double)B;
    const double M7B = (double)M[7] * (double)B;
    const float M0A = (float)((double)M[0] * (double)A);
    const double M3A = (double)M[3] * (double)A;
    const float M6A = (float)((double)M[6] * (double)A);
    const float R0 = (float)((double)M0A + (double)M1B);
    const float R1 = (float)(M3A + M4B);
    const float R2 = (float)((double)M6A + M7B);
    OutWorld3->x = (float)((double)R0 - (double)M[2]);
    OutWorld3->y = (float)((double)R1 - (double)M[5]);
    OutWorld3->z = (float)((double)R2 - (double)M[8]);

    OutWorld3->x = ZNear * OutWorld3->x;
    OutWorld3->y = ZNear * OutWorld3->y;
    OutWorld3->z = ZNear * OutWorld3->z;
}

int DACOM_API FRoomCamera::ClassifySphere(const Vector* Center, float Radius)
{
    // LAB_00556780. Centre is already in camera space (-Z forward).
    // 1 = outside, 2 = too small on screen, 3 = straddling a plane, 4 = inside. Every sum and
    // product below stays on the x87 stack in retail (double here); only the -R temporary is
    // stored as a float.
    const double Z = Center->z;
    const double R = Radius;

    // Each compare below keeps retail's polarity, so a NaN takes the same branch as on the x87.
    if (R - (double)ZNear < Z)
        return kSphereOutside;

    int Result = kSphereInside;
    const double S = R + Z;
    if (!(S < -(double)ZNear))
        Result = kSphereStraddling;
    if (S < -(double)ZFar)
        return kSphereOutside;
    if (!(R - (double)ZFar < Z))
        Result = kSphereStraddling;

    // Side planes, against the float -R.
    const float NegRadius = -Radius;
    double Dist = fabs((double)Center->x) * (double)PlaneX.x +
                  (double)PlaneX.z * Z;
    if (Dist > R)
        return kSphereOutside;
    if (!(Dist < (double)NegRadius))
        Result = kSphereStraddling;

    Dist = fabs((double)Center->y) * (double)PlaneY.y +
           (double)PlaneY.z * Z;
    if (Dist > R)
        return kSphereOutside;
    if (!(Dist < (double)NegRadius))
        Result = kSphereStraddling;

    // |z| below 1e-4 (or a NaN) skips the size test.
    if (!(fabs(Z) >= kClassifyEpsilon))
        return Result;

    // The projected area ((YScale*XScale)*Q)*Q * -pi against 1.0f.
    const double Q = -(R / Z);
    const double Area = (double)YScale * (double)XScale * Q * Q *
                        (double)kMinusPi;
    if (Area < 1.0)
        return kSphereTooSmall;
    return Result;
}

const Transform* DACOM_API FRoomCamera::GetViewTransform()
{
    // LAB_00556aa0.
    I3DMathEngine* Math = LightsCameraMath();
    Vector Rotated;
    Math->TransposeTransform(Rotated, Orient, Pos);

    View[0] = Orient.E[0][0];
    View[1] = Orient.E[1][0];
    View[2] = Orient.E[2][0];
    View[3] = Orient.E[0][1];
    View[4] = Orient.E[1][1];
    View[5] = Orient.E[2][1];
    View[6] = Orient.E[0][2];
    View[7] = Orient.E[1][2];
    View[8] = Orient.E[2][2];
    View[9] = -Rotated.x;
    View[10] = -Rotated.y;
    View[11] = -Rotated.z;
    return reinterpret_cast<const Transform*>(View);
}

int DACOM_API FRoomCamera::ProjectVec(Vector* /*Out3*/, const Vector* /*World*/)
{
    // This class's slot 17 is its scalar deleting destructor (FUN_005585e0), not a
    // ProjectVec; see room_camera.h. Destruction goes through Release / RoomCameraDestroy.
    // The int return only follows the shared header (space camera slot 17 returns Project's
    // result); nothing in the port reaches this override.
    return 0;
}

void FRoomCamera::GetVelocity(Vector* /*Out3*/)
{
    // This class's slot 18 is LAB_00556a90 (GetOrientation again); see room_camera.h.
}

int FRoomCamera::SetProperty(char const* /*Key*/, char const* /*Value*/)
{
    // This class's slot 19 is SetPosition (FUN_00556b70); see room_camera.h.
    return 0;
}

void DACOM_API FRoomCamera::Slot20()
{
    // This class's slot 20 is SetOrientation (FUN_00556b90); see room_camera.h.
}

void DACOM_API FRoomCamera::Slot21()
{
    // This class's slot 21 is SetTransform (LAB_00556bb0); see room_camera.h.
}

void FRoomCamera::SetPosition(Vector const* Pos3)
{
    // FUN_00556b70.
    Pos.x = Pos3->x;
    Pos.y = Pos3->y;
    Pos.z = Pos3->z;
}

void FRoomCamera::SetOrientation(Matrix const* Orient9)
{
    // FUN_00556b90.
    Orient = *Orient9;
}

void FRoomCamera::SetTransform(float const* Transform12)
{
    // LAB_00556bb0: 0xc dwords into +0x5c -- the orientation and then the position.
    memcpy(&Orient, Transform12, sizeof(Orient));
    memcpy(&Pos, Transform12 + 9, sizeof(Pos));
}

FRoomCamera* RoomCameraConstruct(float const* PosOrient12, Rect const& Viewport,
                                 float HalfFovXDeg, float ZNear, float ZFar)
{
    // FUN_00556280.
    const ViewRect Edges = Rect_to_ViewRect(Viewport);
    FRoomCamera* Cam = new FRoomCamera(Edges);

    // Tan of the doubled angle times pi/360, rounded to float in the argument slot.
    const float Tan = (float)(
        tan(((double)HalfFovXDeg + HalfFovXDeg) * kPiOver360));
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 and the X plane the widened tangent
    // (retail: +0x24 = Tan itself).
    Cam->TanHalfFovX = (float)((double)Tan * HorPlusScale(Cam));
    Cam->HalfFovXDeg = (float)(atan2((double)Tan, 1.0) * kRadToDeg);
    // FUN_00556480(+0x40, 1.0, 0, tan) then FUN_0041a390.
    Cam->PlaneX.x = 1.0f;
    Cam->PlaneX.y = 0.0f;
    Cam->PlaneX.z = Cam->TanHalfFovX;
    NormalizeXyz(&Cam->PlaneX.x);
    Cam->XScale = Cam->HalfWidth / Cam->TanHalfFovX;
    Cam->Aspect = Cam->TanHalfFovX / Cam->TanHalfFovY;

    // Width / Height of the Rect argument (extents, not edges), unrounded.
    const double RectAspect =
        (double)Viewport.Width / (double)Viewport.Height;
    Cam->Aspect = (float)RectAspect;
    const double TanY = (double)Cam->TanHalfFovX / RectAspect;
    Cam->TanHalfFovY = (float)TanY;
    Cam->HalfFovYDeg = (float)(atan2(TanY, 1.0) * kRadToDeg);
    Cam->PlaneY.x = 0.0f;
    Cam->PlaneY.z = Cam->TanHalfFovY;
    Cam->PlaneY.y = 1.0f;
    // FUN_00410190 returns the length; the ctor divides and scales inline.
    NormalizeXyz(&Cam->PlaneY.x);
    Cam->ZNear = ZNear;
    Cam->YScale = -(Cam->HalfHeight / Cam->TanHalfFovY);

    // (x + x) * 0.5 is stored back, then tan(x * pi/180) and FUN_005566a0.
    const double HalfX = ((double)Cam->HalfFovXDeg + Cam->HalfFovXDeg) * 0.5;
    Cam->HalfFovXDeg = (float)HalfX;
    // Port-only Hor+: retail stores tan(HalfX * pi/180) unscaled.
    Cam->TanHalfFovX = (float)(tan(HalfX * kPiOver180) * HorPlusScale(Cam));
    Cam->RebuildPlaneX();
    Cam->Aspect = Cam->TanHalfFovX / Cam->TanHalfFovY;

    const double HalfY = ((double)Cam->HalfFovYDeg + Cam->HalfFovYDeg) * 0.5;
    Cam->HalfFovYDeg = (float)HalfY;
    Cam->TanHalfFovY = (float)tan(HalfY * kPiOver180);
    Cam->RebuildPlaneY();
    Cam->Aspect = Cam->TanHalfFovX / Cam->TanHalfFovY;
    Cam->ZFar = ZFar;

    Cam->SetPosition(reinterpret_cast<Vector const*>(PosOrient12));
    Cam->SetOrientation(reinterpret_cast<Matrix const*>(PosOrient12 + 3));
    return Cam;
}

FRoomCamera* RoomCameraCreate()
{
    // FUN_00556be0.
    float PosOrient[12];
    int Index = 0;
    for (Index = 0; Index < 12; ++Index)
        PosOrient[Index] = 0.0f;
    PosOrient[3] = 1.0f;
    PosOrient[7] = 1.0f;
    PosOrient[11] = 1.0f;
    const Rect Viewport(0, 0, (int)G_RenderSurfaceWidth,
                        (int)G_RenderSurfaceHeight);
    return RoomCameraConstruct(PosOrient, Viewport, 35.0f, 0.25f, 1000000.0f);
}

void RoomCameraDestroy(FRoomCamera* Camera)
{
    // FUN_00556ca0.
    if (Camera != nullptr)
        delete Camera;
}

void RoomCameraSetPosition(FRoomCamera* Camera, Vector const* Pos3)
{
    // FUN_00556cb0.
    Camera->SetPosition(Pos3);
}

void RoomCameraSetOrientation(FRoomCamera* Camera, Matrix const* Orient9)
{
    // FUN_00556cc0.
    Camera->SetOrientation(Orient9);
}

void RoomCameraSetTransform(FRoomCamera* Camera, float const* Transform12)
{
    // FUN_00556cd0.
    Camera->SetTransform(Transform12);
}

void RoomCameraSetHalfFovX(FRoomCamera* Camera, float HalfFovXDeg)
{
    RoomCameraSetHalfFovXValue(Camera, &HalfFovXDeg);
}

void RoomCameraSetHalfFovXValue(FRoomCamera* Camera, const float* HalfFovXDeg)
{
    // FUN_00556ce0.
    int const* Edges = Camera->GetViewport();
    const double Tan = tan(((double)(*HalfFovXDeg) + *HalfFovXDeg) * kPiOver360);
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 and the X plane the widened tangent
    // (retail: TanX = Tan).
    const double TanX = Tan * HorPlusScale(Camera);
    Camera->TanHalfFovX = (float)TanX;
    Camera->HalfFovXDeg = (float)(atan2(Tan, 1.0) * kRadToDeg);
    Camera->PlaneX.x = 1.0f;
    Camera->PlaneX.y = 0.0f;
    Camera->PlaneX.z = (float)TanX;
    NormalizeXyz(&Camera->PlaneX.x);
    Camera->XScale = Camera->HalfWidth / Camera->TanHalfFovX;

    // Inclusive edges, so both extents get +1 here.
    const int Width = Edges[2] - Edges[0] + 1;
    const int Height = Edges[3] - Edges[1] + 1;
    const double EdgeAspect = (double)Width / (double)Height;
    Camera->Aspect = (float)EdgeAspect;
    const double TanY = (double)Camera->TanHalfFovX / EdgeAspect;
    Camera->TanHalfFovY = (float)TanY;
    Camera->HalfFovYDeg = (float)(atan2(TanY, 1.0) * kRadToDeg);
    Camera->PlaneY.x = 0.0f;
    Camera->PlaneY.y = 1.0f;
    Camera->PlaneY.z = (float)TanY;
    NormalizeXyz(&Camera->PlaneY.x);
    Camera->YScale = -(Camera->HalfHeight / Camera->TanHalfFovY);
}

void RoomCameraSetZNear(FRoomCamera* Camera, float ZNear)
{
    RoomCameraSetZNearValue(Camera, &ZNear);
}

void RoomCameraSetZNearValue(FRoomCamera* Camera, const float* ZNear)
{
    // FUN_00556e00.
    // Retail consumes the raw argument with FLD/FSTP at this callee boundary.
    Camera->ZNear = *ZNear;

    const double TanX =
        tan(((double)Camera->HalfFovXDeg + Camera->HalfFovXDeg) * kPiOver360);
    // Port-only Hor+: +0x14 keeps the 4:3 angle, +0x24 (and the X plane built from it) widens
    // (retail: +0x24 = TanX).
    Camera->TanHalfFovX = (float)(TanX * HorPlusScale(Camera));
    Camera->HalfFovXDeg = (float)(atan2(TanX, 1.0) * kRadToDeg);
    Camera->PlaneX.x = 1.0f;
    Camera->PlaneX.z = Camera->TanHalfFovX;
    Camera->PlaneX.y = 0.0f;
    NormalizeXyz(&Camera->PlaneX.x);
    Camera->XScale = Camera->HalfWidth / Camera->TanHalfFovX;
    Camera->Aspect = Camera->TanHalfFovX / Camera->TanHalfFovY;

    const double TanY =
        tan(((double)Camera->HalfFovYDeg + Camera->HalfFovYDeg) * kPiOver360);
    Camera->TanHalfFovY = (float)TanY;
    Camera->HalfFovYDeg = (float)(atan2(TanY, 1.0) * kRadToDeg);
    Camera->PlaneY.x = 0.0f;
    Camera->PlaneY.z = Camera->TanHalfFovY;
    Camera->PlaneY.y = 1.0f;
    NormalizeYzx(&Camera->PlaneY);

    // 1 / TanHalfFovY is kept unrounded for both products.
    const double InvTanY = 1.0 / (double)Camera->TanHalfFovY;
    Camera->YScale = (float)(-(InvTanY * Camera->HalfHeight));
    Camera->Aspect = (float)(InvTanY * Camera->TanHalfFovX);
}

void RoomCameraSetZFar(FRoomCamera* Camera, float ZFar)
{
    RoomCameraSetZFarValue(Camera, &ZFar);
}

void RoomCameraSetZFarValue(FRoomCamera* Camera, const float* ZFar)
{
    // FUN_00556f10: ordinary floating assignment at the raw input boundary.
    Camera->ZFar = *ZFar;
}

void RoomVec3Normalize(Vector* V)
{
    // FUN_0041a390.
    NormalizeXyz(&V->x);
}
