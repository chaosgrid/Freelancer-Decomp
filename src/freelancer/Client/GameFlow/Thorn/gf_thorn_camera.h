// Thorn_Camera and Thorn_CameraReference: the objects CAMERA and MONITOR entities of a Thorn
// script are bound to. RTTI .?AUThorn_Camera@@ / .?AUThorn_CameraReference@@.
//
// The Thorn camera pool (G_GfCameraPool) the cameras take their slots from is declared here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#pragma once

// A Thorn_Camera (operator new(0x70), ctor FUN_004507a0, identity vtable 0x005ccbbc) owns one
// slot of the camera pool DAT_00668b00 (G_GfCameraPool, below): its geo and camera facets
// write the slot, and push into the slot's room camera only while the slot is the active one.
// A Thorn_CameraReference (operator new(0x70), ctor FUN_00450c60, identity vtable 0x005ccd5c)
// holds another script's camera at +0x6c and forwards every facet call to it.

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "GameFlow/Thorn/gf_thorn_component.h"

class FRoomCamera;

// The Thorn camera pool at .data 0x00668b00 (ScriptCamera.cpp unit, FUN_00450370 ..
// FUN_00450680). Every non-reference Thorn camera and monitor takes a slot
// (FUN_00450830); the slot with the highest priority among those allowed to be active
// is the one whose position, orientation, fov and clip planes are pushed into its room
// camera (FUN_00556cb0 .. FUN_00556f10).

// One 0x40-byte pool slot.
struct FGfCameraSlot
{
    FRoomCamera* Camera;     // +0x00  the room camera (RoomObject+0x500) this slot drives
    Vector Pos;            // +0x04
    Matrix Orient;           // +0x10
    float HalfFovXDeg;       // +0x34  35.0
    float ZNear;             // +0x38  0.25
    float ZFar;              // +0x3c  1e6
};

// The whole pool object, 0x4604 bytes at 0x00668b00.
struct FGfCameraPool
{
    FGfCameraSlot Slots[0x100];        // +0x0000  DAT_00668b00
    int Priority[0x100];               // +0x4000  DAT_0066cb00, -1 when free
    unsigned char bCanBeActive[0x100]; // +0x4400  DAT_0066cf00
    unsigned char bOccupied[0x100];    // +0x4500  DAT_0066d000
    int ActiveIndex;                   // +0x4600  DAT_0066d100, -1 when none

    // LAB_00450370 (static init) and LAB_00450440 (its atexit twin): every slot back to the
    // defaults, every priority -1, both byte arrays 0, no active slot.
    FGfCameraPool();
    ~FGfCameraPool();
    void Reset();

    // FUN_00450580 (thiscall, RET 0xc). Takes the first free slot; returns -1 when all 256
    // are taken. The new slot becomes active when it may and outranks the active one. Nothing
    // is pushed into the camera here.
    int Allocate(int SlotPriority, FRoomCamera* Camera, unsigned char bSlotCanBeActive);

    // FUN_00450680 (thiscall, RET 4). Frees the slot; when it was the active one, the highest
    // priority occupied slot that may be active takes over and its whole state is pushed into
    // its camera.
    void Free(int Slot);
};

extern FGfCameraPool G_GfCameraPool;

struct FThornCamera : FThornComponent
{
    // FUN_004507a0 (thiscall, RET 0xc) -- base ctor, then +0x6c = -1 (no pool slot yet).
    FThornCamera(Csys const& ScriptFrame, FGfScript* InOwner, FThornEntitySnap const* Desc);

    // FUN_00450830 (thiscall, RET 0xc) -- G_GfCameraPool.Allocate(Priority, Camera,
    // bCanBeActive) into +0x6c. Callers: the spawn factories FUN_0044d9b0 (1), FUN_0044dba0 (0),
    // FUN_0044dc20 (0).
    void Register(FRoomCamera* Camera, int Priority, unsigned char bCanBeActive);

    // ICompoundControl (0x005ccbe8 / 0x005ccbec)
    GENRESULT DACOM_API SetTransform(const Transform* Transform12) override; // 11 LAB_00450940
    GENRESULT DACOM_API GetTransform(Transform* OutTransform12) override;    // 12 LAB_00450aa0

    // IGeoTransformControl (0x005ccb5c..0x005ccb68)
    GENRESULT DACOM_API SetPosition(const Vector* Position) override;           // 3  LAB_00450880
    GENRESULT DACOM_API SetOrientation(const Matrix* Orient9) override;         // 4  LAB_004508e0
    GENRESULT DACOM_API GetPosition(Vector* OutPosition) override;        // 5  LAB_004509f0
    GENRESULT DACOM_API GetOrientation(Matrix* OutOrient9) override;      // 6  LAB_00450a50

    // ICameraControl (0x005ccb24..0x005ccb48; slots 4, 5, 9, 10 stay LAB_00454190)
    GENRESULT DACOM_API SetFov(const float* Fov) override;                      // 3  LAB_00450b40
    GENRESULT DACOM_API SetNear(const float* Near) override;                    // 6  LAB_00450b80
    GENRESULT DACOM_API SetFar(const float* Far) override;                      // 7  LAB_00450bc0
    GENRESULT DACOM_API GetFov(float* OutFov) override;                  // 8  LAB_00450c00
    GENRESULT DACOM_API GetNear(float* OutNear) override;                // 11 LAB_00450c20
    GENRESULT DACOM_API GetFar(float* OutFar) override;                  // 12 LAB_00450c40

    // identity tail
    void Stop() override;                                                // 14 LAB_00450860
    InstanceIndex GetEngineInstance() override;                                  // 17 FUN_00450870

    int PoolSlot; // +0x6c index into G_GfCameraPool, -1 until Register
};

struct FThornCameraReference : FThornComponent
{
    // FUN_00450c60 (thiscall, RET 0xc) -- base ctor, then +0x6c = 0. The spawn FUN_0044dc20
    // writes the target afterwards.
    FThornCameraReference(Csys const& ScriptFrame, FGfScript* InOwner,
                          FThornEntitySnap const* Desc);

    // ICompoundControl
    GENRESULT DACOM_API SetTransform(const Transform* Transform12) override; // 11 LAB_00450dc0
    GENRESULT DACOM_API GetTransform(Transform* OutTransform12) override;    // 12 LAB_00450ea0

    // IGeoTransformControl
    GENRESULT DACOM_API SetPosition(const Vector* Position) override;           // 3  LAB_00450d20
    GENRESULT DACOM_API SetOrientation(const Matrix* Orient9) override;         // 4  LAB_00450d70
    GENRESULT DACOM_API GetPosition(Vector* OutPosition) override;        // 5  LAB_00450e00
    GENRESULT DACOM_API GetOrientation(Matrix* OutOrient9) override;      // 6  LAB_00450e50

    // ICameraControl
    GENRESULT DACOM_API SetFov(const float* Fov) override;                      // 3  LAB_00450ee0
    GENRESULT DACOM_API SetNear(const float* Near) override;                    // 6  LAB_00450f30
    GENRESULT DACOM_API SetFar(const float* Far) override;                      // 7  LAB_00450f80
    GENRESULT DACOM_API GetFov(float* OutFov) override;                  // 8  LAB_00450fd0
    GENRESULT DACOM_API GetNear(float* OutNear) override;                // 11 LAB_00451020
    GENRESULT DACOM_API GetFar(float* OutFar) override;                  // 12 LAB_00451070

    // identity tail
    void Stop() override;                                                // 14 LAB_00450cd0
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00450ce0

    FThornComponent* Target; // +0x6c the referenced camera, or null
};
