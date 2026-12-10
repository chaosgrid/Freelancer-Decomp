// ArchGroup, ArchGroupManager and ArchGrpTraverser: the collision groups of an object.
//
// An ArchGroup is one destructible collision group of a CEqObj: its relative health, its fate
// (alive, destroyed, ...), the damage objects attached to it and its removal on destruction. The
// manager owns the groups of an object and the traverser walks them.
//
// Retail: Common.dll, Common\CArchGroupManager.cpp.

#include "Common/Object.h"
#include "Common/EqObj.h"
#include "Common/Hierarchy.h"
#include "X86Math/X86Math.h"

#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Constants local to this file.
namespace
{
    const char g_CArchGroupSource[] = "E:\\FL\\Scratch\\Source\\Common\\CArchGroupManager.cpp";
} // namespace

ArchGroup::ArchGroup(Archetype::CollisionGroup const& groupArch, CEqObj* const ownerObj)
{
    m_Owner = ownerObj;
    m_Arch = &groupArch;
    m_HitPts = (float)groupArch.HitPts;
    m_State = STATE_ALIVE;
    m_Fate = DamageEntry::SubObjFate::NONE;
    m_DestroyedObj = nullptr;
    m_BoundsValid = false;
    m_BoundRadius = 0.0f;
    m_BoundCenter.x = 0.0f;
    m_BoundCenter.y = 0.0f;
    m_BoundCenter.z = 0.0f;

    // The root instance of the group: the child of the owner's instance named by Arch's "obj".
    m_RootIndex = FindChild(ownerObj->GetIndex(), groupArch.ObjName.Value);

    LoadDamageObjs();
}

// Retail: 0x062a01e0
ArchGroup::~ArchGroup()
{
    if (m_DestroyedObj != nullptr)
        m_DestroyedObj->Release();
    FreeDamageObjs();
}

// Retail: 0x062a0e00
void ArchGroup::LoadDamageObjs()
{
    // The parent list, then the group list. The list heads are not tested (the CollisionGroup
    // constructor always allocates them).
    std::vector<Archetype::DamageObjInfo>::const_iterator it = m_Arch->DmgObjs.Items->begin();
    for (; it != m_Arch->DmgObjs.Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
    for (it = m_Arch->GroupDmgObjs.Items->begin(); it != m_Arch->GroupDmgObjs.Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->Arch.ID);
        if (simple != nullptr)
            simple->Load();
    }
}

// Retail: 0x062a0e70
void ArchGroup::FreeDamageObjs()
{
    std::vector<Archetype::DamageObjInfo>::const_iterator it = m_Arch->DmgObjs.Items->begin();
    for (; it != m_Arch->DmgObjs.Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
    for (it = m_Arch->GroupDmgObjs.Items->begin(); it != m_Arch->GroupDmgObjs.Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->Arch.ID);
        if (simple != nullptr)
            simple->Release();
    }
}

// Retail: 0x062a0c10
void ArchGroup::AttachDamageObjs(CObject* target, Archetype::DamageObjInfoList const& list) const
{
    // As in the original, the list head is not tested.
    std::vector<Archetype::DamageObjInfo>::const_iterator it = list.Items->begin();
    for (; it != list.Items->end(); ++it)
    {
        Archetype::DamageObjInfo const& info = *it;
        CacheString const& hpName = info.Hardpoint;

        long handle = -1;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(target->GetIndex(), info.Hardpoint.Value, handle, hpInfo))
            continue;
        if (m_Owner->IsDamagedObjAttached(hpName))
            continue;

        // A dmg_obj that names no [Simple] archetype attaches nothing.
        Archetype::CRootArchetype* simple = Archetype::GetSimpleByName(info.Arch);
        if (simple == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Collision group %s of archetype 0x%08x names damage object "
                  "0x%08x for hardpoint %s, which is no simple archetype; it is left out\n",
                  g_CArchGroupSource, __LINE__, m_Arch->ObjName.Value,
                  m_Owner->GetArchetype()->GetID(), info.Arch.ID, hpName.Value);
            continue;
        }

        m_Owner->AttachingDamagedObj(hpName);
        simple->Load();
        if (simple->Companion != nullptr)
            simple->Companion->Load(0);

        CObject* obj = CObject::Alloc(CObject::CLASS_OBJECT);
        simple->CreateInstance(obj);
        obj->Open(simple);

        NameKey childKey;
        childKey.Name = "DpConnect";
        childKey.CRC = DACOM_CRC::GetCRC32("DpConnect");
        NameKey parentKey;
        parentKey.Name = info.Hardpoint.Value;
        parentKey.CRC = DACOM_CRC::GetCRC32(info.Hardpoint.Value);
        if (DALib::g_Hardpoint->ConnectHardpoints(handle, &parentKey,
                                                obj->GetIndex(), &childKey) == 0)
        {
            DALib::g_Engine->UpdateInstance(obj->GetIndex(), 0, nullptr);

            PhySys::CreateParms phy;
            phy.Mass = simple->Mass;
            phy.SystemID = m_Owner->PhysicsSystemID;
            strcpy(phy.Name, PhySys::GetCollisionGroup(target));
            PhySys::BuildIVPReal(obj, phy);
            PhySys::Attach(target, obj);
        }
        simple->Release();
    }
}

// Retail: 0x062a0270
void ArchGroup::SetRelativeHealth(float frac)
{
    // The int max is exact on the x87; one rounding to float.
    m_HitPts = (float)((double)m_Arch->HitPts * frac);
}

// Retail: 0x062a0260
double ArchGroup::GetRelativeHealth() const
{
    // No zero test (a zero max gives inf or NaN); returned unrounded as double.
    return (double)m_HitPts / m_Arch->HitPts;
}

// Retail: 0x062a02d0
void ArchGroup::Kill(DamageEntry::SubObjFate fateValue)
{
    m_State = STATE_KILLED;
    m_Fate = fateValue;
}

// Retail: 0x062a0160
DamageEntry::SubObjFate ArchGroup::GetFate() const
{
    return m_Fate;
}

// Retail: 0x062a0450
void ArchGroup::Destroy()
{
    // Only a separable group still on a live root instance does anything beyond
    // m_State = STATE_DESTROYED.
    if (m_Arch->Separable && m_RootIndex != -1)
    {
        AttachDamageObjs(m_Owner, ParentDamageObjs());
        // The result is not used.
        (void)DALib::g_Engine->GetInstanceParent(m_RootIndex);

        if (m_Fate == DamageEntry::SubObjFate::SEPARATED)
        {
            // Impulses scaled by ParentImpulse / ChildImpulse (float products).
            Vector parentPush;
            Vector childPush;
            Vector point;
            ComputeExplosiveImpulses(m_RootIndex, parentPush, childPush, point);
            parentPush.x = parentPush.x * m_Arch->ParentImpulse;
            parentPush.y = parentPush.y * m_Arch->ParentImpulse;
            parentPush.z = parentPush.z * m_Arch->ParentImpulse;
            childPush.x = childPush.x * m_Arch->ChildImpulse;
            childPush.y = childPush.y * m_Arch->ChildImpulse;
            childPush.z = childPush.z * m_Arch->ChildImpulse;

            // The defaults with zero dampings. Name is itoa(m_Owner->GetID()) in radix 24
            // (sic), as in the original.
            PhySys::DetachParms parms;
            parms.LinearDamping = 0.0f;
            parms.AngularDamping.x = 0.0f;
            parms.AngularDamping.y = 0.0f;
            parms.AngularDamping.z = 0.0f;
            parms.Mass = m_Arch->Mass;
            if (m_Arch->HasRotationInertia)
            {
                parms.Inertia.x = m_Arch->RotationInertiaX;
                parms.Inertia.y = m_Arch->RotationInertiaY;
                parms.Inertia.z = m_Arch->RotationInertiaZ;
                parms.HasInertia = 1;
            }
            _itoa((int)m_Owner->GetID(), parms.Name, 0x18);

            // DetachInstance splits the group's instance off into a debris object.
            m_DestroyedObj = DetachInstance(m_RootIndex, parms);
            if (m_DestroyedObj != nullptr)
            {
                AttachDamageObjs(m_DestroyedObj, GroupDamageObjs());
                if (m_DestroyedObj->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_DestroyedObj, childPush, point);
                if (m_Owner->BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
                m_Owner->Notify(INotify::ARCH_GROUP_SEPARATED, this);
            }
        }
        else if (m_Fate == DamageEntry::SubObjFate::DISAPPEAR ||
                 m_Fate == DamageEntry::SubObjFate::LOOT ||
                 m_Fate == DamageEntry::SubObjFate::FUSE_LOOT)
        {
            m_Owner->Notify(INotify::ARCH_GROUP_DETACHED_IN_PLACE, this);
            DetachInstanceInPlace(m_RootIndex);
        }
        m_RootIndex = -1;
    }
    m_State = STATE_DESTROYED;
}

// Retail: 0x062a0130
bool ArchGroup::IsDead() const
{
    return m_State == STATE_KILLED || m_State == STATE_DESTROYED;
}

// Retail: 0x062a0150
bool ArchGroup::IsDestroyed() const
{
    return m_State == STATE_DESTROYED;
}

// Retail: 0x062a0280
void ArchGroup::GetCollisionGroupDesc(CollisionGroupDesc& out) const
{
    // Extended-precision divide, one rounding. No null test.
    out.ID = m_Arch->ID;
    out.Health = (float)((double)m_HitPts / m_Arch->HitPts);
}

// Retail: 0x062a06b0
CacheString const& ArchGroup::Name() const
{
    // CollisionGroup's "obj". No null check on m_Arch.
    return m_Arch->ObjName;
}

// Retail: 0x062a0120
unsigned short ArchGroup::GetID() const
{
    return m_Arch->ID;
}

// Retail: 0x062a02a0
long ArchGroup::GetRootIndex() const
{
    if (m_State == STATE_DESTROYED)
        return -1;
    return m_RootIndex;
}

// Retail: 0x062a02b0
bool ArchGroup::IsInstInGroup(long instIndex) const
{
    if (m_State == STATE_DESTROYED)
        return false;
    return IsDescendant(m_RootIndex, instIndex);
}

// Retail: 0x062a0300
bool ArchGroup::GetVelocity(Vector& out) const
{
    // The velocity of the CObject riding on the root instance; no null test of
    // the user data.
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (m_State == STATE_DESTROYED || m_RootIndex == -1)
        return false;
    out = PhySys::GetVelocity(static_cast<CObject const*>(DALib::g_Engine->GetInstanceUserData(m_RootIndex)));
    return true;
}

// Retail: 0x062a07a0
void ArchGroup::GetBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // An AABB in the root's
    // parent frame over the root's and every group descendant's extent sphere; its midpoint is
    // the centre, half its widest span the first radius, which then grows to cover the root
    // sphere and every child sphere. The centre is returned in the root's local frame. Terms
    // the original keeps on the x87 stack are double; each float store is a rounding.

    // A destroyed group enumerates from the invalid handle.
    long const rootInst = (m_State == STATE_DESTROYED) ? -1 : m_RootIndex;

    // The original leaves the outputs unset; every GetInstanceExtent path writes both.
    float rootExtent = 0.0f;
    Vector rootLocal = { 0.0f, 0.0f, 0.0f };
    DALib::g_Engine->GetInstanceExtent(rootInst, 1, &rootExtent, &rootLocal);

    // The root transform is copied; the tail reuses the copy.
    Transform const rootXform =
        *DALib::g_Engine->GetInstanceTransform(rootInst);
    CI3DMathEngine* const math = Acquire3DMathEngine();

    Vector rootCenter;
    math->TransformXform(rootCenter, rootXform, rootLocal);

    float minX = (float)((double)rootCenter.x - rootExtent);
    float maxX = (float)((double)rootCenter.x + rootExtent);
    float minY = (float)((double)rootCenter.y - rootExtent);
    float maxY = (float)((double)rootCenter.y + rootExtent);
    float minZ = (float)((double)rootCenter.z - rootExtent);
    float maxZ = (float)((double)rootCenter.z + rootExtent);

    // The child spheres.
    std::vector<Geometry::Sphere> childSpheres;

    for (long child = DALib::g_Engine->GetRelatedInstance(rootInst, 0,
                                                              INVALID_INSTANCE_INDEX);
         child != -1;
         child = DALib::g_Engine->GetRelatedInstance(rootInst, 0, child))
    {
        // Only instances the owner maps to this group (16-bit compare).
        if (m_Owner->InstToSubobjID(child) != m_Arch->ID)
            continue;

        // The radius output is pre-zeroed, the centre output is not.
        float childExtent = 0.0f;
        Vector childLocal;
        DALib::g_Engine->GetInstanceExtent(child, 1, &childExtent, &childLocal);

        Transform const* const childXform =
            DALib::g_Engine->GetInstanceTransform(child);
        Vector childCenter;
        math->TransformXform(childCenter, *childXform, childLocal);

        Geometry::Sphere entry;
        entry.center = childCenter;
        entry.radius = childExtent;
        childSpheres.push_back(entry);

        // Folds on the unrounded candidate; equal or unordered stores it.
        double const candMinX = (double)childCenter.x - childExtent;
        if (!(minX < candMinX))
            minX = (float)candMinX;
        double const candMaxX = (double)childCenter.x + childExtent;
        if (!(maxX > candMaxX))
            maxX = (float)candMaxX;
        double const candMinY = (double)childCenter.y - childExtent;
        if (!(minY < candMinY))
            minY = (float)candMinY;
        double const candMaxY = (double)childCenter.y + childExtent;
        if (!(maxY > candMaxY))
            maxY = (float)candMaxY;
        double const candMinZ = (double)childCenter.z - childExtent;
        if (!(minZ < candMinZ))
            minZ = (float)candMinZ;
        double const candMaxZ = (double)childCenter.z + childExtent;
        if (!(maxZ > candMaxZ))
            maxZ = (float)candMaxZ;
    }

    // The X and Y sums stay unrounded, but the Z sum is rounded to float before halving, as
    // in the original.
    outCenter.x = (float)(((double)maxX + minX) * 0.5);
    outCenter.y = (float)(((double)maxY + minY) * 0.5);
    float const sumZ = (float)((double)maxZ + minZ);
    outCenter.z = (float)((double)sumZ * 0.5);

    // spanX stays unrounded, spanY and spanZ are rounded; NaN takes the later span. The
    // unrounded half is kept for the next compare.
    double const spanX = (double)maxX - minX;
    float const spanY = (float)((double)maxY - minY);
    float const spanZ = (float)((double)maxZ - minZ);
    double maxSpan = (spanX > spanY) ? spanX : (double)spanY;
    if (!(maxSpan > spanZ))
        maxSpan = spanZ;
    double const halfSpan = maxSpan * 0.5;
    outRadius = (float)halfSpan;

    // Grow to cover the root sphere (compared with the unrounded half, sum order dz, dy, dx).
    {
        double const dx = (double)outCenter.x - rootCenter.x;
        double const dy = (double)outCenter.y - rootCenter.y;
        double const dz = (double)outCenter.z - rootCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + rootExtent;
        if (reach > halfSpan)
            outRadius = (float)reach;
    }

    // Grow to cover every child sphere.
    std::vector<Geometry::Sphere>::const_iterator it = childSpheres.begin();
    for (; it != childSpheres.end(); ++it)
    {
        double const dx = (double)it->center.x - outCenter.x;
        double const dy = (double)it->center.y - outCenter.y;
        double const dz = (double)it->center.z - outCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + it->radius;
        if (reach > outRadius)
            outRadius = (float)reach;
    }

    // InverseTransform into the root's local frame; the radius is not transformed.
    Vector const parentCenter = { outCenter.x, outCenter.y, outCenter.z };
    Vector localCenter;
    math->InverseTransform(localCenter, rootXform, parentCenter);
    outCenter.x = localCenter.x;
    outCenter.y = localCenter.y;
    outCenter.z = localCenter.z;
}

// Retail: 0x062a0360
bool ArchGroup::GetCenterOfMass(Vector& out) const
{
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (m_State == STATE_DESTROYED || m_RootIndex == -1)
        return false;

    // The flag is set before the call, so a re-entrant call cannot recurse through here.
    if (!m_BoundsValid)
    {
        m_BoundsValid = true;
        GetBoundingSphere(m_BoundRadius, m_BoundCenter);
    }

    // m_BoundCenter is cached in the root's local frame, so it goes back out through the root
    // transform. No null tests.
    Transform const* const xform =
        DALib::g_Engine->GetInstanceTransform(m_RootIndex);
    CI3DMathEngine* const math = Acquire3DMathEngine();

    Vector world;
    math->TransformXform(world, *xform, m_BoundCenter);
    out.x = world.x;
    out.y = world.y;
    out.z = world.z;
    return true;
}

// Retail: 0x062a0400
bool ArchGroup::GetRadius(float& out) const
{
    out = 0.0f;
    if (m_State == STATE_DESTROYED || m_RootIndex == -1)
        return false;

    if (!m_BoundsValid)
    {
        m_BoundsValid = true;
        GetBoundingSphere(m_BoundRadius, m_BoundCenter);
    }

    out = m_BoundRadius;
    return true;
}

// Retail: 0x062a0690
int ArchGroup::InstDepthInGroup(long instIndex) const
{
    if (m_State == STATE_DESTROYED)
        return -1;
    return Hierarchy::GetDepth(m_RootIndex, instIndex);
}

// Retail: 0x062a0200
double ArchGroup::GetMaxHitPoints() const
{
    // The int is returned exactly as double.
    return m_Arch->HitPts;
}

float ArchGroup::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x062a0210
void ArchGroup::SetHitPoints(float newHitPts)
{
    // Notifies the owner only on a strict decrease to a positive value; unordered does not
    // notify.
    float const oldHitPts = m_HitPts;
    m_HitPts = newHitPts;
    if (newHitPts > 0.0f && newHitPts < oldHitPts)
        m_Owner->Notify(INotify::ARCH_GROUP_DAMAGED, this);
}

// Retail: 0x062a06c0
unsigned ArchGroup::GetCollisionGroupType() const
{
    return m_Arch->Type;
}

// Retail: 0x062a02f0
CObject* ArchGroup::RetreiveDestroyedObj()
{
    CObject* obj = m_DestroyedObj;
    m_DestroyedObj = nullptr;
    return obj;
}

// The accessors below each read one field of m_Arch, without a null test.

// Retail: 0x062a06d0
bool ArchGroup::Separable() const
{
    return m_Arch->Separable;
}

// Retail: 0x062a06e0
bool ArchGroup::DestroysParent() const
{
    return m_Arch->DestroyParent;
}

// Retail: 0x062a06f0
bool ArchGroup::IsRootHealthProxy() const
{
    return m_Arch->RootHealthProxy;
}

// Retail: 0x062a0710
IDString const& ArchGroup::DebrisTypeName() const
{
    return m_Arch->DebrisType;
}

// Retail: 0x062a0720
float ArchGroup::ExplosionParentImpulse() const
{
    return m_Arch->ParentImpulse;
}

// Retail: 0x062a0730
float ArchGroup::ExplosionGroupImpulse() const
{
    return m_Arch->ChildImpulse;
}

// Retail: 0x062a0770
unsigned ArchGroup::LinkedEquipmentType() const
{
    return m_Arch->LinkedEquipType;
}

// Retail: 0x062a0780
float ArchGroup::LinkedEquipmentDamage() const
{
    return m_Arch->LinkedEquipHealth;
}

// Retail: 0x062a0790
float ArchGroup::ExplosionResistance() const
{
    return m_Arch->ExplosionResistance;
}

// Retail: 0x062a0740
Archetype::DamageObjInfoList const& ArchGroup::ParentDamageObjs() const
{
    return m_Arch->DmgObjs;
}

// Retail: 0x062a0750
Archetype::DamageObjInfoList const& ArchGroup::GroupDamageObjs() const
{
    return m_Arch->GroupDmgObjs;
}

// Retail: 0x062a0760
Archetype::FuseIgnitionList const& ArchGroup::FuseIgnitions() const
{
    return m_Arch->Fuses;
}

// Retail: 0x062a0700
IDString const& ArchGroup::ExplosionTypeName() const
{
    return m_Arch->SeparationExplosion;
}

// Retail: 0x06280b60
ArchGroupManager::ArchGroupManager()
    : m_Owner(nullptr)
    , m_TreeAllocator(0)
    , m_TreeCompare(0)
    , m_Groups(nullptr)
    , m_TreeNilSlot(0)
    , m_TreeMulti(false)
    , m_Count(0)
{
    // The original stores uninitialised stack bytes into m_TreeAllocator and m_TreeCompare;
    // here they start at zero.
    m_Groups = new std::map<unsigned short, ArchGroup*>();
}

// Retail: 0x062a1230
ArchGroupManager::~ArchGroupManager()
{
    // Clear()'s steps, a warning when the saved m_Count was nonzero, then the map's own
    // destructor (`delete m_Groups` here).
    unsigned oldCount = m_Count;
    Clear();
    if (oldCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              g_CArchGroupSource, 0x12, "CArchGroupList: Destructing with ArchGroups still present");
    }
    delete m_Groups;
    m_Groups = nullptr;
    m_Count = 0;
}

// The ArchGroup* values are copied shallowly.
// Retail: 0x06280bd0
ArchGroupManager::ArchGroupManager(ArchGroupManager const& other)
    : m_Owner(other.m_Owner)
    , m_TreeAllocator(other.m_TreeAllocator)
    , m_TreeCompare(other.m_TreeCompare)
    , m_Groups(new std::map<unsigned short, ArchGroup*>(*other.m_Groups))
    , m_TreeNilSlot(0)
    , m_TreeMulti(other.m_TreeMulti)
    , m_Count(other.m_Count)
{
}

// m_Owner is copied even on self-assignment. The old nodes are freed without deleting their
// ArchGroup values; only m_TreeCompare is copied (not m_TreeAllocator or m_TreeMulti).
// Retail: 0x06280d30
ArchGroupManager& ArchGroupManager::operator=(ArchGroupManager const& other)
{
    m_Owner = other.m_Owner;
    if (this != &other)
    {
        m_Groups->clear();
        m_TreeCompare = other.m_TreeCompare;
        *m_Groups = *other.m_Groups;
        m_Count = other.m_Count;
    }
    return *this;
}

// Retail: 0x062a1440
bool ArchGroupManager::Init(CEqObj* ownerObj)
{
    if (m_Owner == nullptr)
        m_Owner = ownerObj;
    return m_Owner != nullptr;
}

// Retail: 0x062a17f0
bool ArchGroupManager::AddNewArchGroup(ArchGroup* group)
{
    // No null test on group. A rejected group is not freed (it leaks, as in the original).
    unsigned short const groupID = group->GetID();
    if (m_Groups->find(groupID) != m_Groups->end())
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: CArchGroupList: Insertion failed: Group SUBOBJ_ID[%d] already on list",
              g_CArchGroupSource, 0xce, (unsigned)groupID);
        return false;
    }
    // m_Count is the map's size, kept in step.
    (*m_Groups)[groupID] = group;
    m_Count = (unsigned)m_Groups->size();
    return true;
}

// Retail: 0x062a1680
int ArchGroupManager::Clear()
{
    // Returns the old m_Count.
    int const oldCount = (int)m_Count;
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin(); it != m_Groups->end(); ++it)
    {
        ArchGroup* const group = it->second;
        if (group != nullptr)
            delete group;
    }
    m_Groups->clear();
    m_Count = 0;
    return oldCount;
}

// Retail: 0x062a17a0
int ArchGroupManager::NumLiving() const
{
    // Counts the groups that are neither STATE_KILLED nor STATE_DESTROYED.
    int livingCount = 0;
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = Traverse(traverser); group != nullptr; group = Traverse(traverser))
    {
        if (group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            ++livingCount;
    }
    return livingCount;
}

// Retail: 0x062a18b0
bool ArchGroupManager::DeleteArchGroup(unsigned short groupID)
{
    // Unlike DestroyDeadGroups, this deletes the group and erases its entry.
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->find(groupID);
    if (it == m_Groups->end())
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: CArchGroupList: Removal failed: Group SUBOBJ_ID[%d] not on list",
              g_CArchGroupSource, 0xe7, (unsigned)groupID);
        return false;
    }

    ArchGroup* const group = it->second;
    if (group != nullptr)
        delete group;
    m_Groups->erase(it);
    m_Count = (unsigned)m_Groups->size();
    return true;
}

// Retail: 0x062a1a50
bool ArchGroupManager::DestroyDeadGroups()
{
    // Values are dereferenced without a null test; the original's two state tests reduce to
    // m_State == STATE_KILLED.
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin(); it != m_Groups->end(); ++it)
    {
        if (it->second->m_State != ArchGroup::STATE_KILLED)
            continue;
        m_Owner->FlushAnimations();
        ArchGroup* const group = it->second;
        DestroyLowerGroups(*group);
        group->Destroy();
    }
    return true;
}

// Retail: 0x062a1960
bool ArchGroupManager::DestroyGroups(DamageList const& list, bool allowSeparation)
{
    // allowSeparation has no effect: in the original both of its branches pass the same value.
    (void)allowSeparation;

    for (std::list<DamageEntry>::const_iterator entryIt = list.Entries.begin(); entryIt != list.Entries.end(); ++entryIt)
    {
        if (!SubObjectID::IsArchGroupID(entryIt->SubObjID))
            continue;
        if (entryIt->Fate == DamageEntry::SubObjFate::NONE)
            continue;
        std::map<unsigned short, ArchGroup*>::iterator found = m_Groups->find(entryIt->SubObjID);
        if (found == m_Groups->end())
            continue;
        ArchGroup* const group = found->second;
        if (group == nullptr || group->m_State == ArchGroup::STATE_KILLED || group->m_State == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(entryIt->Fate);
    }

    // The same sweep as DestroyDeadGroups.
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin(); it != m_Groups->end(); ++it)
    {
        if (it->second->m_State != ArchGroup::STATE_KILLED)
            continue;
        m_Owner->FlushAnimations();
        ArchGroup* const group = it->second;
        DestroyLowerGroups(*group);
        group->Destroy();
    }
    return true;
}

// Retail: 0x062a1c10
void ArchGroupManager::DestroyDeadGroup(ArchGroup& group)
{
    DestroyLowerGroups(group);
    group.Destroy();
}

// Retail: 0x062a1ac0
void ArchGroupManager::DestroyLowerGroups(ArchGroup const& deadGroup)
{
    // Every other group under deadGroup's instance is either dead (recurse, then Destroy()) or
    // still alive, an "UnDead lower group" that is logged and deleted. Values are
    // dereferenced without a null test.
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin();
    while (it != m_Groups->end())
    {
        ArchGroup* const entry = it->second;
        if (deadGroup.GetID() != entry->GetID() && deadGroup.IsInstInGroup(entry->GetRootIndex()))
        {
            if (entry->m_State == ArchGroup::STATE_KILLED || entry->m_State == ArchGroup::STATE_DESTROYED)
            {
                DestroyLowerGroups(*entry);
                entry->Destroy();
            }
            else
            {
                char const* const entryName = entry->Name().Value;
                char const* const deadName = deadGroup.Name().Value;
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: DestroyLowerGroups(%s): Deleting UnDead lower group[%s].",
                      g_CArchGroupSource, 0x146, deadName, entryName);
                unsigned const entryID = entry->GetID();
                long const entryRoot = entry->GetRootIndex();
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Dead DUMP: Inst:%d\t ID:%d",
                      g_CArchGroupSource, 0x148, entryRoot, entryID);

                // The iterator steps back, the entry is deleted and erased, and the loop's
                // increment resumes after the erased node. As in the original, erasing the
                // first node skips everything up to the rightmost node: there the step back
                // yields the tree head, and the increment from it lands in the rightmost
                // node's subtree. Here the walk resumes at the rightmost node; the original
                // resumes at its left child when it has one, and when the erased first node
                // is the root it reads the freed node and reaches the rightmost node too.
                // deadGroup's own node keeps the map non-empty.
                bool const wasFirst = (it == m_Groups->begin());
                std::map<unsigned short, ArchGroup*>::iterator const erased = it;
                if (!wasFirst)
                    --it;
                if (entry != nullptr)
                    delete entry;
                m_Groups->erase(erased);
                m_Count = (unsigned)m_Groups->size();
                if (wasFirst)
                {
                    it = m_Groups->end();
                    --it;
                    continue;
                }
            }
        }
        ++it;
    }
}

// Retail: 0x062a1540
ArchGroup* ArchGroupManager::FindByID(unsigned short groupID)
{
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->find(groupID);
    if (it == m_Groups->end())
        return nullptr;
    return it->second;
}

ArchGroup const* ArchGroupManager::FindByID(unsigned short groupID) const
{
    return const_cast<ArchGroupManager*>(this)->FindByID(groupID);
}

// Retail: 0x06263bb0
int ArchGroupManager::Size() const
{
    return (int)m_Count;
}

// Retail: 0x062a1460
bool ArchGroupManager::IsOnMap(unsigned short groupID, bool checkDestroyed) const
{
    // With checkDestroyed, whether the group is destroyed (no null test).
    std::map<unsigned short, ArchGroup*>::const_iterator it = m_Groups->find(groupID);
    if (it == m_Groups->end())
        return false;
    if (checkDestroyed)
        return it->second->m_State == ArchGroup::STATE_DESTROYED;
    return true;
}

// Retail: 0x062a14e0
ArchGroup* ArchGroupManager::FindByName(CacheString const& name)
{
    // First living group whose interned name pointer matches. No null test on the
    // value.
    ArchGroup* result = nullptr;
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin();
         it != m_Groups->end() && result == nullptr; ++it)
    {
        ArchGroup* const group = it->second;
        if (group->Name().Value == name.Value && group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            result = group;
    }
    return result;
}

ArchGroup const* ArchGroupManager::FindByName(CacheString const& name) const
{
    return const_cast<ArchGroupManager*>(this)->FindByName(name);
}

// Retail: 0x06280ec0
ArchGrpTraverser::ArchGrpTraverser()
    : m_AtStart(true)
{
}

// Retail: 0x06280ed0
void ArchGrpTraverser::Restart()
{
    m_AtStart = true;
}

// Retail: 0x062a15a0
ArchGroup* ArchGroupManager::Traverse(ArchGrpTraverser& traverser)
{
    // The traverser keeps the current key and steps with upper_bound; the original keeps the
    // node and increments it, which differs only when that node is erased between calls (the
    // original then increments a freed node).
    if (!traverser.m_AtStart)
    {
        std::map<unsigned short, ArchGroup*>::iterator next = m_Groups->upper_bound(traverser.m_CurrentKey);
        if (next != m_Groups->end())
        {
            traverser.m_CurrentKey = next->first;
            return next->second;
        }
        traverser.m_AtStart = true;
    }
    else if (m_Count != 0)
    {
        traverser.m_AtStart = false;
        std::map<unsigned short, ArchGroup*>::iterator first = m_Groups->begin();
        traverser.m_CurrentKey = first->first;
        return first->second;
    }
    return nullptr;
}

// Forwards to the non-const overload.
// Retail: 0x062a15f0
ArchGroup const* ArchGroupManager::Traverse(ArchGrpTraverser& traverser) const
{
    return const_cast<ArchGroupManager*>(this)->Traverse(traverser);
}

// Retail: 0x062a1600
unsigned short ArchGroupManager::InstToSubObjID(long instIndex) const
{
    // The group holding instIndex at the smallest depth; the walk stops at depth 0.
    // No null test on the value.
    unsigned short result = SUBOBJ_ID_NONE;
    if (instIndex == -1)
        return result;

    int bestDepth = 0x7fff;
    for (std::map<unsigned short, ArchGroup*>::const_iterator it = m_Groups->begin();
         it != m_Groups->end() && bestDepth > 0; ++it)
    {
        ArchGroup const* const group = it->second;
        int const depth = group->InstDepthInGroup(instIndex);
        if (depth != -1 && depth < bestDepth)
        {
            bestDepth = depth;
            result = group->GetID();
        }
    }
    return result;
}

// Nothing in Common.dll reads it; it is exported because the original exports it.
int const ArchGroupManager::MAX_GROUP_DEPTH = 0x7FFF;
