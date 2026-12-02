// [DynamicAsteroids]: the manager record a field keeps per section (FCliDynamicAsteroid,
// cli_asteroid.h, 0xe8) and the DynamicAsteroid game objects it scatters, fades and recycles
// around the camera.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

//   DynamicAsteroid : GameObject   ctor inlined in FUN_00526650, 0xc8 bytes
//                                  IObjRW 005dccdc (112 slots), IObjAffect 005dcc5c (GameObject's
//                                  entries), CBase 005dcc50 -> FUN_00525110 (body FUN_00525140)
// RTTI .?AVDynamicAsteroid@CliAsteroid@@. Slots other than 34 (get_type), 90, 91, 101, 108 and
// the new 111 are GameObject's (vtable 005de7ec).

#include "Space/Environment/cli_asteroid.h"
#include "Space/client_gameobj.h"
#include "common_id.h"

struct CSpaceCamera;

class CCliDynamicAsteroidGameobj : public CClientGameobj
{
public:
    // Inlined in FUN_00526650 after FUN_005392d0(9). Alpha (+0xb0) is not written.
    explicit CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner);
    // FUN_00525140 (this = the CBase sub-object), deleting wrapper FUN_00525110: the
    // companion's particle, sound and light released, then GameObject's destructor.
    ~CCliDynamicAsteroidGameobj() override;

    // IObjInspect 34 +0x88 LAB_00525690: *OutType = 0x20000000, returns 0.
    int GetType(Uint& outType) const override;

    // 90 +0x168 FUN_005251d0: the object of class 0x4001 opened on Arch (no narrowing, no null
    // test), +0xb4 = the archetype's nickname.
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_0053f330: returns false (Beam's and Debris's body).
    bool Find(unsigned const& id) override;
    // 101 +0x194 LAB_00525480: Other->OnSurfaceCollisionHit(A, D, this, SUBOBJ_ID_NONE); then
    // an active asteroid hit by a munition ((class & 7) == 7) explodes at A and, when the shot
    // is the player's and the owner's zone is lootable, may drop loot (IServer::MineAsteroid).
    void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d) override;
    // 108 +0x1b0 LAB_005255e0: deactivate, collisions off, the companion's effect dropped,
    // then the explosion (process must be 2) at Pos or get_position().
    void Explode(Vector const* pos) override;
    // 111 +0x1bc LAB_005250f0: MedAsteroid's body (CliAsteroidSlot1BcBody).
    virtual unsigned short* Slot1bc(unsigned short* out, unsigned a, unsigned b, unsigned c,
                                    unsigned d);

    // FUN_00525200 -- beam the object to Pos with an identity orientation and give it a random
    // velocity (up to MaxVelocity per axis, square-biased) and a random angular velocity (up to
    // MaxAngularVelocity); the particle's intensity starts at 0. Called from
    // FCliDynamicAsteroid::Update.
    void Place(Vector const* pos, float maxVelocity, float maxAngularVelocity);

    // +0xa8 -- the owning manager. Retail stores the dword over GameObject's bWatchListed byte
    // and its three pad bytes; the port keeps that storage.
    CliDynamicAsteroid* GetOwner() const;
    void SetOwner(CliDynamicAsteroid* owner);

    // ---- data ---------------------------------------------------------------------------
    unsigned char m_Active;   // +0xac  set when placed; Explode clears it
    unsigned char m_Placed;   // +0xad  inside the placement sphere since the last placement
    unsigned char m_Padae[2];
    float m_Alpha;             // +0xb0  the update's fade, the draw's material alpha
    IDString m_Nickname;      // +0xb4  slot 90: the archetype's nickname
    void* m_Companion[4];      // +0xb8  effect companion {arch, ISoundSource*, particle, light}
};
static_assert(offsetof(CCliDynamicAsteroidGameobj, m_Active) == 0xac, "DynamicAsteroid +0xac");
static_assert(offsetof(CCliDynamicAsteroidGameobj, m_Alpha) == 0xb0, "DynamicAsteroid +0xb0");
static_assert(offsetof(CCliDynamicAsteroidGameobj, m_Nickname) == 0xb4, "DynamicAsteroid +0xb4");
static_assert(offsetof(CCliDynamicAsteroidGameobj, m_Companion) == 0xb8, "DynamicAsteroid +0xb8");
static_assert(sizeof(CCliDynamicAsteroidGameobj) == 0xc8,
              "DynamicAsteroid sizeof 0xc8 (operator new(0xc8))");
