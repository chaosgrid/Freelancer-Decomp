// [DynamicAsteroids]: the manager record a field keeps per section (CliDynamicAsteroid,
// CliAsteroid.h) and the DynamicAsteroid game objects it scatters, fades and recycles around
// the camera.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "CliAsteroid.h"
#include "Space/Objects/GameObj.h"
#include "Common/FLIDMaker.h"

struct CSpaceCamera;

// One dynamic asteroid: a free-flying rock a CliDynamicAsteroid manager places near the camera,
// fades and recycles; shooting it can drop loot.
class CCliDynamicAsteroidGameobj : public CClientGameobj
{
public:
    // m_Alpha is not written.
    explicit CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner);
    // The companion's particle, sound and light released, then CClientGameobj's destructor.
    ~CCliDynamicAsteroidGameobj() override;

    // outType = 0x20000000, returns 0.
    int GetType(Uint& outType) const override;

    // The object of class 0x4001 opened on arch (no narrowing, no null test), m_Nickname = the
    // archetype's nickname.
    void Create(Archetype::CRootArchetype* arch) override;
    // Returns false (the same body as the beam's and the debris's).
    bool Find(unsigned const& id) override;
    // other->OnSurfaceCollisionHit(a, d, this, SUBOBJ_ID_NONE); then an active asteroid hit
    // by a munition explodes at a and, when the shot is the player's and the owner's zone is
    // lootable, may drop loot (IServer::MineAsteroid).
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // Deactivate, collisions off, the companion's effect dropped, then the explosion (process
    // must be PROCESS_NONE) at pos or GetPosition().
    void Explode(Vector const* pos) override;
    // CCliMedAsteroidGameobj's body (CliAsteroidSlot1BcBody).
    virtual unsigned short* Slot1bc(unsigned short* out, unsigned a, unsigned b, unsigned c,
                                    unsigned d);

    // Beam the object to pos with an identity orientation and give it a random
    // velocity (up to maxVelocity per axis, square-biased) and a random angular velocity (up to
    // maxAngularVelocity); the particle's intensity starts at 0. Called from
    // CliDynamicAsteroid::Update.
    void Place(Vector const* pos, float maxVelocity, float maxAngularVelocity);

    // The owning manager, CClientGameobj::m_DynamicAsteroidOwner (the dword that shares its
    // storage with the m_WatchListed byte of the other classes).
    CliDynamicAsteroid* GetOwner() const;
    void SetOwner(CliDynamicAsteroid* owner);

private:
    // The field spawns, places, fades, draws and explodes its asteroid gameobjs through these
    // members.
    friend struct CliDynamicAsteroid;

    // ---- data ---------------------------------------------------------------------------
    unsigned char m_Active;   // set when placed; Explode clears it
    unsigned char m_Placed;   // inside the placement sphere since the last placement
    float m_Alpha;             // the update's fade, the draw's material alpha
    IDString m_Nickname;      // Create: the archetype's nickname
    EffectCompanion m_Companion; // effect companion {arch, ISoundSource*, particle, light}
};
