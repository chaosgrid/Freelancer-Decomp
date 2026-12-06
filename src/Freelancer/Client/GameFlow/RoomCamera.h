// The room camera: the ICamera every RoomObject owns, and the one the Thorn camera pool pushes
// the active script camera into.
//
// Retail: freelancer.exe, the room camera class (FUN_00556280).

#pragma once

// The Thorn camera pool (ThornCamera.h) that pushes the active script camera in is DAT_00668b00.
//
// Retail class tree, three vtables stamped in turn by the ctor FUN_00556280:
//   .rdata 0x005e1354  abstract base (FUN_005564a0 / dtor FUN_00556bd0): slots 0..4 and 16 are
//                      _purecall (LAB_005b8064), slot 17 LAB_00556a60 its deleting dtor;
//   .rdata 0x005e1304  intermediate class: QI/AddRef/Release filled in, slots 3/4 still pure,
//                      slot 17 FUN_005585e0;
//   .rdata 0x005e12a4  this class, 22 slots.
// No retail ABI: the common ICamera prefix has 20 methods; retail's room camera tail differs after
// slot 16 (17 deleting dtor, 18 GetOrientation again, 19..21 SetPosition / SetOrientation /
// SetTransform). The port calls those through the non-virtual members below, and the appended
// virtuals do not reproduce the retail tail indices.

#include "Common/CmnMisc.h"

struct Rect;
struct ViewRect;

class CRoomCamera : public ICamera
{
public:
    // FUN_00556280 body after operator_new(0xbc): the three vtable stamps, RefCount = 1,
    // FUN_004215b0 identity orientation, zero position, FUN_004b5150 identity view, then
    // FUN_005564b0(&Viewport) -- the ViewRect the ctor built with Rect_to_ViewRect first.
    explicit CRoomCamera(ViewRect const& viewport);
    // FUN_00556bd0 -- only restamps the base vtable; no member teardown.
    virtual ~CRoomCamera();

    // Slots 0..2 -- LAB_00558600 / LAB_005586b0 / LAB_005586c0.
    Genresult DACOM_API QueryInterface(char const* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // Slots 3..16.
    const Vector* DACOM_API GetPosition() override;          // LAB_00556a80  this + 0x80
    const Matrix* DACOM_API GetOrientation() override;       // LAB_00556a90  this + 0x5c
    int const* DACOM_API GetViewport() override;            // LAB_0040f380  this + 0x04
    float DACOM_API GetHalfFovXDeg() override;              // LAB_00556630  +0x14
    float DACOM_API GetFovYDeg() override;                  // LAB_00556640  +0x18
    float DACOM_API GetZNear() override;                    // LAB_00556650  +0x1c
    float DACOM_API GetZFar() override;                     // LAB_00556660  +0x20
    float DACOM_API GetAspect() override;                   // LAB_00556670  +0x2c
    double DACOM_API GetXScaleOverNear() override;          // LAB_00556680  +0x38 / +0x1c
    double DACOM_API GetYScaleOverNear() override;          // LAB_00556690  +0x3c / +0x1c
    int DACOM_API Project(float* outX, float* outY, float* outZ,
                          const Vector* world) override;     // LAB_005568b0
    void DACOM_API Unproject(Vector* outWorld3, float screenX,
                             float screenY) override;       // LAB_00556950
    int DACOM_API ClassifySphere(const Vector* center,
                                 float radius) override;    // LAB_00556780
    const Transform* DACOM_API GetViewTransform() override;     // LAB_00556aa0

    // The common prefix's remaining slots, plus two port-only placeholders.
    int DACOM_API ProjectVec(Vector* out3, const Vector* world) override;
    void GetVelocity(Vector* out3) override;
    int SetProperty(char const* key, char const* value) override;
    virtual void DACOM_API Slot20();
    virtual void DACOM_API Slot21();

    // Retail slot 19 (FUN_00556b70): copy three floats to +0x80.
    void SetPosition(Vector const* pos3);
    // Retail slot 20 (FUN_00556b90): copy nine floats to +0x5c.
    void SetOrientation(Matrix const* orient9);
    // Retail slot 21 (LAB_00556bb0): copy twelve floats -- orientation then position -- to +0x5c.
    void SetTransform(Transform const* transform);

    // FUN_005564b0 -- non-virtual init from a ViewRect (null selects 0,0,639,479).
    void InitFromViewRect(int const* viewRect4);
    // FUN_005566a0 -- rebuild the X side plane and m_XScale from m_TanHalfFovX.
    void RebuildPlaneX();
    // FUN_00556710 -- rebuild the Y side plane and YScale from m_TanHalfFovY.
    void RebuildPlaneY();

    // One edge of m_Viewport (GetViewport is the ICamera slot).
    int GetViewportEdge(int index) const { return m_Viewport[index]; }

private:
    // The factory and the Thorn setters rebuild the projection key by key; the letterbox
    // reshapes the viewport and both planes.
    friend CRoomCamera* RoomCameraConstruct(float const* posOrient12, Rect const& viewport,
                                            float halfFovXDeg, float zNear, float zFar);
    friend void RoomCameraSetHalfFovXValue(CRoomCamera* camera, const float* halfFovXDeg);
    friend void RoomCameraSetZNearValue(CRoomCamera* camera, const float* zNear);
    friend void RoomCameraSetZFarValue(CRoomCamera* camera, const float* zFar);
    friend void UpdateRoomLetterbox(CRoomCamera* cam, float deltaSeconds);

    int m_Viewport[4];             // +0x04  ViewRect: left, top, right, bottom
    float m_HalfFovXDeg;           // +0x14
    float m_HalfFovYDeg;           // +0x18
    float m_ZNear;                 // +0x1c
    float m_ZFar;                  // +0x20
    float m_TanHalfFovX;           // +0x24
    float m_TanHalfFovY;           // +0x28
    float m_Aspect;                // +0x2c
    float m_HalfWidth;             // +0x30
    float m_HalfHeight;            // +0x34
    float m_XScale;                // +0x38
    float m_YScale;                // +0x3c
    Vector m_PlaneX;             // +0x40
    Vector m_PlaneY;             // +0x4c
    unsigned long m_RefCount;      // +0x58
    Matrix m_Orient;               // +0x5c  followed by Pos -- together a Transform
    Vector m_Pos;                // +0x80
    Transform m_View;              // +0x8c  GetViewTransform's output

    struct LayoutCheck;
};

// FUN_00556280 -- cdecl (Transform12, Rect by value, HalfFovX, ZNear, ZFar). Transform12 is
// position (3) then orientation (9), as FUN_00556be0 lays it out on its stack.
CRoomCamera* RoomCameraConstruct(float const* posOrient12, Rect const& viewport,
                                 float halfFovXDeg, float zNear, float zFar);

// FUN_00556be0 -- origin, identity, Rect {0, 0, DAT_00610850 (640), DAT_00610854 (480)},
// 35 / 0.25 / 1e6.
CRoomCamera* RoomCameraCreate();

// FUN_00556ca0 -- slot 17 with 1 (delete) on a non-null camera, bypassing the ref count.
void RoomCameraDestroy(CRoomCamera* camera);

// FUN_00556cb0 / 556cc0 / 556cd0 -- slots 19 / 20 / 21.
void RoomCameraSetPosition(CRoomCamera* camera, Vector const* pos3);
void RoomCameraSetOrientation(CRoomCamera* camera, Matrix const* orient9);
void RoomCameraSetTransform(CRoomCamera* camera, Transform const* transform);

// FUN_00556ce0 -- set the horizontal half-angle; the aspect comes from the live viewport.
void RoomCameraSetHalfFovX(CRoomCamera* camera, float halfFovXDeg);
// Typed raw-word transport for Thorn control callbacks.
void RoomCameraSetHalfFovXValue(CRoomCamera* camera, const float* halfFovXDeg);
// FUN_00556e00 -- store ZNear, then rebuild both planes from the stored half-angles.
void RoomCameraSetZNear(CRoomCamera* camera, float zNear);
// Typed raw-word transport for Thorn control callbacks.
void RoomCameraSetZNearValue(CRoomCamera* camera, const float* zNear);
// FUN_00556f10 -- store ZFar.
void RoomCameraSetZFar(CRoomCamera* camera, float zFar);
// Typed raw-word transport for Thorn control callbacks.
void RoomCameraSetZFarValue(CRoomCamera* camera, const float* zFar);

// FUN_0041a390 (thiscall on a float[3]) -- scale by 1 / |v|, no zero test.
void RoomVec3Normalize(Vector* v);

// DAT_006799bc -- the lazily acquired 3DMathEngine this retail TU shares: every use tests it and
// fills it from FUN_005b73e0 when null -- CRoomCamera::Project, CRoomCamera::GetViewTransform and
// the light factory FUN_00556fd0. Nothing releases it.
struct CI3DMathEngine;
extern CI3DMathEngine* g_LightsCameraMath;
CI3DMathEngine* LightsCameraMath();
