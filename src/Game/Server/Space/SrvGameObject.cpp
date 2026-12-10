// CSrvGameObject, the base of Server.dll's IObjRW wrappers: destroy and destroy notification,
// entering and leaving a star system, collisions and damage (invincibility, damage lists),
// relative health, formation and follow leaders, and the request entry points (thrusters, cruise,
// tradelane, targeting, items) that CSrvEqObj and CSrvShip override.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\space\Gameobj.cpp, class GameObject.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "Common/PhySys.h"
#include <cmath>
#include <windows.h>
#include "RPC/IClient.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"

// ---------------------------------------------------------------------------
// CSrvGameObject
// ---------------------------------------------------------------------------

// The IObjRW and IObjInspectImpl part is built by the base initialiser; this sets
// CSrvGameObject's own state.
// Retail: 0x06cee360
CSrvGameObject::CSrvGameObject()
    : m_LastDamageTime(0.0)
    , m_Invincible(0)
    , m_InvincibleFlag(0)
    , m_MaxHPLoss(1.0f)
    , m_Destroyed(0)
    , m_InDamageCallback(0)
    , m_OwnerSystem(nullptr)
{
    m_PendingDamage.Cause = DamageCause::PENDING;
}

// Advise(false), then CObject::Release on m_Object with no null test. The reference
// released is the one the wrapper took when bound: CObject::Alloc returns a count of 1 and
// CObject::Find adds one, so Create() and Find() both leave the wrapper owning exactly one
// reference that only this destructor gives back.
// Retail: 0x06cee4a0
CSrvGameObject::~CSrvGameObject()
{
    Advise(false);
    m_Object->Release();
}

// Retail: 0x06cee630
bool CSrvGameObject::Destroy(int kind, unsigned int objID)
{
    // No null test on the guarded CSimple in retail.
    Csimple()->SetHitPts(0.0f);

    // Only kind is passed on; objID is unused. m_OwnerSystem is not null-tested.
    m_OwnerSystem->OnObjectDestroyed(this, kind);
    (void)objID;

    DestroyNotify();
    return true;
}

// Retail: 0x06cee670
void CSrvGameObject::DestroyNotify()
{
    m_Destroyed = 1;

    // In single player an object owned by a player stays connected. The guarded
    // CSimple is read without a null test.
    if (SinglePlayer())
    {
        if (Csimple()->GetOwnerPlayer() != 0)
            return;
    }

    // CSimple::Disconnect with m_OwnerSystem as the IObjDB; no null test on either.
    Csimple()->Disconnect(m_OwnerSystem);
}

// Retail: 0x06cee6d0
bool CSrvGameObject::IsDestroyed() const
{
    return m_Destroyed != 0;
}

// ---------------------------------------------------------------------------
// CSrvGameObject's own virtual functions, EnterSystem to IsDamageBlocked.
// ---------------------------------------------------------------------------

// Retail: 0x06cee6e0
void CSrvGameObject::EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms)
{
    m_OwnerSystem = sys;

    // Uses the unguarded m_Object.
    if (parms != nullptr)
        m_Object->RemakePhysical(*parms, 0.0f);

    // Outside single player a player-owned object is put under remote
    // correction. The owner test reads the guarded CSimple without a null test.
    if (!SinglePlayer() && Csimple()->GetOwnerPlayer() != 0)
    {
        Quaternion orientation;
        Server_MathEngine()->MatrixToQuaternion(orientation, m_Object->GetOrientation());

        // Angular velocity is fetched before velocity, both from the raw Object.
        CSimple* const simple = Csimple();
        Vector const angularVelocity = m_Object->GetAngularVelocity();
        Vector const velocity = m_Object->GetVelocity();
        PhySys::RCBegin(simple, m_Object->GetPosition(), velocity, orientation, angularVelocity);
    }

    // Connect(sys) unless a player's object in single player. As in the original, a
    // null guarded CSimple is called through; there is no extra test.
    if (SinglePlayer() && Csimple()->GetOwnerPlayer() != 0)
        return;
    Csimple()->Connect(sys);
}

// Retail: 0x06cee810
void CSrvGameObject::LeaveSystem(PhySys::CreateParms* outParms)
{
    // Every physics read below goes through the unguarded m_Object.
    CObject* const raw = m_Object;

    // Every ship and solar of the system hears that this object is leaving (their
    // OnObjectLeftSystem).
    m_OwnerSystem->NotifyObjectLeft(Csimple()->GetID());

    if (!SinglePlayer() && Csimple()->GetOwnerPlayer() != 0)
        PhySys::RCEnd(Csimple());

    // The caller's CreateParms, from the live body.
    if (outParms != nullptr)
    {
        outParms->Mass = raw->GetMass();
        outParms->HasInertia = 1;
        // BodyPtr picks the IVP moment of inertia or a zero vector.
        Vector inertia;
        if (raw->BodyPtr != nullptr)
            inertia = PhySys::GetMomentOfInertia(raw);
        else
        {
            inertia = {0.0f, 0.0f, 0.0f};
        }
        outParms->Inertia = inertia;
        outParms->EnableCollisions = PhySys::GetCollisionState(raw) ? 1 : 0;
        PhySys::GetDamping(raw, outParms->LinearDamping,
                           outParms->AngularDamping);
        // Unbounded byte copy of the collision group name into Name, terminator
        // included (an inlined strcpy in the original).
        char const* src = PhySys::GetCollisionGroup(raw);
        char* dst = outParms->Name;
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
    if (!(SinglePlayer() && Csimple()->GetOwnerPlayer() != 0))
        Csimple()->Disconnect(m_OwnerSystem);
    m_OwnerSystem = nullptr;
}

// Retail: 0x06cee980
void CSrvGameObject::OnObjectLeftSystem(unsigned int objID)
{
    // Only a CEqObj does anything.
    CObject* const obj = m_Object;
    if (obj == nullptr)
        return;
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* const behavior = static_cast<CEqObj*>(obj)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorLeftSystemEvent payload;
    payload.GateID = 0;
    payload.GateType = 0;
    payload.ShipID = objID;
    BehaviorManagerEvent event;
    event.EventType = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
    event.Data = &payload;
    behavior->OnEvent(&event);
}

// The float argument is ignored.
// Retail: 0x06cee9e0
bool CSrvGameObject::Update(float dt)
{
    (void)dt;
    return !IsDestroyed();
}

// Retail: 0x06cee9f0
void CSrvGameObject::OnCollision(CollisionEvent const& hit)
{
    // Nothing for an id-less partner or a player-owned partner (its CSimple
    // read without a null test).
    if (hit.Other->GetID() == 0)
        return;
    if (hit.Other->Csimple()->GetOwnerPlayer() != 0)
        return;

    // The partner's velocity is fetched first.
    Vector const otherVelocity = hit.Other->GetVelocity();
    Vector const ownVelocity = GetVelocity();
    float const rx = ownVelocity.x - otherVelocity.x;
    float const ry = ownVelocity.y - otherVelocity.y;
    float const rz = ownVelocity.z - otherVelocity.z;

    float const ownMass = GetMass();
    float const otherMass = hit.Other->GetMass();
    // Squares, sum and square root stay on the x87 stack; one rounding to float.
    float const speed = (float)sqrt(((double)rx * rx
                                                 + (double)rz * rz)
                                                + (double)ry * ry);
    float const amount = Collision::CalcCollisionDamage(speed, otherMass, ownMass);

    // The record CStarSystem::CollisionDamage reads.
    CollisionDamageInfo record;
    record.SourceID = GetID();
    record.SourceSubObjID = hit.SubObjID;
    record.TargetID = hit.Other->GetID();
    record.TargetSubObjID = hit.OtherSubObjID;
    record.Damage = amount;
    m_OwnerSystem->CollisionDamage(record, hit.Other);
}

// Retail: 0x06ceeb00
void CSrvGameObject::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.Damage, damage);
}

// Retail: 0x06ceeb40
void CSrvGameObject::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
        DamageHull(hit.Munition->HullDamage, damage);
}

// Retail: 0x06ceeb80
void CSrvGameObject::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    // Inner bands are the squares of 2/3 and 1/3 of the radius.
    float const radius = blast.ExplosionArch->Radius;
    float const radius2 = radius * radius;
    float const band2 = radius2 * (4.0f / 9.0f);
    float const band3 = radius2 * (1.0f / 9.0f);

    Vector center;
    float const objRadius = m_Object->GetPhysicalRadiusR(center);

    // The differences and the result never leave the x87 stack, so they are
    // doubles here; retail's summation order is kept.
    double const dx = (double)blast.Position.x - center.x;
    double const dy = (double)blast.Position.y - center.y;
    double const dz = (double)blast.Position.z - center.z;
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

    // One rounding to float at the end.
    float const resistance = m_Object->GetArchetype()->ExplosionResistance;
    float const amount = (float)(
        (((double)factor * (1.0f / 3.0f)) * blast.ExplosionArch->HullDamage) * resistance);
    DamageHull(amount, damage);
}

// Retail: 0x06ceec90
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
        // As in the original, a negative amount zeroes the hull.
        newHitPts = 0.0f;
    }

    // Invincibility floor: the hull may not go below (1 - m_MaxHPLoss) of
    // its maximum. Already below it -> unchanged; crossing it -> clamped onto it.
    if (IsDamageBlocked(damage))
    {
        // maxHitPts and floor are stored floats; 1/maxHitPts stays on the x87 stack for
        // both products, so it is a double here.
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
        damage.Destroyed = true;
        return true;
    }
    return false;
}

CSimple* CSrvGameObject::Csimple() const
{
    return static_cast<CSimple*>(Cobj());
}

// Retail: 0x06ce61a0
unsigned char CSrvGameObject::GetInvincibleFlag() const
{
    return m_InvincibleFlag;
}

// Retail: 0x06ce61b0
unsigned char CSrvGameObject::IsInvincible() const
{
    return m_Invincible;
}

// Retail: 0x06ce61c0
float CSrvGameObject::GetMaxHPLoss() const
{
    return m_MaxHPLoss;
}

// ---------------------------------------------------------------------------
// A DamageList of every sub-object whose relative health is below statusCeiling.
//
// CSrvEqObj overrides it and calls this one first. The base only reports the hull
// (SUBOBJ_ID_ROOT).
//
// The entry is added only when health is strictly below the ceiling; equal and NaN both
// skip. That is why the observer's 2.0f means "everything".
// Retail: 0x06ceee20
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

// Retail: 0x06ceee70
void CSrvGameObject::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused.
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              "E:\\FL\\Scratch\\Source\\Server\\space\\Gameobj.cpp", 0x1cf,
              GetID(), m_Object->GetArchetype()->Nickname.GetString(),
              DamageList::DmgCauseToString(damage.Cause));
    }

    SetInDamageCallback(true);

    // Only a non-empty list: every SUBOBJ_ID_ROOT entry goes through ApplyRootDamage,
    // then the system broadcast.
    if (damage.Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.Entries.begin();
             it != damage.Entries.end(); ++it)
        {
            if (it->SubObjID == SUBOBJ_ID_ROOT)
                ApplyRootDamage(*it);
        }
        m_OwnerSystem->DamageObject(this, &damage);
    }

    if (damage.Destroyed && !IsDestroyed() && !IsDamageBlocked(damage))
        Destroy(DESTROY_FUSE, damage.InflictorID);

    SetInDamageCallback(false);
}

// Retail: 0x06ceef70
void CSrvGameObject::ApplyRootDamage(DamageEntry const& entry)
{
    Csimple()->SetHitPts(entry.HitPts);
}

// Retail: 0x06ce6190
bool CSrvGameObject::IsInDamageCallback() const
{
    return m_InDamageCallback != 0;
}

// The flush SetInDamageCallback and SetRelativeHealth share: a fresh DamageList gets a
// copy of m_PendingDamage's entries and its four scalars; m_PendingDamage's entries are
// erased (Count back to 0), and the copy goes through ApplyDamageList. As in the original,
// m_PendingDamage.Destroyed is never reset, so every later flush carries the destroy again.
void CSrvGameObject::FlushPendingDamage(DamageList& pending)
{
    DamageList local;
    local.Entries.insert(local.Entries.begin(), pending.Entries.begin(), pending.Entries.end());
    local.Count = pending.Count;
    local.Destroyed = pending.Destroyed;
    local.Cause = pending.Cause;
    local.InflictorID = pending.InflictorID;
    local.InflictorOwner = pending.InflictorOwner;
    pending.Entries.clear();
    pending.Count = 0;
    ApplyDamageList(local);
}

// Retail: 0x06ceefa0
void CSrvGameObject::SetInDamageCallback(bool in)
{
    m_InDamageCallback = in ? 1 : 0;
    // Flush only when clearing, and only with a non-empty m_PendingDamage.
    if (in || m_PendingDamage.Count == 0)
        return;
    FlushPendingDamage(m_PendingDamage);
}

// Retail: 0x06cef0b0
bool CSrvGameObject::IsDamageBlocked(DamageList const& damage) const
{
    // Signed compare of the cause.
    if ((int)damage.Cause >= 0x10)
        return false;
    if (damage.InflictorOwner != 0)
        return GetInvincibleFlag();
    return IsInvincible();
}

// Retail: 0x06cef0f0
void CSrvGameObject::SetInvincible(Invincibility const& cmd)
{
    // The command's own values start the reduction.
    m_Invincible = cmd.Protect;
    m_InvincibleFlag = cmd.FromPlayers;
    m_MaxHPLoss = cmd.MaxHPLoss;

    // One pass over every node, no early exit.
    bool newFlag = true;
    for (std::list<Invincibility>::iterator it = m_Invincibilities.begin();
         it != m_Invincibilities.end(); ++it)
    {
        if (it->Type == cmd.Type)
        {
            // Replaced, not folded (its new values already are).
            *it = cmd;
            newFlag = false;
            continue;
        }
        if (m_Invincible == 0)
            m_Invincible = it->Protect;
        if (m_InvincibleFlag == 0)
            m_InvincibleFlag = it->FromPlayers;
        // Takes the node's value on <= or unordered: the minimum.
        float const current = m_MaxHPLoss;
        float const node = it->MaxHPLoss;
        m_MaxHPLoss = (node > current) ? current : node;
    }

    if (newFlag)
        m_Invincibilities.push_back(cmd);
}

// The original inlines this guard at every call site: m_Object, or null unless it is a
// CSimple.
CObject* CSrvGameObject::Cobj() const
{
    CObject* obj = m_Object;
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE))
        return nullptr;
    return obj;
}

// Retail: 0x06cef1c0
unsigned int CSrvGameObject::GetTypeBits() const
{
    // Retail reads through the guarded pointer with no null test or default.
    return Csimple()->GetType();
}

// Retail: 0x06cef1e0
void CSrvGameObject::SetRelativeHealth(float relative)
{
    m_PendingDamage.AddDamageEntry(SUBOBJ_ID_ROOT, Csimple()->GetMaxHitPts() * relative,
                                   DamageEntry::SubObjFate::NONE);
    // > and unordered skip.
    if (relative <= 0.0f)
        m_PendingDamage.Destroyed = true;
    // Applied at once unless inside a callback.
    if (IsInDamageCallback())
        return;
    FlushPendingDamage(m_PendingDamage);
}

// Retail: 0x06cef340
int CSrvGameObject::SetFormationLeader(IObjRW*) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::SetFormationOffset(Vector const&) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::AddFormationFollower(IObjRW*) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::RemoveFormationFollower(IObjRW*) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::SetFollowLeader(IObjRW*) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::SetFollowOffset(Vector const&) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::AddFollowFollower(IObjRW*) { return -8; }

// Retail: 0x06cef340
int CSrvGameObject::RemoveFollowFollower(IObjRW*) { return -8; }

// Retail: 0x06d567c0
int CSrvGameObject::GetFormationFollowerCount() { return 0; }

// Retail: 0x06cef350
int CSrvGameObject::ToggleThrusters(bool, int) { return -3; }

// Retail: 0x06cef350
int CSrvGameObject::PlayShipVoice(int, int) { return -3; }

// Retail: 0x06cef360
int CSrvGameObject::RequestEvent(int, unsigned const*, unsigned const*, int, CRequestCB*) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::JettisonCargo(unsigned short, int, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::TractorAll(unsigned short const*, std::vector<IObjRW*> const&, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::TractorSingle(unsigned short const*, IObjRW*, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::SetTarget(IObjRW*, unsigned short, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::ToggleItem(unsigned short const*, bool, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::ToggleCruise(bool, bool, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::UseItem(unsigned short, unsigned, int) { return -3; }

// Retail: 0x06cef370
int CSrvGameObject::RequestCancel(int, unsigned const*, int) { return -3; }

// Retail: 0x06cef380
int CSrvGameObject::FireWeapons(unsigned short const*, unsigned, Vector const*, int) { return -3; }

// Retail: 0x06cef380
int CSrvGameObject::SetGunTarget(unsigned short const*, IObjRW*, unsigned short, int) { return -3; }

// Retail: 0x06cef380
int CSrvGameObject::GoTradelane(IObjInspect const*, IObjInspect const*, bool, float) { return -3; }

// Retail: 0x06cef390
int CSrvGameObject::StopTradelane() { return -3; }

// CSrvShip's create sequence. Only CSrvShip uses it: CSrvSolar::Create opens before it
// advises and CSrvLoot::Create has a different order and return value, so those two spell
// their own sequence out. No null checks: arch and m_Object are dereferenced
// unconditionally.
bool CSrvGameObject::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(objectClass);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    // As in CSrvLoot::Create and CSrvMine::Create.
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    Advise(true);

    m_Object->Open(arch);

    return m_Object != nullptr;
}

// CSrvShip's find sequence: the same shape with CObject::Find instead of
// CObject::Alloc, no archetype and no engine touch.
bool CSrvGameObject::FindOfClass(CObject::Class objectClass, unsigned int const& id)
{
    m_Object = CObject::Find(id, objectClass);
    Advise(true);
    return m_Object != nullptr;
}

// ---------------------------------------------------------------------------
// IObjAffect -- CSrvGameObject's own entries are error stubs (-3, -8, or 0). The real
// bodies are CSrvShip's and CSrvEqObj's overrides.
// ---------------------------------------------------------------------------
// Retail: 0x06cef3a0
int CSrvGameObject::SetThrottle(float) { return -3; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetAxisThrottle(Vector const&) { return -3; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetNudgeVec(Vector const&) { return -3; }

// Retail: 0x06cef3a0
int CSrvGameObject::SetStrafeDir(StrafeDir) { return -3; }

// Retail: 0x06cef3a0
int CSrvGameObject::LaunchComplete(unsigned) { return -3; }

// Retail: 0x06cef3a0
int CSrvGameObject::JumpInComplete(unsigned) { return -3; }

// See the declaration for why the element is a player id.
// Retail: 0x06cef3b0
void CSrvGameObject::MarkForPlayer(unsigned int playerID, int markType)
{
    // The search runs before markType is looked at and stops on the first match.
    std::list<unsigned int>::iterator it = m_MarkedByPlayers.begin();
    while (it != m_MarkedByPlayers.end() && *it != playerID)
        ++it;

    // The original compares against the literals 1 and 0; any other markType does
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

// Retail: 0x06cef450
bool CSrvGameObject::IsMarkedBy(unsigned int playerID) const
{
    for (std::list<unsigned int>::const_iterator it = m_MarkedByPlayers.begin();
         it != m_MarkedByPlayers.end(); ++it) {
        if (*it == playerID)
            return true;
    }
    return false;
}
