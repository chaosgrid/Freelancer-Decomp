// The [Debris] archetype table (debris= in DATA\freelancer.ini's [Data], DAT_006754f4) and the
// Debris game object (RTTI .?AVDebris@@) that carries a flying wreck piece until it explodes or
// vanishes.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#pragma once

//   Debris : GameObject   ctor inlined in FUN_00530620 / FUN_005306e0   0xc0
//                         IObjRW 005dddd4, IObjAffect 005ddd54 (GameObject's entries),
//                         CBase 005ddd4c -> FUN_00530130 (body FUN_00530160)
//
// The piece's CObject is either handed over (FUN_00530620: explosion shatter pieces and parts
// torn off an EquippedObj) or created from a simple archetype (FUN_005306e0: explosion
// innards).

#include "Space/client_gameobj.h"
#include "common_archetype.h"
#include "common_id.h"

class INIReader;

// One [Debris] section (FUN_00530a20 reads it). The retail map node keeps the nickname at
// +0x0c and this record at +0x10; 0x24 bytes (nine dwords copied into the node).
struct DebrisArch
{
    // The defaults both retail builders store inline -- the section reader's local and the
    // static initialiser of the default record (LAB_00530960).
    DebrisArch();

    float lifetimeMin;    // +0x00  lifetime = min[, max]; default 0
    float lifetimeMax;     // +0x04  default FLT_MAX (0x7f7fffff); max < min -> min
    int deathMethod;       // +0x08  death_method: "exploding" 0, "vanishing" 1; default 1
    IDString explosion;   // +0x0c  explosion = nickname (CreateID)
    IDString trail;       // +0x10  trail = effect nickname (CreateID)
    float linearDrag;      // +0x14  linear_drag
    Vector angularDrag;    // +0x18  angular_drag = x, y, z
};
static_assert(sizeof(DebrisArch) == 0x24, "Debris archetype 0x24");

// FUN_00530a20 -- read one [Debris] section. A nickname already in the table is kept and,
// unless bQuiet, FDUMPs the duplicate warning. True only when the section was added.
bool ReadDebrisArch(INIReader* reader, bool quiet);
// FUN_00530d20 -- read every [Debris] section of Path. Returns how many entries the table
// gained. Caller: DataConfig's debris= (bQuiet = false).
int LoadDebrisArchFile(char const* path, bool quiet);
// FUN_00530fa0 -- empty the table (main.cpp's shutdown).
void ShutdownDebrisArchDB();
// FUN_005309c0 -- the entry named *Nickname, null when there is none.
DebrisArch* FindDebrisArch(IDString const* nickname);
// FUN_00530a10 -- the default record (DAT_006754d0).
DebrisArch* GetDefaultDebrisArch();

class CClientDebrisGameobj : public CClientGameobj
{
public:
    // Inlined in the two factories. +0xa8..+0xb0 are left for Init.
    CClientDebrisGameobj();
    // FUN_00530160 (this = the CBase sub-object); deleting wrapper FUN_00530130.
    ~CClientDebrisGameobj() override;

    // IObjInspect slot 34 (+0x88), LAB_00530610.
    int GetType(Uint& outType) const override;

    // Slot 90 (+0x168), FUN_005304b0.
    void Create(Archetype::CRootArchetype* arch) override;
    // Slot 91 (+0x16c), FUN_0053f330 (the body Beam shares): returns false.
    bool Find(unsigned const& id) override;
    // Slot 93 (+0x174), LAB_005304d0: the object's update, GameObject's update, then the
    // lifetime countdown -- explode (slot 108) or vanish (slot 87) at 0.
    void Update(float dt) override;
    // Slot 95 (+0x17c), FUN_005300f0: GameObject's LOD pick; a picked LOD whose low word is
    // below 3, or whose high word is 2 or more, clears m_NeverCulled.
    unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD) override;
    // Slot 108 (+0x1b0), LAB_005305a0: with an explosion, Action_Explode into the action list;
    // without one, GameObject's slot 108.
    void Explode(Vector const* pos) override;

    // FUN_005301d0: bind the piece to its [Debris] record -- GameObject's slot 92, the
    // record's lifetime / death method / explosion, the trail effect, the drag, the nebula.
    void Init(DebrisArch const* arch);

    // Retail keeps the death method as the dword at +0xa8, over GameObject's bWatchListed
    // byte; the port's GameObject owns that byte, so the dword moves to +0xac and Init also
    // stores its low byte into bWatchListed the way the retail store does.
    int m_DeathMethod;                     // retail +0xa8  DebrisArch +0x08
    float m_LifetimeMin;                   // retail +0xac  DebrisArch +0x00
    float m_LifetimeMax;                   // retail +0xb0  DebrisArch +0x04
    Archetype::Explosion* m_Explosion;     // retail +0xb4  GetExplosion(record +0x0c)
    float m_Remaining;                     // retail +0xb8  rand between min and max, counts down
    unsigned char m_NeverCulled;          // retail +0xbc  ctor 1; PickLOD clears it when the pick is out of view or
                                         // beyond the LOD range
    unsigned char m_Padbd[3];
};

// FUN_00530620 -- a Debris gameobj around an existing object. Callers: the explosion shatter
// FUN_00536800 and EquippedObj FUN_00533d10.
CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch);
// FUN_005306e0 -- a Debris gameobj built from a simple archetype at Pos, with its own physics
// body. Caller: the explosion innards FUN_00536fb0.
CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos);
