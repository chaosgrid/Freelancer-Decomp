// The projectile classes: CProjectile, CMunition, CGuided, CBeam, CMine and CCounterMeasure.
//
// Retail: Common.dll, classes CProjectile, CMunition, CGuided, CBeam, CMine and
// CCounterMeasure.

#pragma once

#include "Common/EquipmentArchetype.h"
#include "Common/Explosion.h"
#include "Common/Simple.h"

// The projectile base: CSimple plus the owner, the lifetime and the owner-safe time.
struct COMMON_API CProjectile : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned OwnerID = 0; // -> m_OwnerID
    };

    explicit CProjectile(Class objectClass);
    virtual ~CProjectile();

    CProjectile& operator=(CProjectile const&) = delete;

    // ExpireSafeTime is pure: CBeam, CGuided, CMine and CCounterMeasure each supply one.
    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetDead();  // retail: set_dead
    virtual void ExpireSafeTime() = 0;

    Archetype::CProjectileArchetype const* Projarch() const;  // retail: projarch
    unsigned int const& GetOwner() const;  // retail: get_owner
    bool IsAlive() const;  // retail: is_alive
    bool IsOwnerSafe() const;  // retail: is_owner_safe
    float GetLifetime() const { return m_Lifetime; }

private:
    unsigned m_OwnerID;
    float m_Lifetime;          // from the archetype's Lifetime
    float m_OwnerSafeTime;     // from the archetype's OwnerSafeTime
};

// CMunition: the layer between CProjectile and the guided and beam weapons. It has no fields
// of its own, overrides nothing and adds only Munitionarch(). CGuided and CBeam derive from
// it; CMine and CCounterMeasure derive from CProjectile directly.
struct COMMON_API CMunition : public CProjectile
{
public:
    explicit CMunition(Class objectClass);
    virtual ~CMunition();

    CMunition& operator=(CMunition const&) = delete;

    // No null check, as in the original.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch
};

// A guided missile: CMunition plus the target watch, the subtarget and the motor state.
struct COMMON_API CGuided : public CMunition
{
public:
    struct COMMON_API CreateParms : CProjectile::CreateParms
    {
        // User-declared so that no implicit move members are generated and exported: the
        // original has none and exports exactly the default constructor and copy assignment.
        CreateParms& operator=(CreateParms const&) = default;

        IObjRW* Target = nullptr;
        unsigned short SubTarget = 0;
    };

    explicit CGuided(Class objectClass = CLASS_GUIDED);
    virtual ~CGuided();

    CGuided& operator=(CGuided const&) = delete;

    void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update

protected:
    // Protected, as in the original.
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
    // The same range and cone test for an arbitrary seeker position, forward and munition
    // archetype: true when |target - from| < SeekerRange and the unit direction's dot with
    // forward is >= SeekerFovCos.
    // retail: seeker_can_see
    static bool __cdecl SeekerCanSee(Vector const& from, Vector const& target, Vector const& forward,
                                       Archetype::CMunitionArchetype const* arch);

    BaseWatcher const& GetTargetWatch() const { return m_TargetWatch; }
    // The watcher store alone (SetTarget checks the archetype first).
    void WatchTarget(CWatchable const* target) { m_TargetWatch.Set(target); }
    // The member store alone (SetSubTarget checks the archetype first).
    void StoreSubTarget(unsigned short subTargetID) { m_SubTarget = subTargetID; }
    float GetSeekerElapsed() const { return m_SeekerElapsed; }

private:
    BaseWatcher m_TargetWatch;                  // watches the target's CWatchable
    unsigned short m_SubTarget;
    Archetype::MotorData const* m_MotorArch;
    float m_SeekerElapsed;
};

// A beam: CMunition plus its collision group, velocity and move positions. It has no physics
// body.
struct COMMON_API CBeam : public CMunition
{
public:
    explicit CBeam(Class objectClass = CLASS_BEAM);
    virtual ~CBeam();

    CBeam& operator=(CBeam const&) = delete;

    // CBeam redeclares it, as in the original, hiding CMunition::Munitionarch with the same
    // body.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch

protected:
    // Protected, as in the original.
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
    // m_LastPos as stored (GetLastPos falls back to the position while m_Moved is 0).
    Vector const& GetStoredLastPos() const { return m_LastPos; }
    unsigned char GetMoved() const { return m_Moved; }

private:
    char m_CollisionGroup[8];  // _itoa of the owner id, radix 24
    Vector m_Velocity;
    Vector m_OriginPos;        // snapshot at the first move
    Vector m_LastPos;          // GetLastPos once m_Moved is set
    unsigned char m_Moved;
};

// CMine: projectile subclass for space mines. Derives from CProjectile directly, not from
// CMunition.
struct COMMON_API CMine : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
        // Extends CProjectile::CreateParms with mine-specific fields if any
    };

    explicit CMine(Class objectClass = CLASS_MINE);
    virtual ~CMine();

    CMine& operator=(CMine const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // Not const, as in the original.
    Archetype::CMineArchetype const* Minearch();  // retail: minearch

protected:
    // Protected, as in the original.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

// CCounterMeasure: projectile subclass for countermeasures (chaff/flares). Like CMine, derives
// from CProjectile directly.
struct COMMON_API CCounterMeasure : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
    };

    explicit CCounterMeasure(Class objectClass = CLASS_COUNTER_MEASURE);
    virtual ~CCounterMeasure();

    CCounterMeasure& operator=(CCounterMeasure const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // Not const, as in the original.
    Archetype::CCounterMeasureArchetype const* CountermeasureArch();  // retail: countermeasure_arch

protected:
    // Protected, as in the original.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};
