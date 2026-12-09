// Thorn_Camera and Thorn_CameraReference: the objects CAMERA and MONITOR entities are bound
// to, driving a slot of the Thorn camera pool. The classes are declared in ThornCamera.h.
//
// The Thorn camera pool (g_GFCameraPool) is defined here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#include "ThornCamera.h"

#include "DACOM/DACOM.h"
#include "GameFlow/RoomCamera.h"

#include <stddef.h>
#include <cstdint>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The slot defaults every writer of the pool uses (static init, Allocate, Free).
    void ResetSlot(GFCameraSlot& slot)
    {
        slot.Camera = nullptr;
        slot.Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(slot.Orient);
        slot.HalfFovXDeg = 35.0f;
        slot.ZNear = 0.25f;
        slot.ZFar = 1000000.0f;
    }
} // namespace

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
        ResetSlot(Slots[index]);
        Priority[index] = -1;
        CanBeActive[index] = 0;
        Occupied[index] = 0;
    }
    ActiveIndex = -1;
}

// Retail: 0x00450580
int GFCameraPool::Allocate(int slotPriority, CRoomCamera* camera, unsigned char slotCanBeActive)
{
    int slot = 0;
    for (slot = 0; slot < 0x100; ++slot)
    {
        if (Occupied[slot] == 0)
            break;
    }
    if (slot == 0x100)
        return -1;

    ResetSlot(Slots[slot]);
    Slots[slot].Camera = camera;
    Priority[slot] = slotPriority;
    CanBeActive[slot] = slotCanBeActive;
    Occupied[slot] = 1;

    // An empty pool compares against -0x100 (signed).
    int activePriority = -0x100;
    if (ActiveIndex != -1)
        activePriority = Priority[ActiveIndex];
    if (slotCanBeActive != 0 && slotPriority > activePriority)
        ActiveIndex = slot;
    return slot;
}

void GFCameraPool::Free(int slot)
{
    // FUN_00450680. No range check, as retail.
    const bool wasActive = slot == ActiveIndex;
    ResetSlot(Slots[slot]);
    Priority[slot] = -1;
    CanBeActive[slot] = 0;
    Occupied[slot] = 0;
    if (!wasActive)
        return;

    int best = -1;
    int bestPriority = -0x100;
    int index = 0;
    for (index = 0; index < 0x100; ++index)
    {
        if (Occupied[index] == 0 || CanBeActive[index] == 0)
            continue;
        if (Priority[index] > bestPriority)
        {
            bestPriority = Priority[index];
            best = index;
        }
    }
    ActiveIndex = best;
    if (best == -1)
        return;

    // FUN_00556cb0 / cc0 / ce0 / e00 / f10.
    GFCameraSlot& next = Slots[best];
    RoomCameraSetPosition(next.Camera, &next.Pos);
    RoomCameraSetOrientation(next.Camera, &next.Orient);
    RoomCameraSetHalfFovX(next.Camera, next.HalfFovXDeg);
    RoomCameraSetZNear(next.Camera, next.ZNear);
    RoomCameraSetZFar(next.Camera, next.ZFar);
}

// Helpers local to this file.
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
        return g_GFCameraPool.Slots[slot];
    }

    // The head of LAB_00450880 / LAB_00450940: to world through the script frame, into the slot,
    // FUN_00556cb0 when this slot is DAT_0066d100.
    void StorePoolPosition(Csys const& frame, int slot, Vector const* local3)
    {
        Vector const world = frame.TransFromFrame(*local3);
        GFCameraSlot& target = PoolSlotAt(slot);
        target.Pos = world;
        if (slot == g_GFCameraPool.ActiveIndex)
            RoomCameraSetPosition(target.Camera, &target.Pos);
    }

    // LAB_004508e0 / the tail of LAB_00450940: the same for the orientation, FUN_00556cc0.
    void StorePoolOrientation(Csys const& frame, int slot, Matrix const* local)
    {
        Matrix const world = frame.TransFromFrame(*local);
        GFCameraSlot& target = PoolSlotAt(slot);
        target.Orient = world;
        if (slot == g_GFCameraPool.ActiveIndex)
            RoomCameraSetOrientation(target.Camera, &target.Orient);
    }

    void LoadPoolPosition(Csys const& frame, int slot, Vector* out3)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Vector const local = frame.TransToFrame(source.Pos);
        *out3 = local;
    }

    void LoadPoolOrientation(Csys const& frame, int slot, Matrix* out)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Matrix const local = frame.TransToFrame(source.Orient);
        *out = local;
    }

    Genresult ReportInvalidReference(char const* name, int line)
    {
        g_Fdump(FDUMP_ERROR, g_InvalidCameraReference, g_ScriptCameraFile, line, name);
        return THORN_REFERENCE_MISSING;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Thorn_Camera
// ---------------------------------------------------------------------------------------

// Retail: 0x004507a0
CThornCamera::CThornCamera(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_PoolSlot(-1)
{
}

// Retail: 0x00450830
void CThornCamera::Register(CRoomCamera* camera, int priority, unsigned char canBeActive)
{
    m_PoolSlot = g_GFCameraPool.Allocate(priority, camera, canBeActive);
}

// The position first, then the rotation.
// Retail: 0x00450940
Genresult DACOM_API CThornCamera::SetTransform(const Transform* transform12)
{
    StorePoolPosition(GetFrame(), m_PoolSlot, &transform12->translation);
    StorePoolOrientation(GetFrame(), m_PoolSlot, &transform12->rotation);
    return GR_OK;
}

// Retail: 0x00450aa0
Genresult DACOM_API CThornCamera::GetTransform(Transform* outTransform12)
{
    LoadPoolPosition(GetFrame(), m_PoolSlot, &outTransform12->translation);
    LoadPoolOrientation(GetFrame(), m_PoolSlot, &outTransform12->rotation);
    return GR_OK;
}

// Retail: 0x00450880
Genresult DACOM_API CThornCamera::SetPosition(const Vector* position)
{
    StorePoolPosition(GetFrame(), m_PoolSlot, position);
    return GR_OK;
}

// Retail: 0x004508e0
Genresult DACOM_API CThornCamera::SetOrientation(const Matrix* orient9)
{
    StorePoolOrientation(GetFrame(), m_PoolSlot, orient9);
    return GR_OK;
}

// Retail: 0x004509f0
Genresult DACOM_API CThornCamera::GetPosition(Vector* outPosition)
{
    LoadPoolPosition(GetFrame(), m_PoolSlot, outPosition);
    return GR_OK;
}

// Retail: 0x00450a50
Genresult DACOM_API CThornCamera::GetOrientation(Matrix* outOrient9)
{
    LoadPoolOrientation(GetFrame(), m_PoolSlot, outOrient9);
    return GR_OK;
}

// LAB_00450b40. FUN_00556ce0 only when the slot is the active one (DAT_0066d100).
Genresult DACOM_API CThornCamera::SetFov(const float* fov)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *fov;
    slot.HalfFovXDeg = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetHalfFovXValue(&value);
    return GR_OK;
}

// LAB_00450b80 -- slot +0x38, FUN_00556e00.
Genresult DACOM_API CThornCamera::SetNear(const float* nearObject)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *nearObject;
    slot.ZNear = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetZNearValue(&value);
    return GR_OK;
}

// LAB_00450bc0 -- slot +0x3c, FUN_00556f10.
Genresult DACOM_API CThornCamera::SetFar(const float* farObject)
{
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *farObject;
    slot.ZFar = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetZFarValue(&value);
    return GR_OK;
}

// LAB_00450c00 / LAB_00450c20 / LAB_00450c40.
Genresult DACOM_API CThornCamera::GetFov(float* outFov)
{
    *outFov = PoolSlotAt(m_PoolSlot).HalfFovXDeg;
    return GR_OK;
}

// Retail: 0x00450c20
Genresult DACOM_API CThornCamera::GetNear(float* outNear)
{
    *outNear = PoolSlotAt(m_PoolSlot).ZNear;
    return GR_OK;
}

// Retail: 0x00450c40
Genresult DACOM_API CThornCamera::GetFar(float* outFar)
{
    *outFar = PoolSlotAt(m_PoolSlot).ZFar;
    return GR_OK;
}

// g_GFCameraPool.Free(+0x6c). +0x6c keeps its value.
// Retail: 0x00450860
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

// Retail: 0x00450c60
CThornCameraReference::CThornCameraReference(Csys const& scriptFrame, GFScript* inOwner,
                                             ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
}

// Retail: 0x00450dc0
Genresult DACOM_API CThornCameraReference::SetTransform(const Transform* transform12)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x226);
    return GetTarget()->SetTransform(transform12);
}

// Retail: 0x00450ea0
Genresult DACOM_API CThornCameraReference::GetTransform(Transform* outTransform12)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x24d);
    return GetTarget()->GetTransform(outTransform12);
}

// Retail: 0x00450d20
Genresult DACOM_API CThornCameraReference::SetPosition(const Vector* position)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x20c);
    return GetTarget()->SetPosition(position);
}

// Retail: 0x00450d70
Genresult DACOM_API CThornCameraReference::SetOrientation(const Matrix* orient9)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x219);
    return GetTarget()->SetOrientation(orient9);
}

// Retail: 0x00450e00
Genresult DACOM_API CThornCameraReference::GetPosition(Vector* outPosition)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x233);
    return GetTarget()->GetPosition(outPosition);
}

// Retail: 0x00450e50
Genresult DACOM_API CThornCameraReference::GetOrientation(Matrix* outOrient9)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x240);
    return GetTarget()->GetOrientation(outOrient9);
}

// Retail: 0x00450ee0
Genresult DACOM_API CThornCameraReference::SetFov(const float* fov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x25a);
    return GetTarget()->SetFov(fov);
}

// Retail: 0x00450f30
Genresult DACOM_API CThornCameraReference::SetNear(const float* nearObject)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x267);
    return GetTarget()->SetNear(nearObject);
}

// Retail: 0x00450f80
Genresult DACOM_API CThornCameraReference::SetFar(const float* farObject)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x274);
    return GetTarget()->SetFar(farObject);
}

// Retail: 0x00450fd0
Genresult DACOM_API CThornCameraReference::GetFov(float* outFov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x281);
    return GetTarget()->GetFov(outFov);
}

// Retail: 0x00451020
Genresult DACOM_API CThornCameraReference::GetNear(float* outNear)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x28e);
    return GetTarget()->GetNear(outNear);
}

// Retail: 0x00451070
Genresult DACOM_API CThornCameraReference::GetFar(float* outFar)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x29b);
    return GetTarget()->GetFar(outFar);
}

// Retail: 0x00450ce0
InstanceIndex CThornCameraReference::GetEngineInstance()
{
    if (GetTarget() == nullptr)
    {
        ReportInvalidReference(GetName(), 0x1ff);
        return (intptr_t)(-1);
    }
    return GetTarget()->GetEngineInstance();
}
