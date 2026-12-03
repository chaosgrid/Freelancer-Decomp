// CArchGroup, CArchGroupManager and CArchGrpTraverser: the collision groups of an object.
//
// A CArchGroup is one destructible collision group of a CEqObj: its relative health, its fate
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

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const char g_CArchGroupSource[] = "E:\\FL\\Scratch\\Source\\Common\\CArchGroupManager.cpp";
}

ArchGroup::ArchGroup(Archetype::CollisionGroup const& groupArch, CEqObj* const ownerObj)
{
    m_Owner = ownerObj;
    m_Arch = &groupArch;
    m_HitPts = (float)groupArch.hitPts;
    m_Field10 = 1;
    m_State = STATE_ALIVE;
    m_Fate = 0;
    m_DestroyedObj = nullptr;
    // +0x20..+0x30; the padding +0x21..+0x23 is left alone.
    m_BoundsValid = false;
    m_BoundRadius = 0.0f;
    m_BoundCenter.x = 0.0f;
    m_BoundCenter.y = 0.0f;
    m_BoundCenter.z = 0.0f;

    // The root instance of the group: the child of the owner's instance named by Arch's "obj".
    m_RootIndex = FindChild(ownerObj->m_EngineInstanceID, groupArch.objName);

    LoadDamageObjs();
}

ArchGroup::~ArchGroup()
{
    // FUN_062a01e0. m_DestroyedObj is +0x1c.
    if (m_DestroyedObj != nullptr)
        m_DestroyedObj->Release();
    FreeDamageObjs();
}

void ArchGroup::LoadDamageObjs()
{
    // FUN_062a0e00. Parent list (Arch+0x40), then group list (Arch+0x4c). The list heads are
    // not tested (the CollisionGroup ctor always allocates them).
    std::vector<Archetype::DamageObjInfo>::const_iterator it = m_Arch->dmgObjs.m_Items->begin();
    for (; it != m_Arch->dmgObjs.m_Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->arch.m_ID);
        if (simple != nullptr)
            simple->Load();
    }
    for (it = m_Arch->groupDmgObjs.m_Items->begin(); it != m_Arch->groupDmgObjs.m_Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->arch.m_ID);
        if (simple != nullptr)
            simple->Load();
    }
}

void ArchGroup::FreeDamageObjs()
{
    // FUN_062a0e70
    std::vector<Archetype::DamageObjInfo>::const_iterator it = m_Arch->dmgObjs.m_Items->begin();
    for (; it != m_Arch->dmgObjs.m_Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->arch.m_ID);
        if (simple != nullptr)
            simple->Release();
    }
    for (it = m_Arch->groupDmgObjs.m_Items->begin(); it != m_Arch->groupDmgObjs.m_Items->end(); ++it)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(it->arch.m_ID);
        if (simple != nullptr)
            simple->Release();
    }
}

void ArchGroup::AttachDamageObjs(CObject* target, Archetype::DamageObjInfoList const& list) const
{
    // FUN_062a0c10. Retail tests neither the list head nor GetSimpleByName's result.
    std::vector<Archetype::DamageObjInfo>::const_iterator it = list.m_Items->begin();
    for (; it != list.m_Items->end(); ++it)
    {
        Archetype::DamageObjInfo const& info = *it;
        CacheString const& hpName = info.hardpoint;

        long handle = -1;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(target->m_EngineInstanceID, info.hardpoint.m_Value, handle, hpInfo))
            continue;
        if (m_Owner->IsDamagedObjAttached(hpName))
            continue;
        m_Owner->AttachingDamagedObj(hpName);

        Archetype::CRootArchetype* simple = Archetype::GetSimpleByName(info.arch);
        simple->Load();
        if (simple->m_Companion != nullptr)
            simple->m_Companion->Load(0);

        CObject* obj = CObject::Alloc(CObject::CLASS_OBJECT);
        simple->CreateInstance(obj);
        obj->Open(simple);

        HardpointKey childKey;
        childKey.name = "DpConnect";
        childKey.crc = DACOM_CRC::GetCRC32("DpConnect");
        HardpointKey parentKey;
        parentKey.name = info.hardpoint.m_Value;
        parentKey.crc = DACOM_CRC::GetCRC32(info.hardpoint.m_Value);
        if (DALib::g_Hardpoint->ConnectHardpoints(handle, &parentKey,
                                                obj->m_EngineInstanceID, &childKey) == 0)
        {
            DALib::g_Engine->UpdateInstance(obj->m_EngineInstanceID, 0, nullptr);

            PhySys::CreateParms phy;
            phy.mass = simple->m_Mass;
            phy.linearDamping = PhySys::g_DefaultLinearDamping;
            phy.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
            phy.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
            phy.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
            phy.systemID = m_Owner->m_PhysicsSystemID;
            phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
            phy.physicalUnmoveable = 0;
            phy.enableCollisions = 1;
            phy.hasInertia = 0;
            phy.inertia.x = 0.0f;
            phy.inertia.y = 0.0f;
            phy.inertia.z = 0.0f;
            strcpy(phy.name, PhySys::GetCollisionGroup(target));
            PhySys::BuildIVPReal(obj, phy);
            PhySys::Attach(target, obj);
        }
        simple->Release();
    }
}

void ArchGroup::SetRelativeHealth(float frac)
{
    // FUN_062a0270. The int max is exact on the x87; one rounding to float.
    m_HitPts = (float)((double)m_Arch->hitPts * frac);
}

double ArchGroup::GetRelativeHealth() const
{
    // FUN_062a0260. No zero test (a zero max gives inf or NaN); returned unrounded in ST0.
    return (double)m_HitPts / m_Arch->hitPts;
}

void ArchGroup::Kill(DamageEntry::SubObjFate fateValue)
{
    m_State = STATE_KILLED;
    m_Fate = (int)fateValue;
}

DamageEntry::SubObjFate ArchGroup::GetFate() const
{
    // FUN_062a0160. Fate is an int because Destroy also tests 4 and 5, which SubObjFate does
    // not name.
    return (DamageEntry::SubObjFate)m_Fate;
}

void ArchGroup::Destroy()
{
    // FUN_062a0450. Only a separable group (Arch+0x14) still on a live root instance does
    // anything beyond State = STATE_DESTROYED.
    if (m_Arch->separable && m_RootIndex != -1)
    {
        AttachDamageObjs(m_Owner, ParentDamageObjs());                      // Arch+0x40
        // IEngine +0xd4; the result is not used.
        (void)DALib::g_Engine->GetInstanceParent(m_RootIndex);

        if (m_Fate == 2)
        {
            // Impulses scaled by Arch+0x18 / Arch+0x1c (float products).
            Vector parentPush;
            Vector childPush;
            Vector point;
            ComputeExplosiveImpulses(m_RootIndex, parentPush, childPush, point);
            parentPush.x = parentPush.x * m_Arch->parentImpulse;
            parentPush.y = parentPush.y * m_Arch->parentImpulse;
            parentPush.z = parentPush.z * m_Arch->parentImpulse;
            childPush.x = childPush.x * m_Arch->childImpulse;
            childPush.y = childPush.y * m_Arch->childImpulse;
            childPush.z = childPush.z * m_Arch->childImpulse;

            // Retail stores the default dampings first and then overwrites them with zeros.
            // Name is itoa(Owner->Id) in radix 0x18 (sic).
            PhySys::DetachParms parms;
            parms.linearDamping = 0.0f;
            parms.angularDamping.x = 0.0f;
            parms.angularDamping.y = 0.0f;
            parms.angularDamping.z = 0.0f;
            parms.name[0] = '\0';
            parms.mass = m_Arch->mass;
            parms.hasInertia = 0;
            parms.inertia.x = 0.0f;
            parms.inertia.y = 0.0f;
            parms.inertia.z = 0.0f;
            if (m_Arch->hasRotationInertia)
            {
                parms.inertia.x = m_Arch->rotationInertiaX;
                parms.inertia.y = m_Arch->rotationInertiaY;
                parms.inertia.z = m_Arch->rotationInertiaZ;
                parms.hasInertia = 1;
            }
            _itoa((int)m_Owner->m_ID, parms.name, 0x18);

            // FUN_0628a050 splits the group's instance off into a debris object.
            m_DestroyedObj = DetachInstance(m_RootIndex, parms);
            if (m_DestroyedObj != nullptr)
            {
                AttachDamageObjs(m_DestroyedObj, GroupDamageObjs());         // Arch+0x4c
                if (m_DestroyedObj->m_BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_DestroyedObj, childPush, point);
                if (m_Owner->m_BodyPtr != nullptr)
                    PhySys::AddImpulseAtPoint(m_Owner, parentPush, point);
                m_Owner->Notify(INotify::ARCH_GROUP_SEPARATED, this);
            }
        }
        else if (m_Fate == 3 || m_Fate == 4 || m_Fate == 5)
        {
            m_Owner->Notify(INotify::ARCH_GROUP_DETACHED_IN_PLACE, this);
            DetachInstanceInPlace(m_RootIndex);
        }
        m_RootIndex = -1;
    }
    m_State = STATE_DESTROYED;
}

bool ArchGroup::IsDead() const
{
    // FUN_062a0130. Killed (2) or destroyed (3).
    return m_State == STATE_KILLED || m_State == STATE_DESTROYED;
}

bool ArchGroup::IsDestroyed() const
{
    // FUN_062a0150
    return m_State == STATE_DESTROYED;
}

void ArchGroup::GetCollisionGroupDesc(CollisionGroupDesc& out) const
{
    // FUN_062a0280. Extended-precision divide, one rounding. No null test.
    out.id = m_Arch->id;
    out.health = (float)((double)m_HitPts / m_Arch->hitPts);
}

CacheString const& ArchGroup::Name() const
{
    // FUN_062a06b0. CollisionGroup's "obj" CacheString at +0x08. No null check on Arch.
    return *reinterpret_cast<CacheString const*>(&m_Arch->objName);
}

unsigned short ArchGroup::GetID() const
{
    // FUN_062a0120
    return m_Arch->id;
}

long ArchGroup::GetRootIndex() const
{
    // FUN_062a02a0
    if (m_State == STATE_DESTROYED)
        return -1;
    return m_RootIndex;
}

bool ArchGroup::IsInstInGroup(long instIndex) const
{
    // FUN_062a02b0
    if (m_State == STATE_DESTROYED)
        return false;
    return IsDescendant(m_RootIndex, instIndex);
}

bool ArchGroup::GetVelocity(Vector& out) const
{
    // FUN_062a0300. The velocity of the CObject riding on the root instance; no null test of
    // the user data.
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (m_State == STATE_DESTROYED || m_RootIndex == -1)
        return false;
    out = PhySys::GetVelocity(static_cast<CObject const*>(DALib::g_Engine->GetInstanceUserData(m_RootIndex)));
    return true;
}

namespace
{
    // The 16-byte element GetBoundingSphere collects (vector insert FUN_062a0ee0).
    struct ArchGroupChildSphere
    {
        Vector center;
        float radius;
    };

    static_assert(sizeof(ArchGroupChildSphere) == 0x10, "CArchGroup child-sphere element stride 0x10");
}

void ArchGroup::GetBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // FUN_062a07a0. An AABB in the root's
    // parent frame over the root's and every group descendant's extent sphere; its midpoint is
    // the centre, half its widest span the first radius, which then grows to cover the root
    // sphere and every child sphere. The centre is returned in the root's local frame. Terms
    // retail keeps on the FPU stack are double; each float store is a rounding.

    // A destroyed group enumerates from the invalid handle.
    long const rootInst = (m_State == STATE_DESTROYED) ? -1 : m_RootIndex;

    // Retail does not pre-set the outputs; every GetExtra path writes both.
    float rootExtent = 0.0f;
    Vector rootLocal = { 0.0f, 0.0f, 0.0f };
    DALib::g_Engine->GetInstanceExtent(rootInst, 1, &rootExtent, &rootLocal);

    // The root transform is copied; the tail reuses the copy.
    Transform const rootXform =
        *DALib::g_Engine->GetInstanceTransform(rootInst);
    CI3DMathEngine* const math = Acquire3DMathEngine();

    Vector rootCenter;
    math->TransformXform(rootCenter, rootXform, rootLocal);   // slot +0x28

    float minX = (float)((double)rootCenter.x - rootExtent);
    float maxX = (float)((double)rootCenter.x + rootExtent);
    float minY = (float)((double)rootCenter.y - rootExtent);
    float maxY = (float)((double)rootCenter.y + rootExtent);
    float minZ = (float)((double)rootCenter.z - rootExtent);
    float maxZ = (float)((double)rootCenter.z + rootExtent);

    std::vector<ArchGroupChildSphere> childSpheres;

    for (long child = DALib::g_Engine->GetRelatedInstance(rootInst, 0,
                                                              INVALID_INSTANCE_INDEX);
         child != -1;
         child = DALib::g_Engine->GetRelatedInstance(rootInst, 0, child))
    {
        // Only instances the owner maps to this group (16-bit compare).
        if (m_Owner->InstToSubobjID(child) != m_Arch->id)
            continue;

        // The radius output is pre-zeroed, the centre output is not.
        float childExtent = 0.0f;
        Vector childLocal;
        DALib::g_Engine->GetInstanceExtent(child, 1, &childExtent, &childLocal);

        Transform const* const childXform =
            DALib::g_Engine->GetInstanceTransform(child);
        Vector childCenter;
        math->TransformXform(childCenter, *childXform, childLocal);

        ArchGroupChildSphere entry;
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

    // 0.5f is DAT_0639c13c. Retail keeps the X/Y sums unrounded but rounds the Z sum to float
    // before halving it.
    outCenter.x = (float)(((double)maxX + minX) * 0.5);
    outCenter.y = (float)(((double)maxY + minY) * 0.5);
    float const sumZ = (float)((double)maxZ + minZ);
    outCenter.z = (float)((double)sumZ * 0.5);

    // SpanX stays unrounded, SpanY and SpanZ are rounded; NaN takes the later span. The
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
    std::vector<ArchGroupChildSphere>::const_iterator it = childSpheres.begin();
    for (; it != childSpheres.end(); ++it)
    {
        double const dx = (double)it->center.x - outCenter.x;
        double const dy = (double)it->center.y - outCenter.y;
        double const dz = (double)it->center.z - outCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + it->radius;
        if (reach > outRadius)
            outRadius = (float)reach;
    }

    // InverseTransform (slot +0x3c) into the root's local frame; the radius is not transformed.
    Vector const parentCenter = { outCenter.x, outCenter.y, outCenter.z };
    Vector localCenter;
    math->InverseTransform(localCenter, rootXform, parentCenter);
    outCenter.x = localCenter.x;
    outCenter.y = localCenter.y;
    outCenter.z = localCenter.z;
}

bool ArchGroup::GetCenterOfMass(Vector& out) const
{
    // FUN_062a0360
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
    // transform (IEngine +0xa0, math singleton DAT_063fc26c slot +0x28). No null tests.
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

bool ArchGroup::GetRadius(float& out) const
{
    // FUN_062a0400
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

int ArchGroup::InstDepthInGroup(long instIndex) const
{
    // FUN_062a0690
    if (m_State == STATE_DESTROYED)
        return -1;
    return Hierarchy::GetDepth(m_RootIndex, instIndex);
}

double ArchGroup::GetMaxHitPoints() const
{
    // FUN_062a0200. The int is returned exactly in ST0.
    return m_Arch->hitPts;
}

float ArchGroup::GetHitPoints() const
{
    return m_HitPts;
}

void ArchGroup::SetHitPoints(float newHitPts)
{
    // FUN_062a0210. Notifies (CEqObj vtable +0xc8) only on a strict decrease to a positive
    // value; unordered does not notify.
    float const oldHitPts = m_HitPts;
    m_HitPts = newHitPts;
    if (newHitPts > 0.0f && newHitPts < oldHitPts)
        m_Owner->Notify(INotify::ARCH_GROUP_DAMAGED, this);
}

unsigned ArchGroup::GetCollisionGroupType() const
{
    // FUN_062a06c0
    return m_Arch->type;
}

// FUN_062a02f0
CObject* ArchGroup::RetreiveDestroyedObj()
{
    CObject* obj = m_DestroyedObj;
    m_DestroyedObj = nullptr;
    return obj;
}

// The CArchGroup accessors .text:062a06d0..062a0796 are all `MOV EAX,[this+4]` (Arch) and one
// load or LEA off it, without a null test.

// .text:062a06d0: byte [Arch+0x14].
bool ArchGroup::Separable() const
{
    return m_Arch->separable;
}

// .text:062a06e0: byte [Arch+0x15].
bool ArchGroup::DestroysParent() const
{
    return m_Arch->destroyParent;
}

// .text:062a06f0: byte [Arch+0x16].
bool ArchGroup::IsRootHealthProxy() const
{
    return m_Arch->rootHealthProxy;
}

// .text:062a0710: LEA [Arch+0x38].
IDString const& ArchGroup::DebrisTypeName() const
{
    return m_Arch->debrisType;
}

// .text:062a0720: FLD [Arch+0x18].
float ArchGroup::ExplosionParentImpulse() const
{
    return m_Arch->parentImpulse;
}

// .text:062a0730: FLD [Arch+0x1c].
float ArchGroup::ExplosionGroupImpulse() const
{
    return m_Arch->childImpulse;
}

// .text:062a0770: [Arch+0x64].
unsigned ArchGroup::LinkedEquipmentType() const
{
    return m_Arch->linkedEquipType;
}

// .text:062a0780: FLD [Arch+0x68].
float ArchGroup::LinkedEquipmentDamage() const
{
    return m_Arch->linkedEquipHealth;
}

// .text:062a0790: FLD [Arch+0x3c].
float ArchGroup::ExplosionResistance() const
{
    return m_Arch->explosionResistance;
}

Archetype::DamageObjInfoList const& ArchGroup::ParentDamageObjs() const
{
    // .text:062a0740: LEA [Arch+0x40].
    return m_Arch->dmgObjs;
}

Archetype::DamageObjInfoList const& ArchGroup::GroupDamageObjs() const
{
    // .text:062a0750: LEA [Arch+0x4c].
    return m_Arch->groupDmgObjs;
}

Archetype::FuseIgnitionList const& ArchGroup::FuseIgnitions() const
{
    // .text:062a0760: LEA [Arch+0x58].
    return m_Arch->fuses;
}

// .text:062a0700: LEA [Arch+0x34].
IDString const& ArchGroup::ExplosionTypeName() const
{
    return m_Arch->separationExplosion;
}

ArchGroupManager::ArchGroupManager()
    : m_Owner(nullptr)
    , m_TreeAllocator(0)
    , m_TreeCompare(0)
    , m_Groups(nullptr)
    , m_TreeNilSlot(0)
    , m_TreeMulti(false)
    , m_Count(0)
{
    // FUN_06280b60. Deviation: retail stores uninitialised stack bytes into +0x04/+0x05.
    m_Groups = new std::map<unsigned short, ArchGroup*>();
}

ArchGroupManager::~ArchGroupManager()
{
    // FUN_062a1230. Clear()'s steps, a warning when the saved Count (+0x14) was nonzero, then
    // the map's own destructor (`delete Groups` here).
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

// FUN_06280bd0. The CArchGroup* values are copied shallowly.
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

// FUN_06280d30. Owner is copied even on self-assignment. The old nodes are freed without
// deleting their CArchGroup values; only the key_compare byte is copied (not the allocator
// byte or _Multi).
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

bool ArchGroupManager::Init(CEqObj* ownerObj)
{
    if (m_Owner == nullptr)
        m_Owner = ownerObj;
    return m_Owner != nullptr;
}

bool ArchGroupManager::AddNewArchGroup(ArchGroup* group)
{
    // FUN_062a17f0. No null test on Group. A rejected group is not freed (it leaks, as in
    // retail).
    unsigned short const groupID = group->GetID();
    if (m_Groups->find(groupID) != m_Groups->end())
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: CArchGroupList: Insertion failed: Group SUBOBJ_ID[%d] already on list",
              g_CArchGroupSource, 0xce, (unsigned)groupID);
        return false;
    }
    // Retail's Count (+0x14) is the map's own size; the port keeps it in step.
    (*m_Groups)[groupID] = group;
    m_Count = (unsigned)m_Groups->size();
    return true;
}

int ArchGroupManager::Clear()
{
    // FUN_062a1680. Returns the old Count.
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

int ArchGroupManager::NumLiving() const
{
    // FUN_062a17a0. Groups not Killed (2) or Destroyed (3).
    int livingCount = 0;
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = Traverse(traverser); group != nullptr; group = Traverse(traverser))
    {
        if (group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            ++livingCount;
    }
    return livingCount;
}

bool ArchGroupManager::DeleteArchGroup(unsigned short groupID)
{
    // FUN_062a18b0. Unlike DestroyDeadGroups, this deletes the group and erases its entry.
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

bool ArchGroupManager::DestroyDeadGroups()
{
    // FUN_062a1a50. Values are dereferenced without a null test; retail's two state tests
    // reduce to State == STATE_KILLED. flush_animations is CEqObj vtable +0xcc.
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

bool ArchGroupManager::DestroyGroups(DamageList const& list, bool param2)
{
    // FUN_062a1960. Param2 selects between two pushes of the same value, so it has no effect.
    (void)param2;

    for (std::list<DamageEntry>::const_iterator entryIt = list.m_Entries.begin(); entryIt != list.m_Entries.end(); ++entryIt)
    {
        if (!SubObjectID::IsArchGroupID(entryIt->m_SubObjID))
            continue;
        if (entryIt->m_Fate == DamageEntry::SubObjFate::NONE)
            continue;
        std::map<unsigned short, ArchGroup*>::iterator found = m_Groups->find(entryIt->m_SubObjID);
        if (found == m_Groups->end())
            continue;
        ArchGroup* const group = found->second;
        if (group == nullptr || group->m_State == ArchGroup::STATE_KILLED || group->m_State == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(entryIt->m_Fate);
    }

    // DestroyDeadGroups, inlined.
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

void ArchGroupManager::DestroyDeadGroup(ArchGroup& group)
{
    // FUN_062a1c10
    DestroyLowerGroups(group);
    group.Destroy();
}

void ArchGroupManager::DestroyLowerGroups(ArchGroup const& deadGroup)
{
    // FUN_062a1ac0. Every other group under DeadGroup's instance is either dead (recurse, then
    // Destroy()) or still alive, an "UnDead lower group" that retail logs and deletes. Values
    // are dereferenced without a null test.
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
                char const* const entryName = entry->Name().m_Value;
                char const* const deadName = deadGroup.Name().m_Value;
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: DestroyLowerGroups(%s): Deleting UnDead lower group[%s].",
                      g_CArchGroupSource, 0x146, deadName, entryName);
                unsigned const entryID = entry->GetID();
                long const entryRoot = entry->GetRootIndex();
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Dead DUMP: Inst:%d\t ID:%d",
                      g_CArchGroupSource, 0x148, entryRoot, entryID);

                // Retail decrements the iterator (_Dec), deletes and erases, then the loop's
                // _Inc resumes after the erased node. Retail quirk kept: when the erased node
                // was the first one, _Dec yields the head and _Inc from it lands in the
                // rightmost node's subtree, skipping everything in between. The port resumes
                // at the rightmost node; retail resumes at its left child when it has one
                // (not visible through std::map). If the erased first node is the root, retail
                // reads the freed node (UB) and reaches the rightmost node too. DeadGroup's
                // own node keeps the map non-empty.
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

ArchGroup* ArchGroupManager::FindByID(unsigned short groupID)
{
    // FUN_062a1540 (serves both overloads)
    std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->find(groupID);
    if (it == m_Groups->end())
        return nullptr;
    return it->second;
}

ArchGroup const* ArchGroupManager::FindByID(unsigned short groupID) const
{
    return const_cast<ArchGroupManager*>(this)->FindByID(groupID);
}

int ArchGroupManager::Size() const
{
    // FUN_06263bb0 (ICF fold)
    return (int)m_Count;
}

bool ArchGroupManager::IsOnMap(unsigned short groupID, bool checkDestroyed) const
{
    // FUN_062a1460. With CheckDestroyed, whether the group is Destroyed (no null test).
    std::map<unsigned short, ArchGroup*>::const_iterator it = m_Groups->find(groupID);
    if (it == m_Groups->end())
        return false;
    if (checkDestroyed)
        return it->second->m_State == ArchGroup::STATE_DESTROYED;
    return true;
}

ArchGroup* ArchGroupManager::FindByName(CacheString const& name)
{
    // FUN_062a14e0. First living group whose interned name pointer matches. No null test on the
    // value.
    ArchGroup* result = nullptr;
    for (std::map<unsigned short, ArchGroup*>::iterator it = m_Groups->begin();
         it != m_Groups->end() && result == nullptr; ++it)
    {
        ArchGroup* const group = it->second;
        if (group->Name().m_Value == name.m_Value && group->m_State != ArchGroup::STATE_KILLED && group->m_State != ArchGroup::STATE_DESTROYED)
            result = group;
    }
    return result;
}

ArchGroup const* ArchGroupManager::FindByName(CacheString const& name) const
{
    return const_cast<ArchGroupManager*>(this)->FindByName(name);
}

// FUN_06280ec0
ArchGrpTraverser::ArchGrpTraverser()
    : m_AtStart(true)
{
}

// FUN_06280ed0
void ArchGrpTraverser::Restart()
{
    m_AtStart = true;
}

ArchGroup* ArchGroupManager::Traverse(ArchGrpTraverser& traverser)
{
    // FUN_062a15a0. Deviation: the port keeps the current key and steps with upper_bound;
    // retail keeps the node and increments it, which differs only if that node was erased
    // between calls (retail then increments a freed node).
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

// FUN_062a15f0, a JMP thunk to the non-const overload.
ArchGroup const* ArchGroupManager::Traverse(ArchGrpTraverser& traverser) const
{
    return const_cast<ArchGroupManager*>(this)->Traverse(traverser);
}

unsigned short ArchGroupManager::InstToSubObjID(long instIndex) const
{
    // FUN_062a1600. The group holding InstIndex at the smallest depth; the walk stops at depth 0.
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

// Export ordinal 1835, .rdata 0x0639d9dc. Never read in Common.dll; exported for symbol parity.
int const ArchGroupManager::MAX_GROUP_DEPTH = 0x7FFF;
