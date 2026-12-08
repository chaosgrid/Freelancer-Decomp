// CAsteroid, the static asteroid of an asteroid field, and CDynamicAsteroid.
//
// Retail: Common.dll, classes CAsteroid and CDynamicAsteroid.

#pragma once

#include "Common/AsteroidArchetype.h"
#include "Common/Simple.h"

// CmnAsteroid::CAsteroidField is a distinct, non-CObject subsystem (AsteroidSystem.h).
// CAsteroid only ever stores a back-pointer to it, so a forward declaration is enough here.
namespace CmnAsteroid
{
    class AsteroidField;
}

// CAsteroid: static asteroid rock spawned by CmnAsteroid::CAsteroidCube. A CSimple subclass
// (ObjectClass 0x1003): its ctor (0x062a2840) calls CSimple::CSimple(this, 0x1003) and the
// factory allocates 0xfc. CLoot calls to the symbol "CAsteroid::asteroidarch" are the
// shared ICF fold of every `MOV EAX,[this+0x88]` arch() accessor, not inheritance.
//
// CDynamicAsteroid (below) is unrelated: its ctor calls CObject::CObject(this, 0x4001)
// directly and operator_new(0x9c) == sizeof(CObject), so it adds no data members.
struct COMMON_API CAsteroid : public CSimple
{
public:
    // CAsteroid::init 0x428f0. init() extends CSimple::CreateParms with fields copied
    // straight into the matching CAsteroid+0xe8.. members below.
    // Retail size 0x6c.
    struct CreateParms : CSimple::CreateParms
    {
        unsigned long AsteroidID;    // +0x5c -> this+0xe8
        // The id of the owning asteroid cube: the cube's populate fills it (.text:062a6331)
        // and init() copies it to this+0xec (.text:062a290a).
        unsigned CubeID;             // +0x60 -> this+0xec
        bool Mine;                  // +0x64 -> this+0xf0 (CAsteroid::is_mine)
        bool InstantKill;           // +0x65 -> this+0xf1 (CAsteroid::is_instant_kill) (+0x66/+0x67: alignment)
        CmnAsteroid::AsteroidField const* OwnerField; // +0x68 -> this+0xf8 (get_owner_field)
    };

    CAsteroid();
    CAsteroid(CAsteroid const& other);
    virtual ~CAsteroid();

    CAsteroid& operator=(CAsteroid const&) = delete;

    // 0x062a28f0. Non-virtual: hides CSimple::init (the +0x80 slot at 0639dc14 is still
    // CSimple::init); the cube's spawn loop calls CAsteroid::init by name.
    void Init(CreateParms const& parms);  // retail: init

protected:
    // 0x062a2930. Builds a near-immovable IVP body (Mass 1000, linear and angular damping
    // 1e6); retail never applies Velocity/AngularVelocity, so asteroids never move.
    // Retail: ?init_physics@CAsteroid@@MAEXABVVector@@0@Z (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    // 0x062a28e0. Trivial passthrough (COMDAT-folded with CDynamicAsteroid::update).
    virtual int Update(float dt, unsigned flags);  // retail: update
    // 0x063623d0. COMDAT-folded with CSolar::get_velocity: always the zero vector.
    virtual Vector GetVelocity() const;  // retail: get_velocity

    Archetype::CAsteroidArchetype const* Asteroidarch() const;  // retail: asteroidarch
    // Retail's four accessors are non-const (?get_asteroid_id@CAsteroid@@QAEKXZ etc.):
    // .text:062a22b0 / 062a22c0 / 062a22d0 / 062a22e0.
    unsigned long GetAsteroidID();  // retail: get_asteroid_id
    bool IsMine();  // retail: is_mine
    bool IsInstantKill();  // retail: is_instant_kill
    CmnAsteroid::AsteroidField const* GetOwnerField();  // retail: get_owner_field
    // .text:0629d4d0 (ICF-folded with CLoot::set_contents_hit_pts): `MOV [this+0xf4],EAX`.
    // Stores the star-system id the owning cube passes in (SystemId below).
    void SetSystem(unsigned int inSystemID);  // retail: set_system

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // The original has 4 bytes here (+0xe4) that only the copy constructor copies; nothing reads them.
    unsigned long m_AsteroidID;       // +0xe8
    unsigned m_CubeID;                // +0xec  owning cube's id (CreateParms::CubeId)
    bool m_Mine;                     // +0xf0
    bool m_InstantKill;              // +0xf1
    // Stored by the owning CAsteroidCube before init() (the cube's SystemId, cube+0x50), not
    // through CreateParms. init_physics passes it as PhySys::CreateParms::SystemId.
    unsigned m_SystemID;              // +0xf4
    CmnAsteroid::AsteroidField const* m_OwnerField;  // +0xf8
};

// CDynamicAsteroid: animated/scripted asteroid-like scenery (ObjectClass 0x4001). A direct
// CObject subclass with no data members of its own (see CAsteroid above).
// Retail size 0x9c.
struct COMMON_API CDynamicAsteroid : public CObject
{
public:
    // CDynamicAsteroid::init (0x42a70) forwards straight into its own virtual init_physics,
    // passing pieces of this struct -- there's no CSimple-style CreateParms chain since
    // CDynamicAsteroid isn't a CSimple.
    // Retail size 0x1c.
    struct CreateParms
    {
        unsigned SystemID;          // +0x00
        Vector Velocity;            // +0x04

        Vector AngularVelocity;     // +0x10
    };

    CDynamicAsteroid();
    CDynamicAsteroid(CDynamicAsteroid const& other);
    virtual ~CDynamicAsteroid();

    CDynamicAsteroid& operator=(CDynamicAsteroid const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`).
    // retail: dynamicAsteroidArch
    Archetype::CDynamicAsteroidArchetype const* DynamicAsteroidArch() const;

    // 0x062a2a70. Non-virtual; just forwards to the virtual init_physics below.
    void Init(CreateParms const& parms);  // retail: init
    // 0x062a2a90. Mass 1.0, linearDamping 1e-5, angularDamping (0,0,0);
    // SystemId comes from CreateParms rather than a cube (unlike CAsteroid).
    // Retail never applies Velocity/AngularVelocity here either.
    // Retail: ?init_physics@CDynamicAsteroid@@MAEXABVVector@@0I@Z (M = protected virtual).
protected:
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity, unsigned systemID);

public:
    // Vtable slot 0639dc8c is COMDAT-folded with CAsteroid::update (a CObject::update
    // passthrough).
    virtual int Update(float dt, unsigned flags);  // retail: update
};
