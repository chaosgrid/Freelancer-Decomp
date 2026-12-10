// The room camera: the ICamera every RoomObject owns, and the one the Thorn camera pool pushes
// the active script camera into.
//
// Retail: freelancer.exe, the room camera class.

#pragma once

// The virtual functions after the common ICamera prefix do not follow the original's order;
// SetPosition, SetOrientation and SetTransform are non-virtual here.

#include "Common/CmnMisc.h"

struct Rect;
struct ViewRect;

class CRoomCamera : public ICamera
{
public:
    // m_RefCount = 1, identity orientation, zero position, identity view, then
    // InitFromViewRect on the ViewRect that Create built with RectToViewRect.
    explicit CRoomCamera(ViewRect const& viewport);
    // No member teardown.
    virtual ~CRoomCamera();

    Genresult DACOM_API QueryInterface(char const* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    const Vector* DACOM_API GetPosition() override;
    const Matrix* DACOM_API GetOrientation() override;
    int const* DACOM_API GetViewport() override;
    float DACOM_API GetHalfFovXDeg() override;
    float DACOM_API GetFovYDeg() override;
    float DACOM_API GetZNear() override;
    float DACOM_API GetZFar() override;
    float DACOM_API GetAspect() override;
    double DACOM_API GetXScaleOverNear() override;
    double DACOM_API GetYScaleOverNear() override;
    int DACOM_API Project(float* outX, float* outY, float* outZ,
                          const Vector* world) override;
    void DACOM_API Unproject(Vector* outWorld3, float screenX,
                             float screenY) override;
    int DACOM_API ClassifySphere(const Vector* center,
                                 float radius) override;
    const Transform* DACOM_API GetViewTransform() override;

    // The common prefix's remaining slots, plus two port-only placeholders.
    int DACOM_API ProjectVec(Vector* out3, const Vector* world) override;
    void GetVelocity(Vector* out3) override;
    int SetProperty(char const* key, char const* value) override;
    virtual void DACOM_API Slot20();
    virtual void DACOM_API Slot21();

    // Copy three floats to +0x80.
    void SetPosition(Vector const* pos3);
    // Copy nine floats to +0x5c.
    void SetOrientation(Matrix const* orient9);
    // Copy twelve floats -- orientation then position -- to +0x5c.
    void SetTransform(Transform const* transform);

    // Non-virtual init from a ViewRect (null selects 0,0,639,479).
    void InitFromViewRect(int const* viewRect4);
    // Rebuild the X side plane and m_XScale from m_TanHalfFovX.
    void RebuildPlaneX();
    // Rebuild the Y side plane and YScale from m_TanHalfFovY.
    void RebuildPlaneY();

    // One edge of m_Viewport (GetViewport is the ICamera slot).
    int GetViewportEdge(int index) const { return m_Viewport[index]; }

    // posOrient12 is position (3) then orientation (9), as RoomCameraCreate lays it out.
    static CRoomCamera* Create(float const* posOrient12, Rect const& viewport,
                               float halfFovXDeg, float zNear, float zFar);
    // Setters for the Thorn control callbacks: the horizontal half-angle (the aspect comes
    // from the live viewport), zNear (then both planes rebuilt from the stored half-angles),
    // zFar.
    void SetHalfFovXValue(const float* halfFovXDeg);
    void SetZNearValue(const float* zNear);
    void SetZFarValue(const float* zFar);

    // The room camera's twin of UpdateLetterbox: the same amount step and bar
    // geometry, but the room camera has no viewport setter, so its viewport, half extents,
    // tangents, half-angles, aspect and side planes are rebuilt inline from its own
    // GetHalfFovXDeg half-angle. Callers: the Gameflow tick with the frame time, the Gameflow
    // letterbox reset with 0, and the menu's intro tick. A null camera advances the amount and
    // nothing more. Defined in Letterbox.cpp.
    static void UpdateLetterbox(CRoomCamera* cam, float deltaSeconds);

private:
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
    Transform m_WorldXform;        // +0x5c  orientation, then the position at +0x80
    Transform m_View;              // +0x8c  GetViewTransform's output

    struct LayoutCheck;
};

// Origin, identity, Rect {0, 0, render surface width, render surface height},
// 35 / 0.25 / 1e6.
CRoomCamera* RoomCameraCreate();

// Deletes a non-null camera, bypassing the ref count.
void RoomCameraDestroy(CRoomCamera* camera);

// SetPosition / SetOrientation / SetTransform on the camera.
void RoomCameraSetPosition(CRoomCamera* camera, Vector const* pos3);
void RoomCameraSetOrientation(CRoomCamera* camera, Matrix const* orient9);
void RoomCameraSetTransform(CRoomCamera* camera, Transform const* transform);

// Set the horizontal half-angle; the aspect comes from the live viewport.
void RoomCameraSetHalfFovX(CRoomCamera* camera, float halfFovXDeg);
// Store ZNear, then rebuild both planes from the stored half-angles.
void RoomCameraSetZNear(CRoomCamera* camera, float zNear);
// Store ZFar.
void RoomCameraSetZFar(CRoomCamera* camera, float zFar);

// Scale by 1 / |v|, no zero test.
void RoomVec3Normalize(Vector* v);

// The lazily acquired 3DMathEngine that CRoomCamera::Project, CRoomCamera::GetViewTransform and
// the light factory share. Nothing releases it.
struct CI3DMathEngine;
extern CI3DMathEngine* g_LightsCameraMath;
CI3DMathEngine* LightsCameraMath();
