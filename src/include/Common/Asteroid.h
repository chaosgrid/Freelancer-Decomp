// CAsteroid, the static asteroid of an asteroid field, and CDynamicAsteroid.
//
// Retail: Common.dll, classes CAsteroid and CDynamicAsteroid.

#pragma once

#include "Common/AsteroidArchetype.h"
#include "Common/Simple.h"

// CmnAsteroid::AsteroidField is a distinct, non-CObject subsystem (AsteroidSystem.h).
// CAsteroid only ever stores a back-pointer to it, so a forward declaration is enough here.
namespace CmnAsteroid
{
    class AsteroidField;
}

// CAsteroid: a static asteroid of class CLASS_ASTEROID that a CmnAsteroid::AsteroidCube
// spawns.
struct COMMON_API CAsteroid : public CSimple
{
public:
    // Extends CSimple::CreateParms with fields that Init() copies into the matching members.
    struct CreateParms : CSimple::CreateParms
    {
        unsigned long AsteroidID;
        // The id of the owning asteroid cube: the cube fills it when it populates and Init()
        // copies it to m_CubeID.
        unsigned CubeID;
        bool Mine;
        bool InstantKill;
        CmnAsteroid::AsteroidField const* OwnerField;
    };

    CAsteroid();
    CAsteroid(CAsteroid const& other);
    virtual ~CAsteroid();

    CAsteroid& operator=(CAsteroid const&) = delete;

    // Non-virtual: hides CSimple::Init, which stays in the virtual slot; the cube's spawn
    // loop calls CAsteroid::Init directly.
    void Init(CreateParms const& parms);  // retail: init

protected:
    // Builds a near-immovable IVP body (Mass 1000, linear and angular damping 1e6);
    // velocity and angularVelocity are never applied, as in the original, so asteroids never
    // move.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    // Passes straight to CObject::Update.
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Always the zero vector.
    virtual Vector GetVelocity() const;  // retail: get_velocity

    Archetype::CAsteroidArchetype const* Asteroidarch() const;  // retail: asteroidarch
    // The four accessors are non-const, as in the original.
    unsigned long GetAsteroidID();  // retail: get_asteroid_id
    bool IsMine();  // retail: is_mine
    bool IsInstantKill();  // retail: is_instant_kill
    CmnAsteroid::AsteroidField const* GetOwnerField();  // retail: get_owner_field
    // Stores the star-system id the owning cube passes in (m_SystemID below).
    void SetSystem(unsigned int inSystemID);  // retail: set_system

private:
    // The original has 4 bytes here that only the copy constructor copies; nothing reads them.
    unsigned long m_AsteroidID;
    unsigned m_CubeID;                // owning cube's id (CreateParms::CubeID)
    bool m_Mine;
    bool m_InstantKill;
    // Stored by the owning AsteroidCube before Init() (the cube's system id), not through
    // CreateParms. InitPhysics passes it as PhySys::CreateParms::SystemID.
    unsigned m_SystemID;
    CmnAsteroid::AsteroidField const* m_OwnerField;
};

// CDynamicAsteroid: animated or scripted asteroid-like scenery (CLASS_DYNAMIC_ASTEROID). A
// direct CObject subclass with no data members of its own, unrelated to CAsteroid.
struct COMMON_API CDynamicAsteroid : public CObject
{
public:
    // Init() forwards these fields to the virtual InitPhysics; there is no CSimple-style
    // CreateParms chain because CDynamicAsteroid is not a CSimple.
    struct CreateParms
    {
        unsigned SystemID;
        Vector Velocity;

        Vector AngularVelocity;
    };

    CDynamicAsteroid();
    CDynamicAsteroid(CDynamicAsteroid const& other);
    virtual ~CDynamicAsteroid();

    CDynamicAsteroid& operator=(CDynamicAsteroid const&) = delete;

    // retail: dynamicAsteroidArch
    Archetype::CDynamicAsteroidArchetype const* DynamicAsteroidArch() const;

    // Non-virtual; just forwards to the virtual InitPhysics below.
    void Init(CreateParms const& parms);  // retail: init
    // Mass 1.0, linear damping 1e-5, angular damping (0,0,0); systemID comes from
    // CreateParms rather than a cube (unlike CAsteroid). velocity and angularVelocity are
    // never applied here either.
protected:
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity, unsigned systemID);

public:
    // Passes straight to CObject::Update.
    virtual int Update(float dt, unsigned flags);  // retail: update
};
