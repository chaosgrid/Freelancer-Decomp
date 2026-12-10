// The client asteroid field's cube map (CliAsteroid::m_CubeMapStorage) and the game object
// (CCliMedAsteroidGameobj) each live CmnAsteroid asteroid of a field cube gets on the client.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Space/Objects/GameObj.h"
#include "Common/AsteroidSystem.h"
#include "Common/Csys.h"

#include <map>

struct CliAsteroid;

// The game object of one live asteroid in an active field cube. It adds no data to
// CClientGameobj; m_WatchListed carries the CmnAsteroid instant-kill flag.
class CCliMedAsteroidGameobj : public CClientGameobj
{
public:
    CCliMedAsteroidGameobj();
    // Only the base destructor.
    ~CCliMedAsteroidGameobj() override;

    // CObject::Find(id, CObject::CLASS_ASTEROID) into m_Object, Advise(true) only when found;
    // returns m_Object != nullptr.
    bool Find(unsigned const& id) override;
    // An instant-kill asteroid (m_WatchListed) touched by a ship (CObject::CLASS_SHIP)
    // explodes at the contact point; anything else goes to CClientGameobj's handler with the
    // same arguments.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // An ordinary asteroid reports through CClientGameobj's handler; an instant-kill one sends
    // IServer::SPBadLandsObjCollision -- in multiplayer only for objects the local player owns.
    void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // Explode once (no action pending) with the explosion archetype, whose process must be
    // PROCESS_NONE; FDUMP warnings otherwise.
    void Explode(Vector const* pos) override;
    // out[0] = 0, out[1] = 0xffff; returns out. The four arguments after out are not read. No
    // freelancer.exe call site reaches it through an asteroid (the callers are Solar's).
    virtual unsigned short* Slot1bc(unsigned short* out, unsigned a, unsigned b, unsigned c,
                                    unsigned d);
};

// The Slot1bc body CCliMedAsteroidGameobj and CCliDynamicAsteroidGameobj share.
unsigned short* CliAsteroidSlot1BcBody(unsigned short* out);

// The value of the field's cube map: one CmnAsteroid cube as the client last saw it, and the
// CCliMedAsteroidGameobj objects of its live asteroids.
struct CliAsteroidCube
{
    // CubeID = 0, CubeSize = 0xfa; Cube, Orient and Pos are left uninitialised.
    CliAsteroidCube();
    // Memberwise.
    CliAsteroidCube(CliAsteroidCube const& other) = default;
    // Every asteroid still in the map gets MarkForRemoval(true) in map order (the
    // ObjDB reap deletes them later), then the inner map is destroyed.
    ~CliAsteroidCube();

    CliAsteroidCube& operator=(CliAsteroidCube const&) = delete;

    // One CmnAsteroid change event for this cube: an active cube creates the
    // CCliMedAsteroidGameobj for a new asteroid id, an inactive one releases it (FDUMP warnings for a
    // duplicate / an unknown id).
    void ApplyEvent(CmnAsteroid::AsteroidMarker const* event);

    CmnAsteroid::AsteroidCube* Cube;   // FindCube
    unsigned long CubeID;               // AsteroidCube::GetID
    Matrix Orient;                      // the cube's orientation
    Vector Pos;                         // the cube's position
    int CubeSize;                       // the field's m_CubeSize
    // The CCliMedAsteroidGameobj objects by asteroid id.
    std::map<unsigned long, CCliMedAsteroidGameobj*> Asteroids;
};

// CliAsteroid::m_CubeMapStorage: the cubes by cube id. A std::map constructed in place in
// the 0x14 bytes the original's map takes.
typedef std::map<unsigned long, CliAsteroidCube> CliAsteroidCubeMap;

