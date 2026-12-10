// CThornCamera and CThornCameraReference: the objects CAMERA and MONITOR entities of a Thorn
// script are bound to.
//
// The Thorn camera pool (g_GFCameraPool) the cameras take their slots from is declared here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#pragma once

// A CThornCamera owns one slot of the camera pool (g_GFCameraPool, below): its geo and camera
// facets write the slot, and push into the slot's room camera only while the slot is the
// active one. A CThornCameraReference holds another script's camera in m_Target and forwards
// every facet call to it.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

class CRoomCamera;

// The Thorn camera pool. Every non-reference Thorn camera and monitor takes a slot
// (CThornCamera::Register); the slot with the highest priority among those allowed to be
// active is the one whose position, orientation, fov and clip planes are pushed into its room
// camera (RoomCameraSet*).

// One pool slot.
struct GFCameraSlot
{
    CRoomCamera* Camera;     // the room camera this slot drives
    Vector Pos;
    Matrix Orient;
    float HalfFovXDeg;
    float ZNear;
    float ZFar;
};

// The whole pool: 256 slots, their priorities and flags, and the active slot.
struct GFCameraPool
{
    GFCameraSlot Slots[0x100];
    int Priority[0x100];               // -1 when free
    unsigned char CanBeActive[0x100];
    unsigned char Occupied[0x100];
    int ActiveIndex;                   // -1 when none

    // Every slot back to the defaults, every priority -1, both byte arrays 0, no active slot
    // (constructor and destructor alike).
    GFCameraPool();
    ~GFCameraPool();
    void Reset();

    // Takes the first free slot; returns -1 when all 256
    // are taken. The new slot becomes active when it may and outranks the active one. Nothing
    // is pushed into the camera here.
    int Allocate(int slotPriority, CRoomCamera* camera, unsigned char slotCanBeActive);

    // Frees the slot; when it was the active one, the highest
    // priority occupied slot that may be active takes over and its whole state is pushed into
    // its camera.
    void Free(int slot);
};

extern GFCameraPool g_GFCameraPool;

struct CThornCamera : CThornComponent
{
    // Base ctor, then m_PoolSlot = -1 (no pool slot yet).
    CThornCamera(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // g_GFCameraPool.Allocate(priority, camera, canBeActive) into m_PoolSlot. Callers:
    // GFScript::SpawnMonitor (1), SpawnCamera (0), SpawnCameraReference (0).
    void Register(CRoomCamera* camera, int priority, unsigned char canBeActive);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // ICameraControl (CameraSlot4, SetAspect, CameraSlot9 and GetAspect keep the defaults)
    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearObject) override;
    Genresult DACOM_API SetFar(const float* farObject) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

private:
    int m_PoolSlot; // index into g_GFCameraPool, -1 until Register
};

struct CThornCameraReference : CThornReference
{
    // Base ctor, then m_Target = null. GFScript::SpawnCameraReference writes the target
    // afterwards.
    CThornCameraReference(Csys const& scriptFrame, GFScript* inOwner,
                          ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // ICameraControl
    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearObject) override;
    Genresult DACOM_API SetFar(const float* farObject) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    // CThornComponent (Stop: CThornReference's)
    InstanceIndex GetEngineInstance() override;

    // m_Target: the referenced camera, or null.
};
