// The effect base class: reference counting, attach to a watched object, freeze to world, world
// transform, camera test, and the effect pool allocator.
//
// The class is declared in EffectBase.h.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectBase.h"

#include "BeamEffect.h"
#include "Space/Objects/GameObj.h"           // CClientGameobj (SetOwner)
#include "Common/Heap.h"
#include "EffectTypes.h"      // EffectTypeInfoByIndex (FUN_004fd560)
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h"   // g_EffectMathEngine (DAT_00674f50)
#include "Common/Graphics/FLFXMesh.h"            // g_FLFXMeshFactory (DAT_00674cdc)
#include "Space/Cameras/SpaceCamera.h"          // AsCamera (FUN_004f7b50)
#include "Common/Graphics/VisEffectArch.h"       // EffectArch::m_EffectType
#include "Common/Graphics/ShapeDB.h"        // g_EffectShapeDB (DAT_00674f24)

#include "DALib/DALib.h"
#include "Common/IObjInspectImpl.h"          // IObjRW (the Watchable at +8)
#include "Alchemy/Alchemy.h"               // IFxMeshFactory (Release)
#include "Common/Object.h"        // CObject::get_velocity (vt+0x54)
#include "Common/Csys.h"           // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

// Variables local to this file.
namespace
{
    // DAT_00674ccc — the Common.dll Heap pool for 0x84-byte effects, {m_ElementSize 0x84,
    // FreeList 0, m_MaxFreeCount -1, m_CurrentFreeCount 0}, stored by the static initializer
    // LAB_004f6fc0 (Heap ctor inlined there). FUN_004f79a0 / FUN_004f79c0 allocate and free
    // through it, FUN_004f7140 / FUN_004f8030 shrink and free into it.
    Heap g_EffectHeap(0x84, -1);

    // DAT_00674cbc — a second {0x84, 0, -1, 0} Heap set up by the static initializer
    // LAB_004f6ff0. Nothing in the exe allocates from it; kept because FUN_004f7140 shrinks it.
    Heap g_EffectHeapSecond(0x84, -1);
} // namespace

void EffectSystemShutdown()
{
    // FUN_004f7140 (called from the client teardown).
    // Every effect in every bucket is killed and released (the FUN_004f73c0 loop).
    EffectTypeListKillAll();

    // DAT_00674cdc, the FLFxMeshFactory FUN_004f70d0 creates.
    if (g_FLFXMeshFactory != nullptr)
    {
        g_FLFXMeshFactory->Release();
        g_FLFXMeshFactory = nullptr;
    }

    g_EffectShapeDB.Clear();

    g_EffectHeap.Shrink();
    g_EffectHeapSecond.Shrink();
}

void* EffectAlloc(unsigned size)
{
    // FUN_004f79a0: size 0x84 from the pool DAT_00674ccc, anything else malloc.
    if (size != 0x84)
        return malloc(size);
    return g_EffectHeap.Malloc();
}

void EffectFree(void* ptr, unsigned size)
{
    // FUN_004f79c0.
    if (size != 0x84)
    {
        free(ptr);
        return;
    }
    g_EffectHeap.Free(ptr);
}

void CEffectBase::operator delete(void* memory, size_t size)
{
    EffectFree(memory, (unsigned)size);
}

CEffectBase::CEffectBase(unsigned typeID)
{
    // FUN_004f79f0 — every dword through +0x68.
    std::memset((unsigned char*)this + sizeof(void*), 0, sizeof(CEffectBase) - sizeof(void*));
    m_Priority = 1.0f;
    // Identity rotation.
    m_LocalXform.rotation.e[0][0] = 1.0f;
    m_LocalXform.rotation.e[1][1] = 1.0f;
    m_LocalXform.rotation.e[2][2] = 1.0f;
    m_EngineIndex = -1;
    m_RefCount = 1;
    m_EffectTypeID = typeID;
    m_LinkPrev = nullptr;
    m_LinkNext = nullptr;
    m_LinkSelf = nullptr;
}

void CEffectBase::AddRef()
{
    // FUN_004f7a80.
    m_RefCount = m_RefCount + 1;
}

int CEffectBase::Release()
{
    // FUN_004f7a90: a signed count below 1 runs the scalar deleting dtor (slot +0x20).
    int const next = (int)m_RefCount - 1;
    m_RefCount = (unsigned)next;
    if (next < 1)
    {
        delete this;
    }
    return next;
}

unsigned char CEffectBase::Start(EffectArch* arch)
{
    // LAB_004f7ab0.
    if (arch == nullptr)
        return 1;

    // A signed test on the type id.
    if ((int)m_EffectTypeID <= 0)
        m_EffectTypeID = (unsigned)arch->m_EffectType;
    // Retail's own null test.
    EffectTypeInfo const* const info =
        EffectTypeInfoByIndex((int)m_EffectTypeID);
    if (info != nullptr)
        m_Priority = info->priority;
    return 1;
}

CEffectBase::~CEffectBase()
{
    // FUN_004f8dd0: only a non-empty watcher is reset.
    if (m_Watcher.Target() != nullptr)
        m_Watcher.Set(nullptr);
}

void CEffectBase::SetIntensity(float /*Intensity*/)
{
    // Slot +0x0c: empty.
}

void CEffectBase::Attach(void* watchableOwner, int engineIndex, Transform const* localXform)
{
    // FUN_004f7d20. No null test on the transform.
    CWatchable const* watchablePtr = nullptr;
    if (watchableOwner != nullptr)
        watchablePtr =
            reinterpret_cast<CWatchable const*>(static_cast<unsigned char*>(watchableOwner) + 8);
    if (watchablePtr != m_Watcher.Target())
        m_Watcher.Set(watchablePtr);
    this->m_EngineIndex = engineIndex;
    this->m_LocalXform = *localXform;
    std::memset(&m_FrozenVelocity, 0, sizeof(m_FrozenVelocity));
}

IObjRW* CEffectBase::WatchedObject() const
{
    // Both an empty watcher and one holding exactly 8 read as "no object".
    unsigned char const* const held =
        reinterpret_cast<unsigned char const*>(m_Watcher.Target());
    if (held == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(const_cast<unsigned char*>(held - 8));
}

// Helpers local to this file.
namespace
{
    // DAT_00674f50, lazily filled at every use site.
    CI3DMathEngine* EffectMathEngine()
    {
        if (g_EffectMathEngine == nullptr)
            g_EffectMathEngine = Acquire3DMathEngine();
        return g_EffectMathEngine;
    }
} // namespace

// The body FUN_004f7db0 runs once it knows the index is set and the watcher holds an
// object; FUN_004f7bd0 and LAB_004f84d0 carry the same instructions inlined.
void CEffectBase::BakeInstance()
{
    const InstanceIndex instance = m_EngineIndex;

    // The instance's CObject velocity.
    Vector* const velocity = &m_FrozenVelocity;
    CObject* const object = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
    if (object != nullptr)
    {
        Vector const v = object->GetVelocity();
        *velocity = v;
    }
    else
    {
        velocity->z = 0.0f;   // retail's store order: z, y, x
        velocity->y = 0.0f;
        velocity->x = 0.0f;
    }

    // The watcher and the index are tested again (the object may have been the one the
    // velocity call just touched); only then is the instance transform multiplied in.
    Transform product;
    Transform const* source = &m_LocalXform;
    if (WatchedObject() != nullptr && m_EngineIndex != -1)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                m_EngineIndex);
        EffectMathEngine()->MulTransform(product, *instanceXform, m_LocalXform);
        source = &product;
    }

    // Two 0xc-dword copies through a stack temporary: source -> temp -> +0x10.
    Transform const temp = *source;
    m_LocalXform = temp;
    m_EngineIndex = -1;
}

// FUN_004f7d80.
void CEffectBase::SetOwner(CClientGameobj* owner)
{
    CWatchable const* const target =
        (owner != nullptr) ? static_cast<CWatchable const*>(static_cast<IObjRW*>(owner))
                           : nullptr;
    m_Watcher.Set(target);
}

void CEffectBase::FreezeToWorld()
{
    // FUN_004f7db0.
    if (m_EngineIndex == -1)
        return;

    if (WatchedObject() == nullptr)
    {
        // FUN_004f7af0 inlined.
        LinkToTypeList();
        // Retail (0x004f7e17) calls itself here with the index still set and the watcher still
        // empty, and recurses until the stack runs out. The port goes straight on to what
        // follows that call: the effect is marked dead.
        m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
        return;
    }

    BakeInstance();
}

void CEffectBase::Kill()
{
    // FUN_004f7bd0.
    LinkToTypeList();      // inlined in retail

    if (m_EngineIndex != -1)
    {
        if (WatchedObject() == nullptr)
        {
            // Retail (0x004f7c37) calls itself here with nothing changed and recurses until the
            // stack runs out. The port goes straight on to what follows that call.
            m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
            return;
        }
        BakeInstance();
    }

    m_EffectFlags = (unsigned char)(m_EffectFlags | EFFECT_FLAG_DEACTIVATED);
}

void CEffectBase::GetWorldTransform(Transform* out) const
{
    // FUN_004f7ef0.
    if (WatchedObject() != nullptr && m_EngineIndex != -1)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                m_EngineIndex);
        Transform product;
        EffectMathEngine()->MulTransform(product, *instanceXform, m_LocalXform);
        *out = product;
        return;
    }
    *out = m_LocalXform;
}

unsigned char CEffectBase::InCameraView(CSpaceCamera* cam)
{
    // FUN_004f7b50. The effect's own slot +8 gives the world position and radius.
    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    ICamera* const camIface = AsCamera(cam);
    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector viewPos;
    EffectMathEngine()->TransformXform(viewPos, *viewXform, worldPos);

    // The camera's sphere classification (slot +0x3c); 3 and up is visible.
    Vector centre = viewPos;
    int const classValue = camIface->ClassifySphere(&centre, radius);
    return (unsigned char)(classValue >= SPHERE_STRADDLING ? 1 : 0);
}
