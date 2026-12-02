// GameObject, the base of Server.dll's IObjRW wrappers: destroy and destroy notification,
// entering and leaving a star system, collisions and damage (invincibility, damage lists),
// relative health, formation and follow leaders, and the request entry points (thrusters, cruise,
// tradelane, targeting, items) that EqObj and Ship override.
//
// The class is declared in server_gameobject.h.
//
// Retail: Server.dll, class GameObject.

#include "../../include/server_gameobject.h"
#include "../../include/server_sysdb.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "../../include/common_misc.h"    // SUBOBJ_ID_NONE (Ship::AllocateEquipID)
#include "../../include/common_cequip.h"  // CEquipTraverser / CEquip (GetDamageList)
#include "../../include/server_createinfo.h" // Server_Acquire3DMathEngine (DAT_06d8d71c)
#include "../../include/x86math.h"          // CI3DMathEngine::MatrixToQuaternion
#include "../../include/common_physys.h"   // PhySys::RCBegin/RCEnd, Collision::CalcCollisionDamage
#include <cmath>
#include <windows.h>
#include "../../include/rpc_iclient.h"   // IClient (Ship::RequestReturned / set_formation_*)
#include "../../include/DALib.h"         // DALib::g_Engine (Ship::create / Solar::create, IEngine +0x6c)
#include "../../include/common_ini.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "../../include/server_pub.h"           // Players, Server_BroadcastGroupControl (EqObj::destroy)
#include "../server_internal.h"

// ---------------------------------------------------------------------------
// GameObject
// ---------------------------------------------------------------------------

// .text:06cee360. The IObjRW / IObjInspectImpl prefix is built by the base
// initialiser; this sets GameObject's own state: m_MarkedByPlayers (+0x14),
// m_LastDamageTime (+0x20) = 0, m_OwnerSystem (+0x28) = 0, Invincibilities (+0x2c),
// +0x38 / +0x39 = 0, +0x3c = 1.0f, m_Destroyed (+0x40) / m_InDamageCallback
// (+0x41) = 0, m_PendingDamage (+0x44) with Cause (+0x54) = 0x18.
CSrvGameObject::CSrvGameObject()
    : m_LastDamageTime(0.0)
    , m_Invincible(0)
    , m_InvincibleFlag(0)
    , m_MaxHPLoss(1.0f)
    , m_Destroyed(0)
    , m_InDamageCallback(0)
    , m_OwnerSystem(nullptr)
{
    m_PendingDamage.m_Cause = DamageCause::PENDING;
}

// FUN_06cee4a0, entered with ECX on the CBase sub-object at +0x0c (the scalar
// deleting destructor FUN_06cee470 is the CBase vtable's slot 0, .rdata:06d65764).
// Retail: advise(false), then CObject::Release on CBase::Object with no null test.
// The reference released is the one the wrapper took when bound: CObject::Alloc
// returns a count of 1 and CObject::Find adds one, so create() and find() both
// leave the wrapper owning exactly one reference that only this destructor gives
// back. The compiler then destroys m_PendingDamage (+0x44), Invincibilities (+0x2c)
// and m_MarkedByPlayers (+0x14) and the bases in the same order as retail.
CSrvGameObject::~CSrvGameObject()
{
    Advise(false);
    m_Object->Release();
}

// +0x158 -- .text:06cee630
bool CSrvGameObject::Destroy(int kind, unsigned int objID)
{
    // No null test on the guarded CSimple in retail.
    Csimple()->SetHitPts(0.0f);

    // FUN_06d0b160 (StarSystem::OnObjectDestroyed). Only Kind is passed on;
    // ObjId is unused. m_OwnerSystem is not null-tested.
    m_OwnerSystem->OnObjectDestroyed(this, kind);
    (void)objID;

    DestroyNotify();   // own vtable +0x15c
    return true;
}

// +0x15c -- .text:06cee670
void CSrvGameObject::DestroyNotify()
{
    m_Destroyed = 1;

    // In single player an object owned by a player (CSimple+0xb4) stays
    // connected. The guarded CSimple is read without a null test.
    if (SinglePlayer())
    {
        if (Csimple()->m_OwnerPlayer != 0)
            return;
    }

    // CSimple::disconnect (CObject vt +0x94) with m_OwnerSystem as the IObjDB*;
    // no null test on either.
    Csimple()->Disconnect(m_OwnerSystem);
}

// +0x160 -- .text:06cee6d0
bool CSrvGameObject::IsDestroyed() const
{
    return m_Destroyed != 0;
}

// ---------------------------------------------------------------------------
// GameObject's extension slots +0x170 .. +0x1b8 (declaration order == retail
// slot order, see server_gameobject.h).
// ---------------------------------------------------------------------------

// +0x170 -- .text:06cee6e0.
void CSrvGameObject::EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms)
{
    m_OwnerSystem = sys;

    // Uses the raw CBase Object (no class guard).
    if (parms != nullptr)
        m_Object->RemakePhysical(*parms, 0.0f);

    // Outside single player a player-owned object is put under remote
    // correction. The owner test reads the guarded CSimple without a null test.
    if (!SinglePlayer() && Csimple()->m_OwnerPlayer != 0)
    {
        Quaternion orientation;
        Server_MathEngine()->MatrixToQuaternion(orientation, m_Object->m_Orientation);

        // Angular velocity is fetched before velocity, both from the raw Object.
        CSimple* const simple = Csimple();
        Vector const angularVelocity = m_Object->GetAngularVelocity();
        Vector const velocity = m_Object->GetVelocity();
        PhySys::RCBegin(simple, m_Object->m_WorldPosition, velocity, orientation, angularVelocity);
    }

    // connect(Sys) unless a player's object in single player. Retail's
    // null-guard arm calls through a null pointer; there is no extra test.
    if (SinglePlayer() && Csimple()->m_OwnerPlayer != 0)
        return;
    Csimple()->Connect(sys);
}

// +0x174 -- .text:06cee810.
void CSrvGameObject::LeaveSystem(PhySys::CreateParms* outParms)
{
    // Every physics read below goes through the raw Object (no guard).
    CObject* const raw = m_Object;

    // FUN_06d0cfa0: every ship and solar of the system hears that this object
    // is leaving (their +0x178).
    m_OwnerSystem->NotifyObjectLeft(Csimple()->m_ID);

    if (!SinglePlayer() && Csimple()->m_OwnerPlayer != 0)
        PhySys::RCEnd(Csimple());

    // The caller's CreateParms, from the live body.
    if (outParms != nullptr)
    {
        outParms->mass = raw->GetMass();
        outParms->hasInertia = 1;
        // m_BodyPtr (+0x54) picks the IVP moment of inertia or a zero vector.
        Vector inertia;
        if (raw->m_BodyPtr != nullptr)
            inertia = PhySys::GetMomentOfInertia(raw);
        else
        {
            inertia = {0.0f, 0.0f, 0.0f};
        }
        outParms->inertia = inertia;
        outParms->enableCollisions = PhySys::GetCollisionState(raw) ? 1 : 0;
        PhySys::GetDamping(raw, outParms->linearDamping,
                           outParms->angularDamping);
        // Unbounded byte copy of the collision group name into +0x1e, terminator
        // included (retail's inlined strcpy).
        char const* src = PhySys::GetCollisionGroup(raw);
        char* dst = outParms->name;
        char ch;
        do
        {
            ch = *src++;
            *dst++ = ch;
        } while (ch != 0);
    }

    raw->UnmakePhysical();

    // disconnect unless a player's object in single player; m_OwnerSystem is
    // cleared either way.
    if (!(SinglePlayer() && Csimple()->m_OwnerPlayer != 0))
        Csimple()->Disconnect(m_OwnerSystem);
    m_OwnerSystem = nullptr;
}

// +0x178 -- .text:06cee980.
void CSrvGameObject::OnObjectLeftSystem(unsigned int objID)
{
    // Only a CEqObj (class mask 0x103) does anything.
    CObject* const obj = m_Object;
    if (obj == nullptr)
        return;
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* const behavior = static_cast<CEqObj*>(obj)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    // IBehaviorManager vt slot 0 (Common LAB_062d3f90, the notification
    // switch); event type 3 is "an object left the system".
    BehaviorLeftSystemEvent payload;
    payload.gateID = 0;
    payload.gateType = 0;
    payload.shipID = objID;
    BehaviorManagerEvent event;
    event.type = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
    event.data = &payload;
    behavior->OnEvent(&event);
}

// FUN_06cee9e0. The float argument is ignored.
bool CSrvGameObject::Update(float dt)
{
    (void)dt;
    return !IsDestroyed();
}

// +0x1a4 -- .text:06cee9f0.
void CSrvGameObject::OnCollision(CollisionEvent const& hit)
{
    // Nothing for an id-less partner or a player-owned partner (its CSimple
    // read without a null test).
    if (hit.other->GetID() == 0)
        return;
    if (hit.other->Csimple()->m_OwnerPlayer != 0)
        return;

    // The partner's velocity is fetched first.
    Vector const otherVelocity = hit.other->GetVelocity();
    Vector const ownVelocity = GetVelocity();
    float const rx = ownVelocity.x - otherVelocity.x;
    float const ry = ownVelocity.y - otherVelocity.y;
    float const rz = ownVelocity.z - otherVelocity.z;

    float const ownMass = GetMass();
    float const otherMass = hit.other->GetMass();
    // Squares, sum and FSQRT stay on the x87 stack; one rounding to float.
    float const speed = (float)sqrt(((double)rx * rx
                                                 + (double)rz * rz)
                                                + (double)ry * ry);
    float const amount = Collision::CalcCollisionDamage(speed, otherMass, ownMass);

    // The record FUN_06d0d730 reads.
    CollisionDamageInfo record;
    record.sourceID = GetID();
    record.sourceSubObjID = hit.subObjID;
    record.targetID = hit.other->GetID();
    record.targetSubObjID = hit.otherSubObjID;
    record.Pad0e = 0;
    record.damage = amount;
    m_OwnerSystem->CollisionDamage(record, hit.other);
}

// +0x17c -- .text:06ceeb00.
void CSrvGameObject::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    if (hit.subObjID == SUBOBJ_ID_ROOT || hit.subObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.damage, damage);
}

// +0x180 -- .text:06ceeb40.
void CSrvGameObject::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.subObjID == SUBOBJ_ID_ROOT || hit.subObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.munition->m_HullDamage, damage);     // Munition+0x80
}

// +0x184 -- .text:06ceeb80.
void CSrvGameObject::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    // Inner bands are the squares of 2/3 and 1/3 of the radius
    // (DAT_06d655d4 = 4/9, DAT_06d655d0 = 1/9).
    float const radius = blast.explosion->m_Radius;
    float const radius2 = radius * radius;
    float const band2 = radius2 * (4.0f / 9.0f);
    float const band3 = radius2 * (1.0f / 9.0f);

    Vector center;
    float const objRadius = m_Object->GetPhysicalRadiusR(center);

    // The differences and the result never leave the x87 stack, so they are
    // doubles here; retail's summation order is kept.
    double const dx = (double)blast.position.x - center.x;
    double const dy = (double)blast.position.y - center.y;
    double const dz = (double)blast.position.z - center.z;
    double dist2 = ((dz * dz + dx * dx) + dy * dy) - (double)objRadius * objRadius;
    if (!(dist2 > 0.0))
        dist2 = 0.0;

    // Each band is a strict "<" (>= and unordered skip).
    int factor;
    if (dist2 < band3)
        factor = 3;
    else if (dist2 < band2)
        factor = 2;
    else if (dist2 < radius2)
        factor = 1;
    else
        return;

    // 1/3f is DAT_06d655cc; ExplosionResistance is Root+0x28. One rounding to
    // float at the end.
    float const resistance = m_Object->GetArchetype()->m_ExplosionResistance;
    float const amount = (float)(
        (((double)factor * (1.0f / 3.0f)) * blast.explosion->m_HullDamage) * resistance);
    DamageHull(amount, damage);
}

// +0x1b0 -- .text:06ceec90.
bool CSrvGameObject::DamageHull(float amount, DamageList& damage)
{
    if (amount == 0.0f)
        return false;

    // What the list already says, else the hull.
    float current = damage.GetHitPtsLeft(SUBOBJ_ID_ROOT);
    if (current < 0.0f)
        current = Csimple()->GetHitPts();

    float newHitPts = current;
    if (amount > 0.0f)
    {
        float const left = current - amount;
        newHitPts = (left > 0.0f) ? left : 0.0f;
    }
    else if (amount < 0.0f)
    {
        // Retail quirk: a negative amount zeroes the hull.
        newHitPts = 0.0f;
    }

    // Invincibility floor: the hull may not go below (1 - MaxHpLoss) of
    // its maximum. Already below it -> unchanged; crossing it -> clamped onto it.
    if (IsDamageBlocked(damage))
    {
        // Max and Floor are stored floats; 1/Max stays on the x87 stack for both
        // products, so it is a double here.
        float const maxHitPts = Csimple()->GetMaxHitPts();
        float const floor = 1.0f - GetMaxHPLoss();
        double const invMax = 1.0 / (double)maxHitPts;
        if (current * invMax < floor)
            newHitPts = current;
        else if (newHitPts * invMax < floor)
            newHitPts = floor * maxHitPts;
    }

    if (newHitPts == current)
        return false;

    damage.AddDamageEntry(SUBOBJ_ID_ROOT, newHitPts, DamageEntry::SubObjFate::NONE);
    if (newHitPts <= 0.0f)
    {
        damage.m_Destroyed = true;
        return true;
    }
    return false;
}

CSimple* CSrvGameObject::Csimple() const
{
    return static_cast<CSimple*>(Cobj());
}

unsigned char CSrvGameObject::GetInvincibleFlag() const
{
    return m_InvincibleFlag;
}

unsigned char CSrvGameObject::IsInvincible() const
{
    return m_Invincible;
}

float CSrvGameObject::GetMaxHPLoss() const
{
    return m_MaxHPLoss;
}

// ---------------------------------------------------------------------------
// Retail slot +0x1a8: a DamageList of every sub-object whose relative health is
// below StatusCeiling.
//
// FUN_06ceee20 is the base body that ten of the thirteen wrapper classes carry
// unchanged; EqObj, Ship and Solar override it with .text:06ceb210, which calls
// this one first. The base only reports the hull (SUBOBJ_ID_ROOT).
//
// x87 predicate (FCOMP / TEST AH,0x5 / JP): the entry is added only when health
// is strictly below the ceiling; equal and unordered both skip. That is why the
// observer's 2.0f means "everything".
void CSrvGameObject::GetDamageList(DamageList& out, float statusCeiling) const
{
    CSimple* const simple = Csimple();
    if (simple == nullptr)
        return;
    if (!(simple->GetRelativeHealth() < statusCeiling))
        return;
    out.AddDamageEntry(SUBOBJ_ID_ROOT, simple->GetHitPts(),
                         DamageEntry::SubObjFate::NONE);
}

// +0x188 -- .text:06ceee70.
void CSrvGameObject::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused.
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              "E:\\FL\\Scratch\\Source\\Server\\space\\Gameobj.cpp", 0x1cf,
              GetID(), m_Object->GetArchetype()->m_Nickname.GetString(),
              DamageList::DmgCauseToString(damage.m_Cause));
    }

    SetInDamageCallback(true);

    // Only a non-empty list: every ROOT entry goes through vt +0x1b4, then the
    // system broadcast (FUN_06d0b800).
    if (damage.m_Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.m_Entries.begin();
             it != damage.m_Entries.end(); ++it)
        {
            if (it->m_SubObjID == SUBOBJ_ID_ROOT)
                ApplyRootDamage(*it);
        }
        m_OwnerSystem->DamageObject(this, &damage);
    }

    if (damage.m_Destroyed && !IsDestroyed() && !IsDamageBlocked(damage))
        Destroy(DESTROY_FUSE, damage.m_InflictorID);

    SetInDamageCallback(false);
}

// +0x1b4 -- .text:06ceef70: tail-jump into CSimple vt +0x98.
void CSrvGameObject::ApplyRootDamage(DamageEntry const& entry)
{
    Csimple()->SetHitPts(entry.m_HitPts);
}

// +0x18c -- .text:06ce6190.
bool CSrvGameObject::IsInDamageCallback() const
{
    return m_InDamageCallback != 0;
}

// The flush that SetInDamageCallback (+0x190) and SetRelativeHealth (+0x1ac)
// both inline: a fresh DamageList gets a copy of m_PendingDamage's entries and its
// four scalars; m_PendingDamage's entries are erased (Count back to 0, m_Destroyed
// NOT reset), and the copy goes through ApplyDamageList (vt +0x188).
void CSrvGameObject::FlushPendingDamage(DamageList& pending)
{
    DamageList local;
    local.m_Entries.insert(local.m_Entries.begin(), pending.m_Entries.begin(), pending.m_Entries.end());
    local.m_Count = pending.m_Count;
    local.m_Destroyed = pending.m_Destroyed;
    local.m_Cause = pending.m_Cause;
    local.m_InflictorID = pending.m_InflictorID;
    local.m_InflictorOwner = pending.m_InflictorOwner;
    pending.m_Entries.clear();
    pending.m_Count = 0;
    ApplyDamageList(local);
}

// +0x190 -- .text:06ceefa0.
void CSrvGameObject::SetInDamageCallback(bool in)
{
    m_InDamageCallback = in ? 1 : 0;
    // Flush only when clearing, and only with a non-empty m_PendingDamage.
    if (in || m_PendingDamage.m_Count == 0)
        return;
    FlushPendingDamage(m_PendingDamage);
}

// +0x1b8 -- .text:06cef0b0.
bool CSrvGameObject::IsDamageBlocked(DamageList const& damage) const
{
    // Signed compare of the cause (JGE).
    if ((int)damage.m_Cause >= 0x10)
        return false;
    if (damage.m_InflictorOwner != 0)
        return GetInvincibleFlag();
    return IsInvincible();
}

// +0x194 -- .text:06cef0f0.
void CSrvGameObject::SetInvincible(Invincibility const& cmd)
{
    // The command's own values start the reduction.
    m_Invincible = cmd.protect;
    m_InvincibleFlag = cmd.fromPlayers;
    m_MaxHPLoss = cmd.maxHPLoss;

    // One pass over every node, no early exit.
    bool newFlag = true;
    for (std::list<Invincibility>::iterator it = m_Invincibilities.begin();
         it != m_Invincibilities.end(); ++it)
    {
        if (it->type == cmd.type)
        {
            // Replaced, not folded (its new values already are).
            *it = cmd;
            newFlag = false;
            continue;
        }
        if (m_Invincible == 0)
            m_Invincible = it->protect;
        if (m_InvincibleFlag == 0)
            m_InvincibleFlag = it->fromPlayers;
        // Takes the node's value on <= or unordered: the minimum.
        float const current = m_MaxHPLoss;
        float const node = it->maxHPLoss;
        m_MaxHPLoss = (node > current) ? current : node;
    }

    if (newFlag)
        m_Invincibilities.push_back(cmd);
}

// Retail inlines this guard at every call site: load CBase::Object and null it
// unless (ObjectClass & 3) == 3 (e.g. .text:06cef1c0, .text:06cf9069).
CObject* CSrvGameObject::Cobj() const
{
    CObject* obj = m_Object;
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE))
        return nullptr;
    return obj;
}

// ---------------------------------------------------------------------------
// The four retail slots between IObjInspect's last and create(). See the
// header for the vtable arithmetic that pins them down.
// ---------------------------------------------------------------------------

// +0x154 -- .text:06cef1c0
unsigned int CSrvGameObject::GetTypeBits() const
{
    // Retail reads through the guarded pointer with no null test or default.
    return Csimple()->m_TypeBits;
}

// +0x1ac -- .text:06cef1e0.
void CSrvGameObject::SetRelativeHealth(float relative)
{
    m_PendingDamage.AddDamageEntry(SUBOBJ_ID_ROOT, Csimple()->GetMaxHitPts() * relative,
                                   DamageEntry::SubObjFate::NONE);
    // > and unordered skip.
    if (relative <= 0.0f)
        m_PendingDamage.m_Destroyed = true;
    // Applied at once unless inside a callback.
    if (IsInDamageCallback())
        return;
    FlushPendingDamage(m_PendingDamage);
}

int CSrvGameObject::SetFormationLeader(IObjRW*) { return -8; }                         // 06cef340

int CSrvGameObject::SetFormationOffset(Vector const&) { return -8; }                   // 06cef340

int CSrvGameObject::AddFormationFollower(IObjRW*) { return -8; }                       // 06cef340

int CSrvGameObject::RemoveFormationFollower(IObjRW*) { return -8; }                    // 06cef340

int CSrvGameObject::SetFollowLeader(IObjRW*) { return -8; }                            // 06cef340

int CSrvGameObject::SetFollowOffset(Vector const&) { return -8; }                      // 06cef340

int CSrvGameObject::AddFollowFollower(IObjRW*) { return -8; }                          // 06cef340

int CSrvGameObject::RemoveFollowFollower(IObjRW*) { return -8; }                       // 06cef340

int CSrvGameObject::GetFormationFollowerCount() { return 0; }                         // 06d567c0

int CSrvGameObject::ToggleThrusters(bool, int) { return -3; }                                    // 06cef350

int CSrvGameObject::Slot6C(int, int) { return -3; }                                     // 06cef350

int CSrvGameObject::RequestEvent(int, unsigned const*, unsigned const*, int, CRequestCB*) { return -3; }  // 06cef360

int CSrvGameObject::JettisonCargo(unsigned short, int, int) { return -3; }                     // 06cef370

int CSrvGameObject::TractorAll(unsigned short const*, std::vector<IObjRW*> const&, int) { return -3; }  // 06cef370

int CSrvGameObject::TractorSingle(unsigned short const*, IObjRW*, int) { return -3; }          // 06cef370

int CSrvGameObject::SetTarget(IObjRW*, unsigned short, int) { return -3; }              // 06cef370

int CSrvGameObject::ToggleItem(unsigned short const*, bool, int) { return -3; }             // 06cef370

int CSrvGameObject::ToggleCruise(bool, bool, int) { return -3; }                              // 06cef370

int CSrvGameObject::UseItem(unsigned short, unsigned, int) { return -3; }                // 06cef370

int CSrvGameObject::RequestCancel(int, unsigned const*, int) { return -3; }                    // 06cef370

int CSrvGameObject::FireWeapons(unsigned short const*, unsigned, Vector const*, int) { return -3; }  // 06cef380

int CSrvGameObject::SetGunTarget(unsigned short const*, IObjRW*, unsigned short, int) { return -3; }  // 06cef380

int CSrvGameObject::GoTradelane(IObjInspect const*, IObjInspect const*, bool, float) { return -3; }  // 06cef380

int CSrvGameObject::StopTradelane() { return -3; }                                      // 06cef390

// Ship::create's body (.text:06d01040). Only Ship uses it: Solar::create opens
// before it advises and Loot::create has a different order and return value, so
// those two spell their own sequence out below. The import at .rdata:06d6418c
// is Root::create_instance (one argument), not Root::AddRef. No null checks:
// retail dereferences Arch and Object unconditionally.
bool CSrvGameObject::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(objectClass);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    // IEngine::UpdateInstance (DALib::g_Engine vt +0x6c), as in Loot/Mine::create.
    DALib::g_Engine->UpdateInstance(m_Object->m_EngineInstanceID, 0, nullptr);

    Advise(true);

    m_Object->Open(arch);

    return m_Object != nullptr;
}

// Ship::find at .text:06d010a0 -- the same shape with CObject::Find instead of
// CObject::Alloc, no archetype and no engine touch.
bool CSrvGameObject::FindOfClass(CObject::Class objectClass, unsigned int const& id)
{
    m_Object = CObject::Find(id, objectClass);
    Advise(true);
    return m_Object != nullptr;
}

// ---------------------------------------------------------------------------
// IObjAffect -- GameObject's own table, .rdata:06d6576c (stored at +4 by the ctor).
// Every GameObject entry is a one-instruction error stub (-3, -8, or 0 for
// .text:06d567c0, ICF-folded with pub::Player::SetCostume); eleven of the thirteen
// Server wrappers keep it slot for slot (table dumps in common_iface.h). The real
// bodies are Ship's (.rdata:06d6709c) and EqObj/Solar's (.rdata:06d651c4 /
// .rdata:06d673ec) overrides: EqObj::slot_34/3c/40/44/4c/58 below and the Ship
// items .text:06d01f30..06d02ad0.
// ---------------------------------------------------------------------------
int CSrvGameObject::SetThrottle(float) { return -3; }                                   // 06cef3a0

int CSrvGameObject::SetAxisThrottle(Vector const&) { return -3; }                      // 06cef3a0

int CSrvGameObject::SetNudgeVec(Vector const&) { return -3; }                          // 06cef3a0

int CSrvGameObject::SetStrafeDir(StrafeDir) { return -3; }                             // 06cef3a0

int CSrvGameObject::LaunchComplete(unsigned) { return -3; }                             // 06cef3a0

int CSrvGameObject::JumpInComplete(unsigned) { return -3; }                            // 06cef3a0

// FUN_06cef3b0. See the declaration for why the element is a player id.
void CSrvGameObject::MarkForPlayer(unsigned int playerID, int markType)
{
    // The search runs before MarkType is looked at and stops on the first match.
    std::list<unsigned int>::iterator it = m_MarkedByPlayers.begin();
    while (it != m_MarkedByPlayers.end() && *it != playerID)
        ++it;

    // Retail compares against the literals 1 and 0; any other MarkType does
    // nothing. Do not turn this into a bool.
    if (markType == 1) {
        if (it == m_MarkedByPlayers.end())
            m_MarkedByPlayers.push_back(playerID);
        return;
    }
    if (markType == 0) {
        if (it != m_MarkedByPlayers.end())
            m_MarkedByPlayers.erase(it);
    }
}

// FUN_06cef450.
bool CSrvGameObject::IsMarkedBy(unsigned int playerID) const
{
    for (std::list<unsigned int>::const_iterator it = m_MarkedByPlayers.begin();
         it != m_MarkedByPlayers.end(); ++it) {
        if (*it == playerID)
            return true;
    }
    return false;
}
