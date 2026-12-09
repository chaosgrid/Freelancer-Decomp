// Thorn_Camera and Thorn_CameraReference: the objects CAMERA and MONITOR entities of a Thorn
// script are bound to. RTTI .?AUThorn_Camera@@ / .?AUThorn_CameraReference@@.
//
// The Thorn camera pool (g_GFCameraPool) the cameras take their slots from is declared here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#pragma once

// A Thorn_Camera (operator new(0x70), ctor FUN_004507a0, identity vtable 0x005ccbbc) owns one
// slot of the camera pool DAT_00668b00 (g_GFCameraPool, below): its geo and camera facets
// write the slot, and push into the slot's room camera only while the slot is the active one.
// A Thorn_CameraReference (operator new(0x70), ctor FUN_00450c60, identity vtable 0x005ccd5c)
// holds another script's camera at +0x6c and forwards every facet call to it.

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "ThornComponent.h"

class CRoomCamera;

// The Thorn camera pool at .data 0x00668b00 (ScriptCamera.cpp unit, FUN_00450370 ..
// FUN_00450680). Every non-reference Thorn camera and monitor takes a slot
// (FUN_00450830); the slot with the highest priority among those allowed to be active
// is the one whose position, orientation, fov and clip planes are pushed into its room
// camera (FUN_00556cb0 .. FUN_00556f10).

// One 0x40-byte pool slot.
// Retail size 0x40.
struct GFCameraSlot
{
    CRoomCamera* Camera;     // +0x00  the room camera (RoomObject+0x500) this slot drives
    Vector Pos;
    Matrix Orient;
    float HalfFovXDeg;
    float ZNear;
    float ZFar;
};

// The whole pool object, 0x4604 bytes at 0x00668b00.
struct GFCameraPool
{
    GFCameraSlot Slots[0x100];
    int Priority[0x100];               // +0x4000  DAT_0066cb00, -1 when free
    unsigned char CanBeActive[0x100];
    unsigned char Occupied[0x100];
    int ActiveIndex;                   // +0x4600  DAT_0066d100, -1 when none

    // LAB_00450370 (static init) and LAB_00450440 (its atexit twin): every slot back to the
    // defaults, every priority -1, both byte arrays 0, no active slot.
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
    // Base ctor, then +0x6c = -1 (no pool slot yet).
    CThornCamera(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // FUN_00450830 (thiscall, RET 0xc) -- g_GFCameraPool.Allocate(Priority, Camera,
    // bCanBeActive) into +0x6c. Callers: the spawn factories FUN_0044d9b0 (1), FUN_0044dba0 (0),
    // FUN_0044dc20 (0).
    void Register(CRoomCamera* camera, int priority, unsigned char canBeActive);

    // ICompoundControl (0x005ccbe8 / 0x005ccbec)
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00450940
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl (0x005ccb5c..0x005ccb68)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00450880
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // ICameraControl (0x005ccb24..0x005ccb48; slots 4, 5, 9, 10 stay LAB_00454190)
    Genresult DACOM_API SetFov(const float* fov) override;                      // 3  LAB_00450b40
    Genresult DACOM_API SetNear(const float* nearObject) override;                    // 6  LAB_00450b80
    Genresult DACOM_API SetFar(const float* farObject) override;                      // 7  LAB_00450bc0
    Genresult DACOM_API GetFov(float* outFov) override;                  // 8  LAB_00450c00
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    // identity tail
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

private:
    int m_PoolSlot; // +0x6c index into g_GFCameraPool, -1 until Register
};

struct CThornCameraReference : CThornReference
{
    // FUN_00450c60 (thiscall, RET 0xc) -- base ctor, then +0x6c = 0. The spawn FUN_0044dc20
    // writes the target afterwards.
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

    // identity tail (Stop: CThornReference's, LAB_00450cd0)
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00450ce0

    // m_Target (+0x6c): the referenced camera, or null.
};
