// The projectile classes: CProjectile, CMunition, CGuided, CBeam, CMine and CCounterMeasure.
//
// Retail: Common.dll, classes CProjectile, CMunition, CGuided, CBeam, CMine and
// CCounterMeasure.

#pragma once

#include "Common/EquipmentArchetype.h"
#include "Common/Explosion.h"
#include "Common/Simple.h"

// Listing Heap DAT_063fc3e0 size 0x104 / DAT_063fc3f0 size 0x120.
// CProjectile 0xf0: CSimple + owner +0xe4 / lifetime +0xe8 / owner_safe +0xec.
struct COMMON_API CProjectile : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned ownerID = 0; // +0x5c → this+0xe4
    };

    static_assert(offsetof(CreateParms, ownerID) == 0x5c, "CProjectile::CreateParms+0x5c owner");
    static_assert(sizeof(CreateParms) == 0x60, "CProjectile::CreateParms sizeof 0x60");

    explicit CProjectile(Class objectClass);
    virtual ~CProjectile();

    CProjectile& operator=(CProjectile const&) = delete;

    // ??_7CProjectile@@6B@ 0x0639bb0c: +0xa0 init, +0xa4 set_dead, +0xa8 expire_safe_time
    // (_purecall .text:06391fb0 -- no CProjectile::expire_safe_time symbol exists; CBeam,
    // CGuided, CMine and CCounterMeasure each supply one).
    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetDead();  // retail: set_dead
    virtual void ExpireSafeTime() = 0;

    // 0x06262d50, ICF-folded `MOV EAX,[this+0x88]; RET` (see CMunition::munitionarch).
    Archetype::CProjectileArchetype const* Projarch() const;  // retail: projarch
    unsigned int const& GetOwner() const;  // retail: get_owner
    bool IsAlive() const;  // retail: is_alive
    bool IsOwnerSafe() const;  // retail: is_owner_safe

    unsigned m_OwnerID;        // +0xe4
    float m_Lifetime;          // +0xe8  arch Projectile+0x70
    float m_OwnerSafeTime;     // +0xec  arch Projectile+0x74
};

static_assert(sizeof(CProjectile) == 0xf0, "CProjectile sizeof 0xf0");
static_assert(offsetof(CProjectile, m_OwnerID) == 0xe4, "CProjectile+0xe4 owner");
static_assert(offsetof(CProjectile, m_Lifetime) == 0xe8, "CProjectile+0xe8 lifetime");
static_assert(offsetof(CProjectile, m_OwnerSafeTime) == 0xec, "CProjectile+0xec owner_safe");

// CMunition: the interposing layer between CProjectile and the guided/beam weapons.
// Retail exports exactly five CMunition symbols and nothing else:
//   ??0CMunition@@QAE@W4Class@CObject@@@Z   0x06286380  ctor(Class)
//   ??0CMunition@@QAE@ABU0@@Z               0x062863a0  copy ctor
//   ??1CMunition@@UAE@XZ                    0x06286c80  dtor (ICF-folded, see below)
//   ?munitionarch@CMunition@@QBEPBUMunition@Archetype@@XZ 0x06262d50 (ICF-folded)
//   ??_7CMunition@@6B@                      0x0639bbbc  vftable
//
// Layout: CMunition::CMunition(Class) at 0x06286380 is nine instructions --
// CALL CProjectile::CProjectile / MOV [ESI],&CMunition::`vftable' / MOV EAX,ESI / RET 4.
// It initialises no field of its own. The copy ctor at 0x062863a0 confirms this from the
// other side: it copies +0x04..+0xec and stops (0xec is CProjectile::m_OwnerSafeTime, the
// last CProjectile field), then re-stamps the vptr. So sizeof(CMunition)==sizeof(CProjectile).
//
// Vtable: 0x0639bbbc holds 43 slots (0x0639bbbc..0x0639bc64; 0x0639bc68 is CGuided's COL).
// All 43 match CProjectile::`vftable' (0x0639bb0c..0x0639bbb4): CMunition overrides
// nothing and adds only munitionarch().
//
// Hierarchy (RTTI BaseClassArrays, the authority -- ctor CALLs are useless here because
// MSVC elides the redundant intermediate vptr store):
//   CMunition COL 0x063a6ca8 -> hierarchy desc 0x063a6c98, 7 bases from array 0x063a6c78
//   CGuided   COL 0x063a6d08 -> 8 bases from array 0x063a6cd4: CGuided, CMunition, CProjectile, ...
//   CBeam     COL ...        -> 8 bases from array 0x063a6d34: CBeam,   CMunition, CProjectile, ...
//   CMine                    -> 7 bases from array 0x063a87f4: CMine,   CProjectile, ...  (NO CMunition)
// So CGuided and CBeam derive from CMunition; CMine and CCounterMeasure stay on CProjectile.
struct COMMON_API CMunition : public CProjectile
{
public:
    explicit CMunition(Class objectClass);
    virtual ~CMunition();

    CMunition& operator=(CMunition const&) = delete;

    // 0x06262d50, ICF-folded with CObject::get_archetype, CAsteroid::asteroidarch,
    // CMine::minearch, CShip::shiparch and ten more: `MOV EAX,[this+0x88]; RET`.
    // No null check in retail -- the fold body is two instructions.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch
};

static_assert(sizeof(CMunition) == 0xf0, "CMunition sizeof 0xf0 (adds no field to CProjectile)");

// Listing Alloc(0xa7) Heap 0x104. CMunition vtable then CGuided fields.
struct COMMON_API CGuided : public CMunition
{
public:
    // operator= copies 0x1a dwords. Target is IObjRW* (Watchable at +8).
    struct COMMON_API CreateParms : CProjectile::CreateParms
    {
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the default ctor and copy assignment.
        CreateParms& operator=(CreateParms const&) = default;

        IObjRW* target = nullptr;           // +0x60
        unsigned short subTarget = 0;       // +0x64 (+0x66: padding; the ctor 062865e0 leaves it)
    };

    static_assert(offsetof(CreateParms, target) == 0x60, "CGuided::CreateParms+0x60 target");
    static_assert(offsetof(CreateParms, subTarget) == 0x64, "CGuided::CreateParms+0x64 sub");
    static_assert(sizeof(CreateParms) == 0x68, "CGuided::CreateParms sizeof 0x68");

    // Default argument: CGuided::`default constructor closure' (.text:06286820) pushes 0xa7.
    explicit CGuided(Class objectClass = CLASS_GUIDED);
    virtual ~CGuided();

    CGuided& operator=(CGuided const&) = delete;

    void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update

protected:
    // Retail: ?init_physics@CGuided@@MAEXABVVector@@0@Z / ?expire_safe_time@CGuided@@MAEXXZ
    // (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    IObjRW* GetTarget() const;  // retail: get_target
    void SetTarget(IObjRW* target);  // retail: set_target
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target
    bool MotorOn() const;  // retail: motor_on
    Archetype::MotorData const* GetMotorArch() const;  // retail: get_motor_arch
    bool SeekerCanSee(Vector const& pos) const;  // retail: seeker_can_see
    // .text:062acd60. The same range+cone test for an arbitrary seeker position/forward and
    // munition archetype: true when |Target-From| < m_SeekerRange and the unit direction's dot
    // with Forward is >= m_SeekerFovCos.
    // retail: seeker_can_see
    static bool __cdecl SeekerCanSee(Vector const& from, Vector const& target, Vector const& forward,
                                       Archetype::CMunitionArchetype const* arch);

    BaseWatcher m_TargetWatch;                  // +0xf0 watches Target's Watchable (IObjRW+8)
    unsigned short m_SubTarget;                 // +0xf8 (+0xfa: alignment, never written)
    Archetype::MotorData const* m_MotorArch;    // +0xfc
    float m_SeekerElapsed;                      // +0x100
};

static_assert(sizeof(CGuided) == 0x104, "CGuided sizeof 0x104");
static_assert(offsetof(CGuided, m_TargetWatch) == 0xf0, "CGuided+0xf0 watcher");
static_assert(offsetof(CGuided, m_SubTarget) == 0xf8, "CGuided+0xf8 sub_target");
static_assert(offsetof(CGuided, m_MotorArch) == 0xfc, "CGuided+0xfc motor");
static_assert(offsetof(CGuided, m_SeekerElapsed) == 0x100, "CGuided+0x100 elapsed");

// Listing Alloc(0x67) Heap 0x120. CMunition then colgroup / vel / trail.
// CBeam's copy ctor stamps CMunition::`vftable' (0x06286bd8) before copying its own
// +0xf0.. fields, matching its 8-entry RTTI base array.
struct COMMON_API CBeam : public CMunition
{
public:
    // Default argument: CBeam::`default constructor closure' (.text:06286c90) pushes 0x67.
    explicit CBeam(Class objectClass = CLASS_BEAM);
    virtual ~CBeam();

    CBeam& operator=(CBeam const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`). Retail CBeam redeclares it, hiding
    // CMunition::munitionarch with the identical body.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch

protected:
    // Retail: protected virtual (?init_physics@CBeam@@MAE..., ?expire_safe_time@CBeam@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    virtual Vector GetVelocity() const;  // retail: get_velocity
    virtual float GetMass() const;  // retail: get_mass

    void Move(float dt);  // retail: move
    void SetVelocity(Vector const& vel);  // retail: set_velocity
    Vector const& GetLastPos() const;  // retail: get_last_pos
    char const* GetCollisionGroup() const;  // retail: get_collision_group

    char m_CollisionGroup[8];  // +0xf0  itoa(owner, radix 0x18)
    Vector m_Velocity;         // +0xf8
    Vector m_OriginPos;        // +0x104 first-move snapshot
    Vector m_LastPos;          // +0x110 get_last_pos when bMoved
    unsigned char m_Moved;    // +0x11c (+0x11d..+0x11f: alignment)
};

static_assert(sizeof(CBeam) == 0x120, "CBeam sizeof 0x120");
static_assert(offsetof(CBeam, m_CollisionGroup) == 0xf0, "CBeam+0xf0 colgroup");
static_assert(offsetof(CBeam, m_Velocity) == 0xf8, "CBeam+0xf8 velocity");
static_assert(offsetof(CBeam, m_OriginPos) == 0x104, "CBeam+0x104 origin");
static_assert(offsetof(CBeam, m_LastPos) == 0x110, "CBeam+0x110 last pos");
static_assert(offsetof(CBeam, m_Moved) == 0x11c, "CBeam+0x11c moved");

// CMine: projectile subclass for space mines. Heap size 0xf0 (same as CProjectile).
// Derives from CProjectile directly, NOT from CMunition: CMine's RTTI base array at
// 0x063a87f4 has 7 entries (CMine, CProjectile, CSimple, ...) against CGuided's/CBeam's 8.
struct COMMON_API CMine : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
        // Extends CProjectile::CreateParms with mine-specific fields if any
    };

    // Default argument: CMine::`default constructor closure' (.text:062ac9d0) pushes 0xf.
    explicit CMine(Class objectClass = CLASS_MINE);
    virtual ~CMine();

    CMine& operator=(CMine const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // ?minearch@CMine@@QAEPBUMine@Archetype@@XZ -- not const. 0x06262d50 ICF fold.
    Archetype::CMineArchetype const* Minearch();  // retail: minearch

protected:
    // Retail: protected virtual (?init_physics@CMine@@MAE..., ?expire_safe_time@CMine@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

static_assert(sizeof(CMine) == 0xf0, "CMine sizeof 0xf0 (inherits CProjectile)");

// CCounterMeasure: projectile subclass for countermeasures (chaff/flares).
// Like CMine, derives from CProjectile directly: RTTI base array 0x063a8124 (COL 0x063a8154,
// hierarchy descriptor 0x063a8144, numBaseClasses 7) reads CCounterMeasure, CProjectile,
// CSimple, ... -- no CMunition entry.
struct COMMON_API CCounterMeasure : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
    };

    // Default argument: CCounterMeasure::`default constructor closure' (.text:062a8570)
    // pushes 0x17.
    explicit CCounterMeasure(Class objectClass = CLASS_COUNTER_MEASURE);
    virtual ~CCounterMeasure();

    CCounterMeasure& operator=(CCounterMeasure const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // ?countermeasure_arch@CCounterMeasure@@QAEPBUCounterMeasure@Archetype@@XZ -- not const.
    Archetype::CCounterMeasureArchetype const* CountermeasureArch();  // retail: countermeasure_arch

protected:
    // Retail: protected virtual (?init_physics@CCounterMeasure@@MAE...,
    // ?expire_safe_time@CCounterMeasure@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

static_assert(sizeof(CCounterMeasure) == 0xf0, "CCounterMeasure sizeof 0xf0");
