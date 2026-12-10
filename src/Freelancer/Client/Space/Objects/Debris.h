// The [Debris] archetype table (debris= in DATA\freelancer.ini's [Data]) and the debris game
// object (CClientDebrisGameobj) that carries a flying wreck piece until it explodes or
// vanishes.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#pragma once

// The piece's CObject is either handed over (CreateDebrisGameobjForObject: explosion shatter
// pieces and parts torn off a CClientEquippedObj) or created from a simple archetype
// (CreateDebrisGameobjFromArch: explosion innards).

#include "GameObj.h"
#include "Common/Archetype.h"
#include "Common/FLIDMaker.h"

class INIReader;

// One [Debris] section (ReadDebrisArch reads it).
struct DebrisArch
{
    // The defaults both builders use -- the section reader's local and the default record.
    DebrisArch();

    float LifetimeMin;    // lifetime = min[, max]; default 0
    float LifetimeMax;     // default FLT_MAX; max < min -> min
    int DeathMethod;       // death_method: "exploding" 0, "vanishing" 1; default 1
    IDString Explosion;   // explosion = nickname (CreateID)
    IDString Trail;       // trail = effect nickname (CreateID)
    float LinearDrag;      // linear_drag
    Vector AngularDrag;    // angular_drag = x, y, z
};

// Read one [Debris] section. A nickname already in the table is kept and,
// unless quiet, FDUMPs the duplicate warning. True only when the section was added.
bool ReadDebrisArch(INIReader* reader, bool quiet);
// Read every [Debris] section of path. Returns how many entries the table
// gained. Caller: DataConfig's debris= (quiet = false).
int LoadDebrisArchFile(char const* path, bool quiet);
// Empty the table (Main.cpp's shutdown).
void ShutdownDebrisArchDB();
// The entry named *nickname, null when there is none.
DebrisArch* FindDebrisArch(IDString const* nickname);
// The default record.
DebrisArch* GetDefaultDebrisArch();

// A flying wreck piece; it explodes or vanishes when its lifetime runs out.
class CClientDebrisGameobj : public CClientGameobj
{
public:
    // m_DeathMethod and the two lifetimes are left for Init.
    CClientDebrisGameobj();
    ~CClientDebrisGameobj() override;

    // Always OBJ_DEBRIS.
    int GetType(Uint& outType) const override;

    void Create(Archetype::CRootArchetype* arch) override;
    // Returns false (the same body as the beam's).
    bool Find(unsigned const& id) override;
    // The object's update, CClientGameobj's update, then the lifetime countdown -- Explode or
    // MarkForRemoval at 0.
    void Update(float dt) override;
    // CClientGameobj's LOD pick; a picked LOD whose low word is below 3, or whose high word is
    // 2 or more, clears m_NeverCulled.
    unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD) override;
    // With an explosion, CAction_Explode into the action list; without one,
    // CClientGameobj::Explode.
    void Explode(Vector const* pos) override;

    // Bind the piece to its [Debris] record -- CClientGameobj::PostCreateInit, the
    // record's lifetime / death method / explosion, the trail effect, the drag, the nebula.
    void Init(DebrisArch const* arch);

private:
    // The original keeps the death method in the base class's m_WatchListed slot; here
    // CClientGameobj owns that byte, so the death method is a field of its own and Init also
    // stores its low byte into m_WatchListed, as the original's store does (the HUD's contact
    // lists read that byte through GetWatchListed).
    int m_DeathMethod;                     // DebrisArch::DeathMethod
    float m_LifetimeMin;                   // DebrisArch::LifetimeMin
    float m_LifetimeMax;                   // DebrisArch::LifetimeMax
    Archetype::Explosion* m_Explosion;     // GetExplosion(DebrisArch::Explosion)
    float m_Remaining;                     // rand between min and max, counts down
    // Constructor 1; PickLOD clears it when the pick is out of view or beyond the LOD range.
    unsigned char m_NeverCulled;
};

// A debris game object around an existing object. Callers: the explosion shatter and
// CClientEquippedObj::SpawnPartDebris.
CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch);
// A debris game object built from a simple archetype at pos, with its own physics body.
// Caller: the explosion innards.
CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos);
