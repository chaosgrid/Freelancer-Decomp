// CObject: the base of every game object.
//
// Owns the per-class object heaps and the allocation, lookup and enumeration of objects
// (Alloc, Find, FindFirst / FindNext, Count, ShrinkHeaps). Also the engine-instance and physics
// accessors (radius, velocity, mass, impulses, controllers) and the CmnCobject helpers shared
// with the other object files.
//
// Retail: Common.dll, Common\CObject.cpp.

#include "Common/Object.h"
#include "Common/Asteroid.h"
#include "Common/Heap.h"
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "ObjectInternal.h"
#include "X86Math/X86Math.h"

#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Common/PhyCollisionStateManager.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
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
    // The per-class instance lists, one for each concrete class.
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

    // The class -> list switch at the head of Count / Find / FindFirst: exactly the
    // eleven concrete classes own a list; any other value (0, CLASS_SIMPLE, CLASS_EQ_OBJ, ...) has
    // none.
    std::list<CObject*>* ListForClass(CObject::Class objectClass)
    {
        switch (objectClass)
        {
        case CObject::CLASS_OBJECT:          return &g_ClassLists[LIST_OBJECT];
        case CObject::CLASS_MINE:            return &g_ClassLists[LIST_MINE];
        case CObject::CLASS_COUNTER_MEASURE:  return &g_ClassLists[LIST_COUNTER_MEASURE];
        case CObject::CLASS_BEAM:            return &g_ClassLists[LIST_BEAM];
        case CObject::CLASS_GUIDED:          return &g_ClassLists[LIST_GUIDED];
        case CObject::CLASS_SOLAR:           return &g_ClassLists[LIST_SOLAR];
        case CObject::CLASS_SHIP:            return &g_ClassLists[LIST_SHIP];
        case CObject::CLASS_LOOT:            return &g_ClassLists[LIST_LOOT];
        case CObject::CLASS_ASTEROID:        return &g_ClassLists[LIST_ASTEROID];
        case CObject::CLASS_EQUIPMENT_OBJ:    return &g_ClassLists[LIST_EQUIPMENT];
        case CObject::CLASS_DYNAMIC_ASTEROID: return &g_ClassLists[LIST_DYNAMIC_ASTEROID];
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
        std::list<CObject*>* list = ListForClass(object->ObjectClass);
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

    // Rotates a world-space vector into object space: the orientation transposed into a local,
    // then the cached 3DMathEngine's TransformMatrix. Used by the InitPhysics of CGuided,
    // CMine, CCounterMeasure, CLoot and CShip before PhySys::AddToAngularVelocityOS, which
    // takes an object-space delta.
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

    // The system id: IObjDB::GetZoneDB, then the system's GetID. Used by the InitPhysics of
    // CGuided, CMine, CCounterMeasure, CLoot, CShip and CSolar; none tests the database or the
    // system for null.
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

// Retail: 0x062af610
void DACOM_API CObject::DestroyInstance(long inst)
{
    (void)inst;
    m_EngineInstanceID = -1;
    if (RefCount == 1)
    {
        RefCount = 0;
        delete this;
    }
}

// Retail: 0x062af2e0
CObject::CObject(Class objectClass)
    : CEngineObject()
{
    this->ObjectClass = objectClass;
    PhysicsSystemID = 0;
    BodyPtr = nullptr;
    PhyPart = nullptr;
    SurfaceManager = nullptr;
    GolemController = nullptr;
    PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    CollisionStateMgr = nullptr;
    Archetype = nullptr;
    RefCount = 0;
}

// CEqObj's copy constructor calls it; the original's CSimple copy constructor repeats the same
// copies, in this order.
// Retail: 0x0627ce00
CObject::CObject(CObject const& other)
    : CEngineObject(other)
    , ObjectClass(other.ObjectClass)
    , PhysicsSystemID(other.PhysicsSystemID)
    , BodyPtr(other.BodyPtr)
    , PhyPart(other.PhyPart)
    , SurfaceManager(other.SurfaceManager)
    , GolemController(other.GolemController)
    , PartMap(other.PartMap)
    , PhysicsControlMode(other.PhysicsControlMode)
    , Phantoms(other.Phantoms)
    , CollisionStateMgr(other.CollisionStateMgr)
    , Archetype(other.Archetype)
    , Advisors(other.Advisors)
    , RefCount(other.RefCount)
{
    // The containers are deep-copied; the archetype is not AddRef'd and RefCount is the
    // source's live count.
}

// Retail: 0x062af440
CObject::~CObject()
{
    RemoveFromClassList(this);
    // The field is not reset.
    if (m_EngineInstanceID != -1)
        DALib::g_Engine->DestroyInstance(m_EngineInstanceID);
    for (std::list<CBase*>::iterator it = Advisors.begin(); it != Advisors.end(); ++it)
        (*it)->NotifyOfDestruction(this);
    // DetachPhantom unlinks the node itself.
    while (!Phantoms.empty())
        PhySys::DetachPhantom(Phantoms.front());
    PhySys::DeactivatePhysics(this);
    if (Archetype != nullptr)
    {
        Archetype->Release();
        Archetype = nullptr;
    }
}

// Variables local to this file.
namespace
{
    // The six per-size pools behind CObject::operator new/delete, each a Heap(size, -1).
    // g_ObjectHeapShip pools blocks of sizeof(CShip), 0x2cc here against the original's 0x2dc;
    // the other sizes are the same as in the original.
    Heap g_ObjectHeap9c(sizeof(CObject), -1);
    Heap g_ObjectHeap120(sizeof(CBeam), -1);
    Heap g_ObjectHeap104(sizeof(CGuided), -1);
    Heap g_ObjectHeapF0(sizeof(CProjectile), -1);
    Heap g_ObjectHeap1ec(sizeof(CSolar), -1);
    Heap g_ObjectHeapShip(sizeof(CShip), -1);
} // namespace

// Retail: 0x062adbc0
void* CObject::operator new(unsigned int size) noexcept
{
    // Any other size goes to the CRT malloc.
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

// Retail: 0x062adc40
void CObject::operator delete(void* ptr, unsigned int size)
{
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

// Retail: 0x062aee50
CObject* __cdecl CObject::Alloc(Class objectClass)
{
    // `new X()` resolves to CObject::operator new(sizeof(X)), the same pool the original uses.
    // AddRef has no null test, so a failed allocation crashes, as in the original. Any other
    // class returns 0.
    CObject* result = nullptr;
    switch (objectClass)
    {
    case CLASS_OBJECT:
        result = new CObject(CLASS_OBJECT);
        result->AddRef();
        g_ClassLists[LIST_OBJECT].push_back(result);
        break;
    case CLASS_BEAM:
        result = new CBeam(CLASS_BEAM);
        result->AddRef();
        g_ClassLists[LIST_BEAM].push_back(result);
        break;
    case CLASS_GUIDED:
        result = new CGuided(CLASS_GUIDED);
        result->AddRef();
        g_ClassLists[LIST_GUIDED].push_back(result);
        break;
    case CLASS_MINE:
        result = new CMine(CLASS_MINE);
        result->AddRef();
        g_ClassLists[LIST_MINE].push_back(result);
        break;
    case CLASS_COUNTER_MEASURE:
        result = new CCounterMeasure(CLASS_COUNTER_MEASURE);
        result->AddRef();
        g_ClassLists[LIST_COUNTER_MEASURE].push_back(result);
        break;
    case CLASS_SOLAR:
        result = new CSolar(CLASS_SOLAR);
        result->AddRef();
        g_ClassLists[LIST_SOLAR].push_back(result);
        break;
    case CLASS_SHIP:
        result = new CShip();
        result->AddRef();
        g_ClassLists[LIST_SHIP].push_back(result);
        break;
    case CLASS_LOOT:
        result = new CLoot(CLASS_LOOT);
        result->AddRef();
        g_ClassLists[LIST_LOOT].push_back(result);
        break;
    case CLASS_ASTEROID:
        result = new CAsteroid();
        result->AddRef();
        g_ClassLists[LIST_ASTEROID].push_back(result);
        break;
    case CLASS_EQUIPMENT_OBJ:
        result = new CEquipmentObj(CLASS_EQUIPMENT_OBJ);
        result->AddRef();
        g_ClassLists[LIST_EQUIPMENT].push_back(result);
        break;
    case CLASS_DYNAMIC_ASTEROID:
        result = new CDynamicAsteroid();
        result->AddRef();
        g_ClassLists[LIST_DYNAMIC_ASTEROID].push_back(result);
        break;
    default:
        break;
    }
    return result;
}

// Retail: 0x062ae7e0
int __cdecl CObject::Count(Class objectClass)
{
    // -1 for a class without a list.
    std::list<CObject*>* const list = ListForClass(objectClass);
    if (list == nullptr)
        return -1;
    return (int)list->size();
}

// Retail: 0x062ae960
CObject* __cdecl CObject::Find(long engineInstanceID, Class objectClass)
{
    // The match is AddRef'd.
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

// Retail: 0x062aeb00
CObject* __cdecl CObject::Find(unsigned const& id, Class objectClass)
{
    // Matches CSimple's id. The original reads the id even in the CLASS_OBJECT,
    // CLASS_EQUIPMENT_OBJ and CLASS_DYNAMIC_ASTEROID lists, past the end of those objects;
    // here those entries are skipped.
    std::list<CObject*>* list = ListForClass(objectClass);
    if (list == nullptr)
        return nullptr;
    for (std::list<CObject*>::iterator it = list->begin(); it != list->end(); ++it)
    {
        CObject* const obj = *it;
        if (!ClassHasSimpleID(obj->ObjectClass))
            continue;
        CSimple* const simple = static_cast<CSimple*>(obj);
        if (simple->GetID() == id)
        {
            obj->AddRef();
            return obj;
        }
    }
    return nullptr;
}

// Retail: 0x062aec90
CObject* __cdecl CObject::FindFirst(Class objectClass)
{
    // The list and the cursor are remembered for FindNext. g_FindActive mirrors "list
    // non-null" for RemoveFromClassList.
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

// Retail: 0x062aee20
CObject* __cdecl CObject::FindNext()
{
    if (!g_FindActive || g_FindList == nullptr)
        return nullptr;
    if (g_FindNextIt == g_FindList->end())
        return nullptr;
    CObject* obj = *g_FindNextIt;
    ++g_FindNextIt;
    return obj;
}

// Retail: 0x062af260
void __cdecl CObject::ShrinkHeaps()
{
    // No live object is released: the original frees its cached list nodes (std::list has no
    // counterpart) and shrinks the six size pools, in this order.
    g_ObjectHeap9c.Shrink();
    g_ObjectHeap120.Shrink();
    g_ObjectHeap104.Shrink();
    g_ObjectHeap1ec.Shrink();
    g_ObjectHeapShip.Shrink();
    g_ObjectHeapF0.Shrink();
}

// Retail: 0x062af400
void CObject::Open(Archetype::CRootArchetype* arch)
{
    // No null test.
    arch->Load();
    Archetype = arch;
}

// Retail: 0x062af420
int CObject::Update(float dt, unsigned flags)
{
    (void)flags;
    if (BodyPtr != nullptr)
    {
        PhySys::CPhyCollisionStateManager* mgr = CollisionStateMgr;
        if (mgr != nullptr)
            mgr->Update(dt);
    }
    return 0;
}

// Retail: 0x062ad980
float CObject::GetPhysicalRadiusR(Vector& outCenter) const
{
    if (BodyPtr != nullptr)
        return PhySys::GetRadiusR(this, false, outCenter);

    // Otherwise the engine extent, its centre transformed to world by the 3DMathEngine. No
    // null tests.
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, 0, &radius, &outCenter);
    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector world;
    math->TransformXform(world, GetTransform(), outCenter);
    outCenter = world;
    return radius;
}

// Retail: 0x0627cdd0
float CObject::HierarchyRadius() const
{
    Vector discard;
    return GetPhysicalRadiusR(discard);
}

// Helpers local to this file.
namespace
{
    // A child whose user data is parent is descended with the same parent; any other user
    // data is inserted into set and descended from its own engine instance. No null test on
    // the user data.
    // Retail: 0x062ad6f0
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
                CollectHierarchyObjects(obj, obj->GetIndex(), set);
            }
            child = DALib::g_Engine->GetRelatedInstance(instHandle, 1, child);
        }
    }
} // namespace

// Retail: 0x062ad7c0
void CObject::GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out)
{
    // Every member whose collision state is on adds its phantom intruders' roots.
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.Items.begin(); it != hierarchy.Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (PhySys::GetCollisionState(obj))
            obj->CollisionStateMgr->GetIntrudingCobjs(true, out);
    }
}

// Retail: 0x0627cdf0
float CObject::HierarchyRadius(Vector& outCenter) const
{
    return GetPhysicalRadiusR(outCenter);
}

// Retail: 0x0627d120
Vector CObject::GetVelocity() const
{
    if (BodyPtr != nullptr)
    {
        return PhySys::GetVelocity(this);
    }
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    return out;
}

// Retail: 0x062ada60
float CObject::GetMass() const
{
    // No null test on the archetype.
    if (BodyPtr != nullptr)
        return PhySys::GetMass(this);
    return Archetype->Mass;
}

// Retail: 0x0627d150
Vector CObject::GetAngularVelocity() const
{
    // The object-space angular velocity rotated to world by the 3DMathEngine.
    if (BodyPtr != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        Vector world;
        Acquire3DMathEngine()->TransformMatrix(world, m_Orientation, objSpace);
        return world;
    }
    return Vector{0.0f, 0.0f, 0.0f};
}

// Retail: 0x062ada80
void CObject::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    PhySys::BeamR(this, pos, orient, attach);
}

// Retail: 0x062a8920
void CObject::DisableControllers()
{
}

// Retail: 0x062a8920
void CObject::EnableControllers()
{
}

// Retail: 0x062ad520
void CObject::UnmakePhysical()
{
    DisableControllers();
    PhySys::UnMakePhysicalR(this);
}

// Retail: 0x062ad4f0
void CObject::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    PhySys::ReMakePhysicalR(this, parms, radius);
    EnableControllers();
}

// Retail: 0x0627d1e0
long CObject::PartToInst(unsigned partID) const
{
    // Without a SurfaceManager, the object's own instance.
    if (SurfaceManager == nullptr)
        return m_EngineInstanceID;
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
            return it->EngineInstanceID;
    }
    return -1;
}

// Retail: 0x0627d0b0
Vector CObject::GetMomentOfInertia() const
{
    if (BodyPtr != nullptr)
    {
        return PhySys::GetMomentOfInertia(this);
    }
    Vector out;
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    return out;
}

// Retail: 0x0627d0e0
void CObject::AddImpulse(Vector const& impulse)
{
    if (BodyPtr != nullptr)
    {
        PhySys::LinearImpulse(this, impulse, 1.0f);
    }
}

// Retail: 0x0627d100
void CObject::AddImpulse(Vector const& impulse, Vector const& point)
{
    if (BodyPtr != nullptr)
    {
        PhySys::AddImpulseAtPoint(this, impulse, point);
    }
}

// Retail: 0x0627d220
unsigned CObject::InstToPart(long engineInst) const
{
    // No SurfaceManager test, unlike PartToInst.
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->EngineInstanceID == engineInst)
            return it->PartID;
    }
    return 0;
}

// Retail: 0x0627d250
bool CObject::IsShieldPart(unsigned partID) const
{
    for (std::vector<PartMapEntry>::const_iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
            return it->ShieldPart != 0;
    }
    return false;
}

// Retail: 0x062ad4c0
bool CObject::FlagPartAsShield(unsigned partID)
{
    for (std::vector<PartMapEntry>::iterator it = PartMap.begin(); it != PartMap.end(); ++it)
    {
        if (it->PartID == partID)
        {
            it->ShieldPart = 1;
            return true;
        }
    }
    return false;
}

// Retail: 0x062ad470
bool CObject::GetSurfaceExtents(Vector& outMin, Vector& outMax) const
{
    if (PhyPart == nullptr)
        return false;
    outMin = PhyPart->ExtentsMin;
    outMax = PhyPart->ExtentsMax;
    return true;
}

Archetype::CRootArchetype* CObject::GetArchetype() const
{
    return Archetype;
}

// Retail: 0x062af600
unsigned CObject::AddRef()
{
    RefCount += 1;
    return RefCount;
}

// Retail: 0x062af640
unsigned CObject::Release()
{
    unsigned next = RefCount - 1;
    RefCount = next;
    if (next == 0)
        delete this;
    return next;
}

// Retail: 0x062af660
void CObject::Advise(CBase* advisor, bool on)
{
    // Duplicates are allowed; removal erases every copy.
    if (on)
    {
        Advisors.push_back(advisor);
        return;
    }
    Advisors.remove(advisor);
}

// Retail: 0x062ad540
void CObject::EnableCollisionsR(bool enable)
{
    // No null tests.
    CheapSet<CObject*, std::less<CObject*>> hierarchy;
    hierarchy.Insert(this);
    CollectHierarchyObjects(this, m_EngineInstanceID, hierarchy);
    for (std::vector<CObject*>::iterator it = hierarchy.Items.begin(); it != hierarchy.Items.end(); ++it)
    {
        CObject* const obj = *it;
        if (obj->BodyPtr != nullptr)
            PhySys::SetCollisionState(obj, enable);
    }
}

// Retail: 0x062d4ba0
COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj)
{
    // Creates the manager on demand for a CEqObj.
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

// CObject update-flag constants, exported by the original. UPDATE_DUMB is
// NO_DYNAMICS|NO_SCANNER|NO_BEHAVIOR|NO_ACTIONS|NO_COUNTERMEASURE_AI.
unsigned int const CObject::UPDATE_DEFAULT = 0x00;
unsigned int const CObject::NO_DYNAMICS = 0x01;
unsigned int const CObject::NO_SCANNER = 0x04;
unsigned int const CObject::NO_BEHAVIOR = 0x08;
unsigned int const CObject::NO_ACTIONS = 0x10;
unsigned int const CObject::NO_COUNTERMEASURE_AI = 0x20;
unsigned int const CObject::UPDATE_DUMB = 0x3D;

// Retail: 0x062ada20
Vector CObject::GetCenterOfMass() const
{
    // Without a body, m_WorldPosition as is (no transform, unlike GetPhysicalRadiusR's
    // fallback).
    if (BodyPtr != nullptr)
        return PhySys::GetCenterOfMass(this);
    return m_WorldPosition;
}

// Does nothing, as in the original.
// Retail: 0x062a8920
void __cdecl ToggleIceCap(bool on)
{
    (void)on;
}
