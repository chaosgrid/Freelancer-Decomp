// CObject: the base of every game object.
//
// Owns the per-class object heaps and the allocation, lookup and enumeration of objects
// (Alloc, Find, FindFirst / FindNext, Count, ReleaseAll). Also the engine-instance and physics
// accessors (radius, velocity, mass, impulses, controllers) and the CmnCobject helpers shared
// with the other object files.
//
// Retail: Common.dll, Common\CObject.cpp.

#include "Common/Object.h"
#include "Common/Asteroid.h"
#include "Common/Heap.h"        // Heap (CObject::operator new/delete pools)
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "ObjectInternal.h" // CmnCobject helpers defined below
#include "X86Math/X86Math.h"

#include "Common/IObjDB.h"   // IObjDB::GetZoneDB
#include "Common/PhySys.h"
#include "Common/PhyCollisionStateManager.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h" // Universe::ISystem (CmnCobject::GetObjectDBSystemID)
#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <cstdint>
#include <list>
#include <new>
#include <stdlib.h>

// Types and helpers local to this file.
namespace
{
    const char g_CObjectSource[] = "E:\\FL\\Scratch\\Source\\Common\\CObject.cpp";

    // Per-class instance lists (FUN_062ae690 / FUN_062af9b0).
    // Not the Vibe map DAT_064018c8 (CleanUpDatabases / FreeDynamic).
    enum ClassList
    {
        LIST_OBJECT = 0,
        LIST_MINE,
        LIST_COUNTER_MEASURE,
        LIST_BEAM,
        LIST_GUIDED,
        LIST_SOLAR,
        LIST_ASTEROID,
        LIST_SHIP,
        LIST_LOOT,
        LIST_EQUIPMENT,
        LIST_DYNAMIC_ASTEROID,
        LIST_COUNT
    };

    std::list<CObject*> g_ClassLists[LIST_COUNT];
    std::list<CObject*>* g_FindList = nullptr;
    std::list<CObject*>::iterator g_FindNextIt;
    bool g_FindActive = false;

    // The class -> list switch inlined at the head of Count / Find / FindFirst: exactly the
    // eleven concrete classes own a list; any other value (0, CLASS_SIMPLE, CLASS_EQ_OBJ, ...) has
    // none.
    std::list<CObject*>* ListForClass(CObject::Class objectClass)
    {
        switch (objectClass)
        {
        case CObject::CLASS_OBJECT:          return &g_ClassLists[LIST_OBJECT];          // 063fc32c
        case CObject::CLASS_MINE:            return &g_ClassLists[LIST_MINE];            // 063fc374
        case CObject::CLASS_COUNTER_MEASURE:  return &g_ClassLists[LIST_COUNTER_MEASURE];  // 063fc368
        case CObject::CLASS_BEAM:            return &g_ClassLists[LIST_BEAM];            // 063fc398
        case CObject::CLASS_GUIDED:          return &g_ClassLists[LIST_GUIDED];          // 063fc38c
        case CObject::CLASS_SOLAR:           return &g_ClassLists[LIST_SOLAR];           // 063fc35c
        case CObject::CLASS_SHIP:            return &g_ClassLists[LIST_SHIP];            // 063fc3a4
        case CObject::CLASS_LOOT:            return &g_ClassLists[LIST_LOOT];            // 063fc380
        case CObject::CLASS_ASTEROID:        return &g_ClassLists[LIST_ASTEROID];        // 063fc350
        case CObject::CLASS_EQUIPMENT_OBJ:    return &g_ClassLists[LIST_EQUIPMENT];       // 063fc338
        case CObject::CLASS_DYNAMIC_ASTEROID: return &g_ClassLists[LIST_DYNAMIC_ASTEROID]; // 063fc344
        default:                            return nullptr;
        }
    }

    bool ClassHasSimpleID(CObject::Class objectClass)
    {
        return objectClass != CObject::CLASS_OBJECT
            && objectClass != CObject::CLASS_EQUIPMENT_OBJ
            && objectClass != CObject::CLASS_DYNAMIC_ASTEROID;
    }

    void RemoveFromClassList(CObject* object)
    {
        if (object == nullptr)
            return;
        std::list<CObject*>* list = ListForClass(object->m_ObjectClass);
        if (list == nullptr)
            return;
        std::list<CObject*>::iterator it = list->begin();
        for (; it != list->end(); ++it)
        {
            if (*it != object)
                continue;

            if (g_FindActive && g_FindList == list && g_FindNextIt == it)
                ++g_FindNextIt;
            list->erase(it);
            return;
        }
    }
} // namespace

// Helpers shared by several CObject-family TUs; declared in ObjectInternal.h.
namespace CmnCobject
{

    // Rotates a world-space vector into object space: Orientation transposed into a local,
    // then the cached 3DMathEngine's TransformMatrix (slot +0x2c). Inlined in the
    // init_physics of CGuided, CMine, CCounterMeasure, CLoot and CShip before
    // PhySys::AddToAngularVelocityOS, which takes an object-space delta.
    Vector RotateWorldToObjectSpace(Matrix const& orient, Vector const& world)
    {
        Matrix transposed;
        transposed.e[0][0] = orient.e[0][0];
        transposed.e[0][1] = orient.e[1][0];
        transposed.e[0][2] = orient.e[2][0];
        transposed.e[1][0] = orient.e[0][1];
        transposed.e[1][1] = orient.e[1][1];
        transposed.e[1][2] = orient.e[2][1];
        transposed.e[2][0] = orient.e[0][2];
        transposed.e[2][1] = orient.e[1][2];
        transposed.e[2][2] = orient.e[2][2];
        Vector out;
        Acquire3DMathEngine()->TransformMatrix(out, transposed, world);
        return out;
    }

    // The system id: IObjDB slot 2 (GetZoneDB) then ISystem slot 0 (SYSTEM 062969c0, +0x4c),
    // both __thiscall with no arguments. Inlined in the init_physics of CGuided, CMine,
    // CCounterMeasure, CLoot, CShip and CSolar; none tests the database or the system for null.
    unsigned GetObjectDBSystemID(IObjDB* db)
    {
        Universe::ISystem const* const system = db->GetZoneDB();
        return system->GetID();
    }

    void CopyMatrix9(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[row][col];
        }
    }
} // namespace CmnCobject

void DACOM_API CObject::DestroyInstance(long inst)
{
    // FUN_062af610 (stdcall). The deleting dtor is vtable +0x38.
    (void)inst;
    m_EngineInstanceID = -1;
    if (m_RefCount == 1)
    {
        m_RefCount = 0;
        delete this;
    }
}

CObject::CObject(Class objectClass)
    : CEngineObject()
{
    // FUN_062af2e0. The node-pool refcount (DAT_063fc438) around the containers is VC6
    // allocator internals.
    this->m_ObjectClass = objectClass;
    m_PhysicsSystemID = 0;
    m_BodyPtr = nullptr;
    m_PhyPart = nullptr;
    m_SurfaceManager = nullptr;
    m_GolemController = nullptr;
    m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    m_CollisionStateMgr = nullptr;
    m_Archetype = nullptr;
    m_RefCount = 0;
}

// Retail's CObject copy constructor is at 0627ce00 (CEqObj's copy constructor 062872c0 calls
// it); CSimple::CSimple(CSimple const&) (FUN_062811b0) has the same copies inlined, in this
// order.
CObject::CObject(CObject const& other)
    : CEngineObject(other)
    , m_ObjectClass(other.m_ObjectClass)
    , m_PhysicsSystemID(other.m_PhysicsSystemID)
    , m_BodyPtr(other.m_BodyPtr)
    , m_PhyPart(other.m_PhyPart)
    , m_SurfaceManager(other.m_SurfaceManager)
    , m_GolemController(other.m_GolemController)
    , m_PartMap(other.m_PartMap)
    , m_PhysicsControlMode(other.m_PhysicsControlMode)
    , m_Phantoms(other.m_Phantoms)
    , m_CollisionStateMgr(other.m_CollisionStateMgr)
    , m_Archetype(other.m_Archetype)
    , m_Advisors(other.m_Advisors)
    , m_RefCount(other.m_RefCount)
{
    // The containers are deep-copied; the archetype is not AddRef'd and RefCount (+0x98) is the
    // source's live count.
}

CObject::~CObject()
{
    // FUN_062af440
    RemoveFromClassList(this);
    // The field is not reset.
    if (m_EngineInstanceID != -1)
        DALib::g_Engine->DestroyInstance(m_EngineInstanceID);
    // CBase::notify_of_destruction is the ICF body at 062ed730.
    for (std::list<CBase*>::iterator it = m_Advisors.begin(); it != m_Advisors.end(); ++it)
        (*it)->NotifyOfDestruction(this);
    // DetachPhantom unlinks the node itself.
    while (!m_Phantoms.empty())
        PhySys::DetachPhantom(m_Phantoms.front());
    PhySys::DeactivatePhysics(this);
    if (m_Archetype != nullptr)
    {
        m_Archetype->Release();
        m_Archetype = nullptr;
    }
}

// Variables local to this file.
namespace
{
    // The six per-size pools behind CObject::operator new/delete, built by static initialisers
    // (062adaa0..062adb92) as Heap(Size, -1) at .data 0x063fc400 (0x9c), 0x063fc3f0 (0x120),
    // 0x063fc3e0 (0x104), 0x063fc3d0 (0xf0), 0x063fc3c0 (0x1ec), 0x063fc3b0 (retail 0x2dc).
    // g_ObjectHeapShip pools blocks of sizeof(CShip), 0x2cc here; the other sizes are the same
    // in the port.
    Heap g_ObjectHeap9c(sizeof(CObject), -1);
    Heap g_ObjectHeap120(sizeof(CBeam), -1);
    Heap g_ObjectHeap104(sizeof(CGuided), -1);
    Heap g_ObjectHeapF0(sizeof(CProjectile), -1);
    Heap g_ObjectHeap1ec(sizeof(CSolar), -1);
    Heap g_ObjectHeapShip(sizeof(CShip), -1);
} // namespace

void* CObject::operator new(unsigned int size) noexcept
{
    // FUN_062adbc0. Any other size goes to the CRT malloc.
    switch (size)
    {
    case sizeof(CObject):
        return g_ObjectHeap9c.Malloc();
    case sizeof(CProjectile):
        return g_ObjectHeapF0.Malloc();
    case sizeof(CGuided):
        return g_ObjectHeap104.Malloc();
    case sizeof(CBeam):
        return g_ObjectHeap120.Malloc();
    case sizeof(CSolar):
        return g_ObjectHeap1ec.Malloc();
    case sizeof(CShip):
        return g_ObjectHeapShip.Malloc();
    default:
        return malloc(size);
    }
}

void CObject::operator delete(void* ptr, unsigned int size)
{
    // FUN_062adc40
    switch (size)
    {
    case sizeof(CObject):
        g_ObjectHeap9c.Free(ptr);
        return;
    case sizeof(CProjectile):
        g_ObjectHeapF0.Free(ptr);
        return;
    case sizeof(CGuided):
        g_ObjectHeap104.Free(ptr);
        return;
    case sizeof(CBeam):
        g_ObjectHeap120.Free(ptr);
        return;
    case sizeof(CSolar):
        g_ObjectHeap1ec.Free(ptr);
        return;
    case sizeof(CShip):
        g_ObjectHeapShip.Free(ptr);
        return;
    default:
        free(ptr);
        return;
    }
}

CObject* __cdecl CObject::Alloc(Class objectClass)
{
    // FUN_062aee50. `new X()` resolves to CObject::operator new(sizeof(X)), the same pool retail
    // uses. AddRef has no null test, so a failed allocation crashes, as in retail. The class
    // lists are appended through FUN_062af9b0 / FUN_062af7d0. Any other class returns 0.
    CObject* result = nullptr;
    switch (objectClass)
    {
    case CLASS_OBJECT:                                   // Heap 063fc400 (0x9c), list 063fc32c
        result = new CObject(CLASS_OBJECT);
        result->AddRef();
        g_ClassLists[LIST_OBJECT].push_back(result);
        break;
    case CLASS_BEAM:                                     // Heap 063fc3f0 (0x120), list 063fc398
        result = new CBeam(CLASS_BEAM);
        result->AddRef();
        g_ClassLists[LIST_BEAM].push_back(result);
        break;
    case CLASS_GUIDED:                                   // Heap 063fc3e0 (0x104), list 063fc38c
        result = new CGuided(CLASS_GUIDED);
        result->AddRef();
        g_ClassLists[LIST_GUIDED].push_back(result);
        break;
    case CLASS_MINE:                                     // Heap 063fc3d0 (0xf0), list 063fc374
        result = new CMine(CLASS_MINE);
        result->AddRef();
        g_ClassLists[LIST_MINE].push_back(result);
        break;
    case CLASS_COUNTER_MEASURE:                           // Heap 063fc3d0 (0xf0), list 063fc368
        result = new CCounterMeasure(CLASS_COUNTER_MEASURE);
        result->AddRef();
        g_ClassLists[LIST_COUNTER_MEASURE].push_back(result);
        break;
    case CLASS_SOLAR:                                    // Heap 063fc3c0 (0x1ec), list 063fc35c
        result = new CSolar(CLASS_SOLAR);
        result->AddRef();
        g_ClassLists[LIST_SOLAR].push_back(result);
        break;
    case CLASS_SHIP:                                     // Heap 063fc3b0 (retail 0x2dc), list 063fc3a4
        result = new CShip();
        result->AddRef();
        g_ClassLists[LIST_SHIP].push_back(result);
        break;
    case CLASS_LOOT:                                     // operator new(0x104), list 063fc380
        result = new CLoot(CLASS_LOOT);
        result->AddRef();
        g_ClassLists[LIST_LOOT].push_back(result);
        break;
    case CLASS_ASTEROID:                                 // operator new(0xfc), list 063fc350
        result = new CAsteroid();
        result->AddRef();
        g_ClassLists[LIST_ASTEROID].push_back(result);
        break;
    case CLASS_EQUIPMENT_OBJ:                             // operator new(0x9c), list 063fc338
        result = new CEquipmentObj(CLASS_EQUIPMENT_OBJ);
        result->AddRef();
        g_ClassLists[LIST_EQUIPMENT].push_back(result);
        break;
    case CLASS_DYNAMIC_ASTEROID:                          // operator new(0x9c), list 063fc344
        result = new CDynamicAsteroid();
        result->AddRef();
        g_ClassLists[LIST_DYNAMIC_ASTEROID].push_back(result);
        break;
    default:
        break;
    }
    return result;
}

int __cdecl CObject::Count(Class objectClass)
{
    // FUN_062ae7e0. -1 for a class without a list.
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return -1;
    return (int)list->size();
}

CObject* __cdecl CObject::Find(long engineInstanceID, Class objectClass)
{
    // FUN_062ae960. The match is AddRef'd.
    if (engineInstanceID == -1)
        return nullptr;
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (std::list<CObject*>::iterator it = list->begin(); it != list->end(); ++it)
    {
        CObject* const obj = *it;
        if (obj->m_EngineInstanceID == engineInstanceID)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

CObject* __cdecl CObject::Find(unsigned const& id, Class objectClass)
{
    // FUN_062aeb00. Matches CSimple::Id (+0xb0). Deviation: retail reads +0xb0 even in the
    // CLASS_OBJECT / EquipmentObj / DynamicAsteroid lists, past the end of their 0x9c-byte
    // objects; the port skips those entries.
    std::list<CObject*>* list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (std::list<CObject*>::iterator it = list->begin(); it != list->end(); ++it)
    {
        CObject* const obj = *it;
        if (!ClassHasSimpleID(obj->m_ObjectClass))
            continue;
        CSimple* const simple = static_cast<CSimple*>(obj);
        if (simple->m_ID == id)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

CObject* __cdecl CObject::FindFirst(Class objectClass)
{
    // FUN_062aec90. The list is remembered in DAT_063fc430 and the cursor in DAT_063fc328.
    // g_FindActive mirrors "list non-null" for RemoveFromClassList.
    g_FindList = ListForClass(objectClass);
    if (g_FindList == nullptr)
    {
        g_FindActive = false;
        return nullptr;
    }
    g_FindNextIt = g_FindList->begin();
    g_FindActive = true;
    if (g_FindNextIt == g_FindList->end())
        return nullptr;
    CObject* obj = *g_FindNextIt;
    ++g_FindNextIt;
    return obj;
}

CObject* __cdecl CObject::FindNext()
{
    // FUN_062aee20
    if (!g_FindActive || g_FindList == nullptr)
        return nullptr;
    if (g_FindNextIt == g_FindList->end())
        return nullptr;
    CObject* obj = *g_FindNextIt;
    ++g_FindNextIt;
    return obj;
}

void __cdecl CObject::ReleaseAll()
{
    // FUN_062af260. Despite the name, no live object is released: retail frees its cached STL
    // list nodes (DAT_063fc420/DAT_063fc42c, no counterpart with std::list) and shrinks the six
    // size pools, in this order.
    g_ObjectHeap9c.Shrink();
    g_ObjectHeap120.Shrink();
    g_ObjectHeap104.Shrink();
    g_ObjectHeap1ec.Shrink();
    g_ObjectHeapShip.Shrink();
    g_ObjectHeapF0.Shrink();
}

void CObject::Open(Archetype::CRootArchetype* arch)
{
    // FUN_062af400. No null test.
    arch->Load();
    m_Archetype = arch;
}

int CObject::Update(float dt, unsigned flags)
{
    // FUN_062af420. m_CollisionStateMgr is +0x84.
    (void)flags;
    if (m_BodyPtr != nullptr)
    {
        PhySys::CPhyCollisionStateManager* mgr = m_CollisionStateMgr;
        if (mgr != nullptr)
            mgr->Update(dt);
    }
    return 0;
}

float CObject::GetPhysicalRadiusR(Vector& outCenter) const
{
    // FUN_062ad980
    if (m_BodyPtr != nullptr)
        return PhySys::GetRadiusR(this, false, outCenter);

    // Otherwise the engine extent (IEngine +0x88), centre transformed to world by the math
    // singleton (DAT_063fc41c) slot +0x28. No null tests.
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, 0, &radius, &outCenter);
    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector world;
    // this+0x08: Orientation followed by m_WorldPosition, one Transform.
    math->TransformXform(world, GetTransform(), outCenter);
    outCenter = world;
    return radius;
}

float CObject::HierarchyRadius() const
{
    // FUN_0627cdd0. vtable slot +0x64.
    Vector discard;
    return GetPhysicalRadiusR(discard);
}

// Helpers local to this file.
namespace
{
    // FUN_062ad6f0 (__cdecl). A child whose user data is Parent is descended with the same
    // Parent; any other user data is inserted into Set and descended from its own engine
    // instance. No null test on the user data.
    void CollectHierarchyObjects(CObject* parent, long inst, CheapSet<CObject*, std::less<CObject*>>& set)
    {
        // IEngine passes instance handles as pointer-sized values.
        const InstanceIndex instHandle = inst;
        long child = DALib::g_Engine->GetRelatedInstance(instHandle, 1, (intptr_t)-1);
        while (child != -1)
        {
            CObject* const obj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(child));
            if (obj == parent)
            {
                CollectHierarchyObjects(parent, child, set);
            }
            else
            {
                set.Insert(obj);
                CollectHierarchyObjects(obj, obj->m_EngineInstanceID, set);
            }
            child = DALib::g_Engine->GetRelatedInstance(instHandle, 1, child);
        }
    }
} // namespace

void CObject::GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out)
{
    // FUN_062ad7c0, with FUN_062ad6f0's walk inlined. Every member whose collision state is on
    // adds its phantom intruders' roots.
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.m_Items.begin(); it != hierarchy.m_Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (PhySys::GetCollisionState(obj))
            obj->m_CollisionStateMgr->GetIntrudingCobjs(true, out);
    }
}

float CObject::HierarchyRadius(Vector& outCenter) const
{
    // FUN_0627cdf0. vtable slot +0x64.
    return GetPhysicalRadiusR(outCenter);
}

Vector CObject::GetVelocity() const
{
    // FUN_0627d120
    if (m_BodyPtr != nullptr)
    {
        return PhySys::GetVelocity(this);
    }
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    return out;
}

float CObject::GetMass() const
{
    // FUN_062ada60. No null test on the archetype.
    if (m_BodyPtr != nullptr)
        return PhySys::GetMass(this);
    return m_Archetype->m_Mass;
}

Vector CObject::GetAngularVelocity() const
{
    // FUN_0627d150. The object-space angular velocity rotated to world (3DMathEngine slot +0x2c).
    if (m_BodyPtr != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        Vector world;
        Acquire3DMathEngine()->TransformMatrix(world, m_Orientation, objSpace);
        return world;
    }
    return Vector{0.0f, 0.0f, 0.0f};
}

void CObject::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    // FUN_062ada80
    PhySys::BeamR(this, pos, orient, attach);
}

void CObject::DisableControllers()
{
    // FUN_062a8920, a bare RET shared with enable_controllers. vtable +0x5c.
}

void CObject::EnableControllers()
{
    // FUN_062a8920 (shared). vtable +0x60.
}

void CObject::UnmakePhysical()
{
    // FUN_062ad520
    DisableControllers();
    PhySys::UnMakePhysicalR(this);
}

void CObject::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    // FUN_062ad4f0
    PhySys::ReMakePhysicalR(this, parms, radius);
    EnableControllers();
}

long CObject::PartToInst(unsigned partID) const
{
    // FUN_0627d1e0. Without a m_SurfaceManager (+0x5c) the object's own instance.
    if (m_SurfaceManager == nullptr)
        return m_EngineInstanceID;
    for (std::vector<PartMapEntry>::const_iterator it = m_PartMap.begin(); it != m_PartMap.end(); ++it)
    {
        if (it->partID == partID)
            return it->engineInstanceID;
    }
    return -1;
}

Vector CObject::GetMomentOfInertia() const
{
    // FUN_0627d0b0
    if (m_BodyPtr != nullptr)
    {
        return PhySys::GetMomentOfInertia(this);
    }
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    return out;
}

void CObject::AddImpulse(Vector const& impulse)
{
    // FUN_0627d0e0
    if (m_BodyPtr != nullptr)
    {
        PhySys::LinearImpulse(this, impulse, 1.0f);
    }
}

void CObject::AddImpulse(Vector const& impulse, Vector const& point)
{
    // FUN_0627d100
    if (m_BodyPtr != nullptr)
    {
        PhySys::AddImpulseAtPoint(this, impulse, point);
    }
}

unsigned CObject::InstToPart(long engineInst) const
{
    // FUN_0627d220. No m_SurfaceManager test, unlike part_to_inst.
    for (std::vector<PartMapEntry>::const_iterator it = m_PartMap.begin(); it != m_PartMap.end(); ++it)
    {
        if (it->engineInstanceID == engineInst)
            return it->partID;
    }
    return 0;
}

bool CObject::IsShieldPart(unsigned partID) const
{
    // FUN_0627d250
    for (std::vector<PartMapEntry>::const_iterator it = m_PartMap.begin(); it != m_PartMap.end(); ++it)
    {
        if (it->partID == partID)
            return it->shieldPart != 0;
    }
    return false;
}

bool CObject::FlagPartAsShield(unsigned partID)
{
    // FUN_062ad4c0
    for (std::vector<PartMapEntry>::iterator it = m_PartMap.begin(); it != m_PartMap.end(); ++it)
    {
        if (it->partID == partID)
        {
            it->shieldPart = 1;
            return true;
        }
    }
    return false;
}

bool CObject::GetSurfaceExtents(Vector& outMin, Vector& outMax) const
{
    // FUN_062ad470. m_PhyPart +0x58, its extents at +0x08 / +0x14.
    if (m_PhyPart == nullptr)
        return false;
    outMin = m_PhyPart->m_ExtentsMin;
    outMax = m_PhyPart->m_ExtentsMax;
    return true;
}

Archetype::CRootArchetype* CObject::GetArchetype() const
{
    return m_Archetype;
}

unsigned CObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

unsigned CObject::Release()
{
    unsigned next = m_RefCount - 1;
    m_RefCount = next;
    if (next == 0)
        delete this;
    return next;
}

void CObject::Advise(CBase* advisor, bool on)
{
    // FUN_062af660. Duplicates are allowed; removal erases every copy.
    if (on)
    {
        m_Advisors.push_back(advisor);
        return;
    }
    m_Advisors.remove(advisor);
}

void CObject::EnableCollisionsR(bool enable)
{
    // FUN_062ad540, with FUN_062ad6f0's walk inlined. No null tests.
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.m_Items.begin(); it != hierarchy.m_Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (obj->m_BodyPtr != nullptr)
            PhySys::SetCollisionState(obj, enable);
    }
}

COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj)
{
    // FUN_062d4ba0. Creates the manager on demand for a CEqObj.
    if (obj == nullptr)
        return nullptr;
    CEqObj* const eqObj = static_cast<CEqObj*>(const_cast<CObject*>(obj->Cobject()));
    if (eqObj == nullptr || !IsObjectClass(eqObj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    IBehaviorManager* const manager = eqObj->GetBehaviorInterface();
    if (manager != nullptr)
        return manager;
    return eqObj->CreateBehaviorInterface(obj, 0);
}

// CObject update-flag constants, exported from .rdata 0x0639e524..0x0639e53c. UPDATE_DUMB is
// NO_DYNAMICS|NO_SCANNER|NO_BEHAVIOR|NO_ACTIONS|NO_COUNTERMEASURE_AI.
unsigned int const CObject::UPDATE_DEFAULT = 0x00;
unsigned int const CObject::NO_DYNAMICS = 0x01;
unsigned int const CObject::NO_SCANNER = 0x04;
unsigned int const CObject::NO_BEHAVIOR = 0x08;
unsigned int const CObject::NO_ACTIONS = 0x10;
unsigned int const CObject::NO_COUNTERMEASURE_AI = 0x20;
unsigned int const CObject::UPDATE_DUMB = 0x3D;

Vector CObject::GetCenterOfMass() const
{
    // FUN_062ada20. Without a body, m_WorldPosition as is (no transform, unlike
    // get_physical_radius_r's fallback).
    if (m_BodyPtr != nullptr)
        return PhySys::GetCenterOfMass(this);
    return m_WorldPosition;
}

// FUN_062a8920 (?ToggleIceCap@@YAX_N@Z), a bare RET in retail.
void __cdecl ToggleIceCap(bool on)
{
    (void)on;
}
