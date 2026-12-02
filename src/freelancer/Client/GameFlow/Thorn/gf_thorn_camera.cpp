// Thorn_Camera and Thorn_CameraReference: the objects CAMERA and MONITOR entities are bound
// to, driving a slot of the Thorn camera pool. The classes are declared in gf_thorn_camera.h.
//
// The Thorn camera pool (g_GFCameraPool) is defined here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#include "GameFlow/Thorn/gf_thorn_camera.h"

#include "DACOM/DACOM.h"
#include "GameFlow/room_camera.h"

#include <stddef.h>
#include <cstdint>
#include <cstring>

static_assert(sizeof(GFCameraSlot) == 0x40, "pool slot stride 0x40");
static_assert(offsetof(GFCameraSlot, orient) == 0x10, "slot orientation +0x10");
static_assert(offsetof(GFCameraSlot, halfFovXDeg) == 0x34, "slot fov +0x34");
static_assert(offsetof(GFCameraPool, m_Priority) == 0x4000, "pool priorities +0x4000");
static_assert(offsetof(GFCameraPool, m_CanBeActive) == 0x4400, "pool flags +0x4400");
static_assert(offsetof(GFCameraPool, m_Occupied) == 0x4500, "pool occupancy +0x4500");
static_assert(offsetof(GFCameraPool, m_ActiveIndex) == 0x4600, "pool active +0x4600");

namespace
{
    // The slot defaults every writer of the pool uses (static init, Allocate, Free).
    void ResetSlot(GFCameraSlot& slot)
    {
        slot.camera = nullptr;
        slot.pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(slot.orient);
        slot.halfFovXDeg = 35.0f;
        slot.zNear = 0.25f;
        slot.zFar = 1000000.0f;
    }
}

// Retail builds this object in LAB_00450370 from the _initterm table and resets it again in
// LAB_00450440 at exit; a static object with a ctor and a dtor is that pair.
GFCameraPool g_GFCameraPool;

GFCameraPool::GFCameraPool()
{
    Reset();
}

GFCameraPool::~GFCameraPool()
{
    // LAB_00450440 runs the slot loop twice (defaults first, then defaults with the priority
    // and byte arrays); the second pass alone leaves the same state.
    Reset();
}

void GFCameraPool::Reset()
{
    int index = 0;
    for (index = 0; index < 0x100; ++index)
    {
        ResetSlot(m_Slots[index]);
        m_Priority[index] = -1;
        m_CanBeActive[index] = 0;
        m_Occupied[index] = 0;
    }
    m_ActiveIndex = -1;
}

int GFCameraPool::Allocate(int slotPriority, CRoomCamera* camera, unsigned char slotCanBeActive)
{
    // FUN_00450580.
    int slot = 0;
    for (slot = 0; slot < 0x100; ++slot)
    {
        if (m_Occupied[slot] == 0)
            break;
    }
    if (slot == 0x100)
        return -1;

    ResetSlot(m_Slots[slot]);
    m_Slots[slot].camera = camera;
    m_Priority[slot] = slotPriority;
    m_CanBeActive[slot] = slotCanBeActive;
    m_Occupied[slot] = 1;

    // An empty pool compares against -0x100 (signed).
    int activePriority = -0x100;
    if (m_ActiveIndex != -1)
        activePriority = m_Priority[m_ActiveIndex];
    if (slotCanBeActive != 0 && slotPriority > activePriority)
        m_ActiveIndex = slot;
    return slot;
}

void GFCameraPool::Free(int slot)
{
    // FUN_00450680. No range check, as retail.
    const bool wasActive = slot == m_ActiveIndex;
    ResetSlot(m_Slots[slot]);
    m_Priority[slot] = -1;
    m_CanBeActive[slot] = 0;
    m_Occupied[slot] = 0;
    if (!wasActive)
        return;

    int best = -1;
    int bestPriority = -0x100;
    int index = 0;
    for (index = 0; index < 0x100; ++index)
    {
        if (m_Occupied[index] == 0 || m_CanBeActive[index] == 0)
            continue;
        if (m_Priority[index] > bestPriority)
        {
            bestPriority = m_Priority[index];
            best = index;
        }
    }
    m_ActiveIndex = best;
    if (best == -1)
        return;

    // FUN_00556cb0 / cc0 / ce0 / e00 / f10.
    GFCameraSlot& next = m_Slots[best];
    RoomCameraSetPosition(next.camera, &next.pos);
    RoomCameraSetOrientation(next.camera, &next.orient);
    RoomCameraSetHalfFovX(next.camera, next.halfFovXDeg);
    RoomCameraSetZNear(next.camera, next.zNear);
    RoomCameraSetZFar(next.camera, next.zFar);
}

namespace
{
    char const* const g_ScriptCameraFile = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptCamera.cpp";
    char const* const g_InvalidCameraReference =
        "%s(%d) : *** ERROR: Using invalid camera reference %s\n";

    // The pool slot is indexed without a range check by every body below. A slot of -1 --
    // Allocate found the 256 slots full -- would reach the 0x40 bytes before the pool, exactly
    // as retail does.
    GFCameraSlot& PoolSlotAt(int slot)
    {
        return g_GFCameraPool.m_Slots[slot];
    }

    // The head of LAB_00450880 / LAB_00450940: to world through the script frame, into the slot,
    // FUN_00556cb0 when this slot is DAT_0066d100.
    void StorePoolPosition(Csys const& frame, int slot, Vector const* local3)
    {
        Vector const world = frame.TransFromFrame(*reinterpret_cast<Vector const*>(local3));
        GFCameraSlot& target = PoolSlotAt(slot);
        target.pos = world;
        if (slot == g_GFCameraPool.m_ActiveIndex)
            RoomCameraSetPosition(target.camera, &target.pos);
    }

    // LAB_004508e0 / the tail of LAB_00450940: the same for the orientation, FUN_00556cc0.
    void StorePoolOrientation(Csys const& frame, int slot, float const* local9)
    {
        Matrix const world = frame.TransFromFrame(*reinterpret_cast<Matrix const*>(local9));
        GFCameraSlot& target = PoolSlotAt(slot);
        target.orient = world;
        if (slot == g_GFCameraPool.m_ActiveIndex)
            RoomCameraSetOrientation(target.camera, &target.orient);
    }

    void LoadPoolPosition(Csys const& frame, int slot, Vector* out3)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Vector const local = frame.TransToFrame(source.pos);
        *out3 = local;
    }

    void LoadPoolOrientation(Csys const& frame, int slot, float* out9)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Matrix const local = frame.TransToFrame(source.orient);
        memcpy(out9, &local, sizeof(float) * 9);
    }

    Genresult ReportInvalidReference(char const* name, int line)
    {
        g_Fdump(FDUMP_ERROR, g_InvalidCameraReference, g_ScriptCameraFile, line, name);
        return THORN_REFERENCE_MISSING;
    }
}

// ---------------------------------------------------------------------------------------
// Thorn_Camera
// ---------------------------------------------------------------------------------------

// FUN_004507a0.
CThornCamera::CThornCamera(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_PoolSlot(-1)
{
}

// FUN_00450830.
void CThornCamera::Register(CRoomCamera* camera, int priority, unsigned char canBeActive)
{
    m_PoolSlot = g_GFCameraPool.Allocate(priority, camera, canBeActive);
}

// LAB_00450940. The position first, then the rotation.
Genresult DACOM_API CThornCamera::SetTransform(const Transform* transform12)
{
    StorePoolPosition(m_Frame, m_PoolSlot, &transform12->translation);
    StorePoolOrientation(m_Frame, m_PoolSlot, &transform12->rotation.e[0][0]);
    return GR_OK;
}

// LAB_00450aa0.
Genresult DACOM_API CThornCamera::GetTransform(Transform* outTransform12)
{
    LoadPoolPosition(m_Frame, m_PoolSlot, &outTransform12->translation);
    LoadPoolOrientation(m_Frame, m_PoolSlot, &outTransform12->rotation.e[0][0]);
    return GR_OK;
}

// LAB_00450880.
Genresult DACOM_API CThornCamera::SetPosition(const Vector* position)
{
    StorePoolPosition(m_Frame, m_PoolSlot, position);
    return GR_OK;
}

// LAB_004508e0.
Genresult DACOM_API CThornCamera::SetOrientation(const Matrix* orient9)
{
    StorePoolOrientation(m_Frame, m_PoolSlot, &orient9->e[0][0]);
    return GR_OK;
}

// LAB_004509f0.
Genresult DACOM_API CThornCamera::GetPosition(Vector* outPosition)
{
    LoadPoolPosition(m_Frame, m_PoolSlot, outPosition);
    return GR_OK;
}

// LAB_00450a50.
Genresult DACOM_API CThornCamera::GetOrientation(Matrix* outOrient9)
{
    LoadPoolOrientation(m_Frame, m_PoolSlot, &outOrient9->e[0][0]);
    return GR_OK;
}

// LAB_00450b40. FUN_00556ce0 only when the slot is the active one (DAT_0066d100).
Genresult DACOM_API CThornCamera::SetFov(const float* fov)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *fov;
    slot.halfFovXDeg = value;
    if (m_PoolSlot == g_GFCameraPool.m_ActiveIndex)
        RoomCameraSetHalfFovXValue(slot.camera, &value);
    return GR_OK;
}

// LAB_00450b80 -- slot +0x38, FUN_00556e00.
Genresult DACOM_API CThornCamera::SetNear(const float* nearObject)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *nearObject;
    slot.zNear = value;
    if (m_PoolSlot == g_GFCameraPool.m_ActiveIndex)
        RoomCameraSetZNearValue(slot.camera, &value);
    return GR_OK;
}

// LAB_00450bc0 -- slot +0x3c, FUN_00556f10.
Genresult DACOM_API CThornCamera::SetFar(const float* farObject)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *farObject;
    slot.zFar = value;
    if (m_PoolSlot == g_GFCameraPool.m_ActiveIndex)
        RoomCameraSetZFarValue(slot.camera, &value);
    return GR_OK;
}

// LAB_00450c00 / LAB_00450c20 / LAB_00450c40.
Genresult DACOM_API CThornCamera::GetFov(float* outFov)
{
    *outFov = PoolSlotAt(m_PoolSlot).halfFovXDeg;
    return GR_OK;
}

Genresult DACOM_API CThornCamera::GetNear(float* outNear)
{
    *outNear = PoolSlotAt(m_PoolSlot).zNear;
    return GR_OK;
}

Genresult DACOM_API CThornCamera::GetFar(float* outFar)
{
    *outFar = PoolSlotAt(m_PoolSlot).zFar;
    return GR_OK;
}

// LAB_00450860 -- g_GFCameraPool.Free(+0x6c). +0x6c keeps its value.
void CThornCamera::Stop()
{
    g_GFCameraPool.Free(m_PoolSlot);
}

// FUN_00450870 (ICF-folded with every "-1" getter of the exe).
InstanceIndex CThornCamera::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// Thorn_CameraReference -- every forwarder: no target -> the "Using invalid camera reference"
// FDUMP and -1; otherwise the target's same facet slot.
// ---------------------------------------------------------------------------------------

// FUN_00450c60.
CThornCameraReference::CThornCameraReference(Csys const& scriptFrame, GFScript* inOwner,
                                             ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Target(nullptr)
{
}

// LAB_00450dc0.
Genresult DACOM_API CThornCameraReference::SetTransform(const Transform* transform12)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x226);
    return m_Target->SetTransform(transform12);
}

// LAB_00450ea0.
Genresult DACOM_API CThornCameraReference::GetTransform(Transform* outTransform12)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x24d);
    return m_Target->GetTransform(outTransform12);
}

// LAB_00450d20.
Genresult DACOM_API CThornCameraReference::SetPosition(const Vector* position)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x20c);
    return m_Target->SetPosition(position);
}

// LAB_00450d70.
Genresult DACOM_API CThornCameraReference::SetOrientation(const Matrix* orient9)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x219);
    return m_Target->SetOrientation(orient9);
}

// LAB_00450e00.
Genresult DACOM_API CThornCameraReference::GetPosition(Vector* outPosition)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x233);
    return m_Target->GetPosition(outPosition);
}

// LAB_00450e50.
Genresult DACOM_API CThornCameraReference::GetOrientation(Matrix* outOrient9)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x240);
    return m_Target->GetOrientation(outOrient9);
}

// LAB_00450ee0.
Genresult DACOM_API CThornCameraReference::SetFov(const float* fov)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x25a);
    return m_Target->SetFov(fov);
}

// LAB_00450f30.
Genresult DACOM_API CThornCameraReference::SetNear(const float* nearObject)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x267);
    return m_Target->SetNear(nearObject);
}

// LAB_00450f80.
Genresult DACOM_API CThornCameraReference::SetFar(const float* farObject)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x274);
    return m_Target->SetFar(farObject);
}

// LAB_00450fd0.
Genresult DACOM_API CThornCameraReference::GetFov(float* outFov)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x281);
    return m_Target->GetFov(outFov);
}

// LAB_00451020.
Genresult DACOM_API CThornCameraReference::GetNear(float* outNear)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x28e);
    return m_Target->GetNear(outNear);
}

// LAB_00451070.
Genresult DACOM_API CThornCameraReference::GetFar(float* outFar)
{
    if (m_Target == nullptr)
        return ReportInvalidReference(m_Name, 0x29b);
    return m_Target->GetFar(outFar);
}

// LAB_00450cd0 -- +0x6c = 0 (shared with the light, marker and sound references).
void CThornCameraReference::Stop()
{
    m_Target = nullptr;
}

// LAB_00450ce0.
InstanceIndex CThornCameraReference::GetEngineInstance()
{
    if (m_Target == nullptr)
    {
        ReportInvalidReference(m_Name, 0x1ff);
        return (intptr_t)(-1);
    }
    return m_Target->GetEngineInstance();
}
