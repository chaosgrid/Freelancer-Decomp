// CmnAsteroid: the asteroid field simulation of Common.dll, the grid of cubes that spawns and
// culls asteroids.
//
// Distinct from the CAsteroid / CDynamicAsteroid object classes in common_cobject.h. Retail's VC6
// std::list / std::map node layouts are replaced by real std::map / std::list containers with the
// same observable behavior, so most classes carry no layout static_assert.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp (062a2ff0..062a6190).

#pragma once

#include "common_exports.h"
#include "common_cobject.h"
#include "common_net.h"

#include <list>
#include <map>
#include <vector>

// CmnAsteroid: the asteroid FIELD simulation (0x062a2ff0-0x062a6190). Distinct from the
// CAsteroid / CDynamicAsteroid *object* classes in common_cobject.h -- this namespace owns
// the grid of cubes that spawn and cull them.
//
// No retail ABI: retail's VC6 std::list / std::map node layouts are replaced by real std::map /
// std::list containers with the same observable behavior (as for CArchGrpTraverser), so
// most classes below carry no layout static_assert.
class INIReader;
struct IObjDB;
struct IObjRW;

namespace CmnAsteroid
{
    // One per cube (CAsteroidField::update, 0x062a52a0).
    // CUBE_STATE_ACTIVE (1): populate_asteroids_internal stamps it on a freshly inserted cube
    // before CAsteroidCube::init() populates it; its existing-cube path treats 1 like 2
    // (Near) and leaves the cube alone. update() only transitions cubes out of
    // CUBE_STATE_UNKNOWN.
    enum CubeState
    {
        CUBE_STATE_UNKNOWN = 0,
        CUBE_STATE_ACTIVE = 1,
        CUBE_STATE_NEAR = 2,
        CUBE_STATE_FAR = 3,
    };

    // CmnAsteroid::compute_cube_orientation (0x062a4010) indexes each axis with
    // a 0..3 random value into a 4-entry preset list; CAsteroidField's ctor (0x062a4660)
    // initializes the default list for all 3 axes to exactly {0, PI/2, PI, 3*PI/2}
    // (0x50-0x5c / 0x60-0x6c / 0x70-0x7c), i.e. axis-aligned "snap" rotations.
    struct AxisRotations
    {
        float angles[3][4];
    };

    static_assert(sizeof(AxisRotations) == 0x30, "CmnAsteroid::AxisRotations sizeof 0x30");

    // CmnAsteroid::closest_cube_coord (0x062a2ff0). Snaps Coord to the nearest
    // multiple of CubeSize plus/minus HalfSize depending on sign.
    // retail: closest_cube_coord
    COMMON_API int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize);

    // CmnAsteroid::compute_cube_id (0x062a6010). Packs a position's 128-unit
    // grid coordinate into a single id: bit 0x15+ = X (11 bits + sign), bits 10-0x14 = Z
    // (10 bits + sign folded into bit 10), bits 0-9 = Y (9 bits + sign folded into bit
    // 0x200). Returns 0 if any axis falls outside the packable range.
    COMMON_API unsigned long __cdecl ComputeCubeID(Vector const& pos);  // retail: compute_cube_id

    // CmnAsteroid::compute_cube_orientation (0x062a4010; Ghidra drops the ftol() arguments,
    // so read from the listing). Reseeds a CRT-rand-style
    // LCG directly from Seed (bypassing the process-wide rand() stream), burns 0-3 extra
    // steps, then (unless Freq < 0) rolls one probability draw against Freq and bails
    // returning false on failure. On success draws one axis-preset index per axis from
    // Rot and composes three row-mixing rotations (rows 1&2, then 0&2, then 0&1) directly
    // into *InOutOrient -- so the caller must pre-initialize *InOutOrient (retail always
    // passes an identity matrix here; composing 90-degree-multiple presets onto identity
    // is what gives CAsteroidField its axis-aligned cube "snap" rotations).
    // retail: compute_cube_orientation
    COMMON_API bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* inOutOrient, AxisRotations const& rot, float freq);

    // CAsteroidField::load's "[LootableZone]" record: operator_new(0x28) per block, four
    // ID_String::clear() at +0x00..+0x0c, then dwords 1/1/1/1/100/1 at +0x10..+0x24.
    // The dynamic_loot_* keys fill +0x04/+0x0c/+0x18/+0x1c/+0x24. Retail quirk: the
    // asteroid_loot_* keys are matched by bare is_value() calls with no store, so
    // +0x00/+0x08/+0x10/+0x14/+0x20 keep their defaults; they still reach the target zone's
    // IZone slot +0x8c with the rest of the record.
    struct LootableZoneEntry
    {
        IDString asteroidLootContainerID;  // +0x00, default-cleared; "asteroid_loot_container" recognized-but-dead (see above)
        IDString dynamicLootContainerID;   // +0x04, "dynamic_loot_container"
        IDString asteroidLootCommodityID;  // +0x08, default-cleared; "asteroid_loot_commodity" recognized-but-dead (see above)
        IDString dynamicLootCommodityID;   // +0x0c, "dynamic_loot_commodity"
        int asteroidLootCountMin;           // +0x10, default 1; "asteroid_loot_count" recognized-but-dead (see above)
        int asteroidLootCountMax;           // +0x14, default 1; ditto
        int dynamicLootCountMin;            // +0x18, "dynamic_loot_count" value 0, clamped >=1 then min(Min,Max)
        int dynamicLootCountMax;            // +0x1c, "dynamic_loot_count" value 1, clamped >=1
        int asteroidLootDifficulty;         // +0x20, default 100; "asteroid_loot_difficulty" recognized-but-dead (see above)
        int dynamicLootDifficulty;          // +0x24, "dynamic_loot_difficulty", clamped [1,100]
    };

    static_assert(sizeof(LootableZoneEntry) == 0x28, "CmnAsteroid::LootableZoneEntry sizeof 0x28");

    class AsteroidField;

    // One node of CAsteroidField's spawn list (retail field+4 Head / +8 Count, a VC6
    // circular list with a 0x40-byte sentinel from the ctor). load()'s "asteroid" key builds
    // one 0x40-byte node per rock and appends it via FUN_062a6930; CAsteroidCube::init walks
    // the list to spawn one CAsteroid per node. Ported as std::list<AsteroidCubeArchEntry>
    // (entries never move, which matters because each one releases its archetype).
    //
    // Lifetime (retail): load() builds a temporary entry {Arch 0, Extent 0, Orient identity
    // (FUN_062748a0), flags 0}, appends a plain copy (FUN_062a6930, no AddRef), destroys the
    // temporary (its Arch is 0, so nothing happens -- .text:062a4b05..062a4b18), then stores
    // the archetype into the new node with a raw MOV. Destroying a node releases its archetype
    // (FUN_062a69f0 .text:062a6a15..062a6a1c: Arch != 0 -> Archetype::Root::Release), which
    // balances the Root::load() that load() performed. Copies (the field copy ctor,
    // FUN_062a6980) are plain as well, so a copied list releases the same archetypes again,
    // as in retail.
    struct AsteroidCubeArchEntry
    {
        // .text:062a4ab0..062a4add: the temporary's initial state.
        AsteroidCubeArchEntry()
            : arch(nullptr)
            , extent{0.0f, 0.0f, 0.0f}
            , mine(false)
            , instantKill(false)
        {
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }

        // FUN_062a69f0's per-node step: release the archetype when one is set.
        ~AsteroidCubeArchEntry()
        {
            if (arch != nullptr)
                arch->Release();
        }

        AsteroidCubeArchEntry(AsteroidCubeArchEntry const&) = default;
        AsteroidCubeArchEntry& operator=(AsteroidCubeArchEntry const&) = default;

        Archetype::CAsteroidArchetype* arch;   // node+0x08
        // Per-axis placement offset of this rock within the cube: INI values 1/2/3, clamped
        // to [-1,1], then pre-scaled by half the field's cube size at load() time (see the
        // "asteroid" key's handling in CAsteroidField::load, common_casteroidfield.cpp). Combined
        // with the cube's own Orient via CAsteroidCube::init's TransformMatrix-equivalent call
        // to get the rock's final world-space offset from the cube center.
        Vector extent;                // node+0x0c..0x14
        // Per-rock orientation offset, composed from INI values 4/5/6 (Euler angles in
        // degrees) via the exact same row-mixing math as compute_cube_orientation (see
        // CAsteroidField::load). Combined with the cube's own Orient via CAsteroidCube::init's
        // MulMatrix-equivalent call to get the rock's final world orientation.
        Matrix orient;                 // node+0x18..0x3c
        bool mine;                    // node+0x3c
        bool instantKill;             // node+0x3d
    };

    // Retail's CAsteroidCube::init takes `struct CmnAsteroid::AsteroidCubeArch *`
    // (?init@CAsteroidCube@CmnAsteroid@@QAEXABVVector@@KPAUAsteroidCubeArch@2@ABUAxisRotations@2@M@Z)
    // and its only caller passes the CAsteroidField pointer itself (.text:062a5d44 PUSH ESI,
    // ESI = the field), while init reads the entry list's head at param+4 (.text:062a62eb).
    // CAsteroidField has no vftable, so the AsteroidCubeArch object sits at the field's
    // offset 0 and holds the entry list. A base class and a first member are
    // indistinguishable in the listing; the port uses a base so the field converts to it
    // implicitly, as the retail call does.
    struct AsteroidCubeArch
    {
        std::list<AsteroidCubeArchEntry> archList;
        // Retail +0x0c: the cube size the entries' extents are scaled by. CAsteroidField::load
        // and set_cube_size store the field's cube size here as well as in CubeSize (MOV
        // [ESI+0x44],EAX / MOV [ESI+0xc],EAX), load's "asteroid" key reads it back (FILD
        // [this+0x0c] * 0.5) and the copy ctor copies it (.text:062a3443); the default ctor
        // leaves it unwritten.
        int archCubeSize;
    };

    // CmnAsteroid::asteroid_marker (struct, mangled Uasteroid_marker@CmnAsteroid@@): one
    // node of the singly linked "changes" list CAsteroidCube::get_changes builds per live
    // asteroid and CAsteroidField::get_changes concatenates over every cube. 0x14 bytes
    // (operator_new(0x14), .text:062a6601). Server.dll (.text:06d044a3) and freelancer.exe
    // (.text:0052215d) read the list; Common frees it in CAsteroidField::flush_changes.
    // Field names are this port's; the offsets and sources are the stores at
    // .text:062a6627-062a6665.
    struct AsteroidMarker  // retail: asteroid_marker
    {
        // Inlined at .text:062a660f-062a6620: every field zeroed.
        AsteroidMarker()
            : cubeID(0)
            , asteroidID(0)
            , objID(0)
            , cubeActive(false)
            , mine(false)
            , instantKill(false)
            , next(nullptr)
        {
        }
        // FUN_062a56e0 (scalar deleting dtor, recursive): deletes the rest of the chain.
        ~AsteroidMarker()
        {
            if (next != nullptr)
                delete next;
        }

        unsigned long cubeID;       // +0x00  owning cube's id (cube+0x08)
        unsigned long asteroidID;   // +0x04  CAsteroid::AsteroidId (+0xe8)
        unsigned objID;             // +0x08  CSimple::Id (+0xb0)
        bool cubeActive;           // +0x0c  cube State == CUBE_STATE_ACTIVE
        bool mine;                 // +0x0d  CAsteroid::bMine (+0xf0)
        bool instantKill;          // +0x0e  CAsteroid::bInstantKill (+0xf1)
        AsteroidMarker* next;      // +0x10
    };

    // CmnAsteroid::CAsteroidCube: one grid cell of a CAsteroidField (the map node holds it
    // at node+0x10). Retail layout: m_StateTimer +0x00, Owner +0x04, CubeId +0x08, Orient +0x0c,
    // Pos +0x30, Size +0x3c, State +0x40 (a full dword), Asteroids list head +0x48 / count
    // +0x4c, SystemId +0x50 (also the SystemId of every CAsteroid spawned here),
    // m_Empty +0x54. The byte at +0x44 is written with stale register data by the
    // CAsteroidField*-taking ctor and never read; not modeled. ~CAsteroidCube (0x062a6190)
    // releases each asteroid then clears the list. The port's member order is not retail's.
    class COMMON_API AsteroidCube  // retail: CAsteroidCube
    {
    public:
        // 0x062a6150 (??0CAsteroidCube@CmnAsteroid@@QAE@PAVCAsteroidField@1@@Z).
        // The "shell" ctor populate_asteroids_internal uses when it inserts a brand new
        // cube into the field's map: stamps the owning field, zeroes State/count, and
        // leaves CubeId/Orient/Pos/SystemId to be filled in by the following init() call.
        explicit AsteroidCube(AsteroidField* ownerField);
        ~AsteroidCube();

        // Retail accessors are all non-const (QAE): get_pos .text:062a3020, get_orient
        // .text:062a3040, get_id .text:062a66a0 (MOV EAX,[this+8]), get_state .text:062a6690
        // (MOV EAX,[this+0x40]), set_size .text:062a66b0 (MOV [this+0x3c],arg).
        Vector GetPos();  // retail: get_pos
        Matrix GetOrient();  // retail: get_orient
        unsigned long GetID();  // retail: get_id
        CubeState GetState();  // retail: get_state
        void SetSize(int sizeValue);  // retail: set_size
        void SetSystem(unsigned systemID);  // retail: set_system
        void SetState(CubeState state);  // retail: set_state

        // .text:062a6260. Stamps CubeId/Pos/m_StateTimer and rolls this cube's snap-rotation
        // via compute_cube_orientation; on success, walks archList and spawns one CAsteroid
        // per entry. The rock's offset is CI3DMathEngine +0x2c TransformMatrix (Orient times
        // the entry's Extent), fed to compute_asteroid_id and then added to Pos; its
        // orientation is +0x20 MulMatrix (Orient times the entry's Orient). Both go through
        // Acquire3DMathEngine() (retail DAT_063fc2b4 / FUN_06391cf0).
        // retail: init
        void Init(Vector const& pos, unsigned long cubeIDValue, AsteroidCubeArch* cubeArch, AxisRotations const& rot, float freq);

        // .text:062a65c0 (ordinal 2665). Null for an empty cube (m_Empty, +0x54) and for any
        // State other than CUBE_STATE_ACTIVE/CUBE_STATE_FAR; otherwise one freshly allocated
        // asteroid_marker per live asteroid, linked in list order, head returned.
        AsteroidMarker* GetChanges();  // retail: get_changes

        unsigned long m_CubeID;
        // Owning field's back-pointer (retail +0x04); stamped by both the
        // CAsteroidField*-taking ctor and init(), read back by init()'s spawn loop when
        // building each new asteroid's CreateParms::OwnerField.
        AsteroidField* m_Owner;
        Matrix m_Orient;
        Vector m_Pos;
        // Retail cube+0x3c: the cube's edge size. Named by its exported setter set_size
        // (.text:062a66b0: MOV [this+0x3c],arg). CAsteroidField::populate_asteroids_internal
        // stores the field's CubeSize (field+0x44) here right after the map insert
        // (.text:062a5d2b-062a5d2e, set_size inlined). No reader found in Common.dll.
        int m_Size;
        CubeState m_State;
        // Elapsed-time accumulator backing CAsteroidField::update's CUBE_STATE_UNKNOWN ->
        // CUBE_STATE_NEAR/Far transition. Retail offset +0x00.
        float m_StateTimer;
        unsigned m_SystemID;
        std::list<CObject*> m_Asteroids;
        // Retail cube+0x54: init() stores !compute_cube_orientation(...) here
        // (.text:062a62cc-062a62d2, NEG/SBB/INC) and skips the spawn loop when it is set;
        // get_changes returns null for such a cube (.text:062a65c8).
        bool m_Empty;

    private:
        // 0x062a66c0. Packs Pos into a 20-bit local asteroid id (10 bits per
        // axis: abs(round(coord)) >> 1, sign folded into bit 9) via the same
        // truncate-with-epsilon convention as CAsteroidField::create_cube_id/
        // closest_cube_pos. Pure function of Pos -- does not read/write any CAsteroidCube
        // state despite being a member. Returns false (leaving OutId untouched) if any
        // axis doesn't fit in 10 bits.
        // retail: compute_asteroid_id
        bool ComputeAsteroidID(Vector const& pos, unsigned long& outID);
    };

    // CmnAsteroid::CAsteroidField (0x062a4660 ctor .. 0x062a5e50 Release). Owns a
    // grid of CAsteroidCube (retail: RB-tree keyed by CmnAsteroid::compute_cube_id,
    // ported as std::map), plus field-wide spawn parameters and an optional exclusion
    // zone.
    class COMMON_API AsteroidField : public AsteroidCubeArch  // retail: CAsteroidField
    {
    public:
        AsteroidField();
        ~AsteroidField();

        // .text:062a4940. Stores the cube size (+0x44 and +0x0c), then parses [Cube]
        // (x/y/zaxis_rotation, asteroid -> archList), [Exclusion Zones] (m_ExclusionMgr) and
        // [LootableZone] (a heap LootableZoneEntry handed to the zone's slot +0x8c, the zone
        // appended to m_LootZones).
        void Load(INIReader& reader, int cubeSize);  // retail: load

    private:
        // Private in retail (?update@CAsteroidField@CmnAsteroid@@AAEXM@Z); its one caller is
        // CAsteroidSystem::update (CALL at .text:062a45e4), a friend.
        friend class AsteroidSystem;
        // .text:062a52a0: every CUBE_STATE_UNKNOWN cube accumulates Dt into m_StateTimer and turns
        // Far above 3.0f, Near otherwise.
        void Update(float dt);  // retail: update

    public:

        // The field's zone (+0x28, set by set_zone from the exe's CliAsteroid load) answers
        // these through Universe::IZone slots +0x00 (immersion), +0x10 (position), +0x30
        // (radius) and +0x40 (extent along a direction). With no zone: 1.0f / true / 1.0f.
        // .text:062a53a0: the zone's immersion at Pos.
        float GetImmersion(Vector const& pos);  // retail: get_immersion
        // .text:062a53c0: Pos lies within (CubeSize + m_FillDist) * 1.74 of the zone surface.
        bool NearField(Vector const& pos);  // retail: near_field
        // .text:062a54e0: 1 - (distance outside the surface) / Dist, 0 when farther than Dist;
        // Dist <= 0 defaults to (m_FillDist + CubeSize) * 1.2.
        float NearFieldFraction(Vector const& pos, float dist);  // retail: near_field_fraction

        // CmnAsteroid::CAsteroidField::create_cube_id (0x062a3270). Snaps Pos to
        // this field's cube grid (via closest_cube_coord using CubeSize/HalfSize) and
        // returns the packed id for that cube via compute_cube_id.
        unsigned long CreateCubeID(Vector const& pos);  // retail: create_cube_id

        // CmnAsteroid::CAsteroidField::closest_cube_pos (0x062a5ee0). Same
        // per-axis snap as create_cube_id (closest_cube_coord + the same
        // truncate-with-epsilon convention), but returns the snapped Vector directly
        // instead of hashing it into a cube id.
        Vector ClosestCubePos(Vector const& pos);  // retail: closest_cube_pos

        // CmnAsteroid::CAsteroidField::find_cube (0x062a6100). Map lookup by CubeId: the cube
        // if present, nullptr otherwise.
        AsteroidCube* FindCube(unsigned long cubeID);  // retail: find_cube

        // CmnAsteroid::CAsteroidField::populate_asteroids (no Ghidra decompile). Called
        // from CAsteroidSystem::update with Pos = the tracked observer's (e.g. player's)
        // current position and Dir = its negated forward direction. Snaps Pos onto this field's cube grid
        // (closest_cube_pos) and, gated by two always-true-by-default bool cvars
        // (DAT_063eb7fc/DAT_063eb7fd, no write site found for either), calls
        // populate_asteroids_internal for up to 8 grid-neighbor candidates around the
        // snapped position (a 2x2x2 offset lattice covering the grid-cell ambiguity at Pos,
        // threshold (CubeSize*0.99)^2) plus, separately, one more candidate computed ahead
        // of Pos along Dir (Pos + CubeSize*1.25*Dir, threshold a fixed 1000000.0f).
        void PopulateAsteroids(Vector const& pos, Vector const& dir);  // retail: populate_asteroids

        // .text:062a5600 (ordinal 2559): every CUBE_STATE_FAR cube is erased, every other
        // cube is reset to CUBE_STATE_UNKNOWN; then the cached asteroid_marker list (+0x2c) is
        // deleted and the cache cleared.
        void FlushChanges();  // retail: flush_changes
        // .text:062a5300 (ordinal 2666): the cached list (+0x2c) if one exists; otherwise
        // the concatenation of every cube's CAsteroidCube::get_changes in map order, cached.
        AsteroidMarker* GetChanges();  // retail: get_changes

        int GetCubeSize();  // retail: get_cube_size
        void SetCubeSize(int size);  // retail: set_cube_size
        // .text:062a33e0 (ICF fold with CAsteroidCube::set_state): MOV [this+0x40],arg.
        void SetSystem(unsigned systemIDValue);  // retail: set_system
        // .text:0629d990: LEA EAX,[this+0x50].
        AxisRotations& GetAxisRotations();  // retail: get_axis_rotations
        // .text:063275a0: MOV EAX,[this+0x30].
        Exclusion::CAsteroidExclusionZoneMgr* GetExclusionMgr();  // retail: get_exclusion_mgr
        // .text:062a5e80: the first zone in the [LootableZone] list (+0x38) whose
        // containment (IZone slot 0x00) at Pos is non-zero; otherwise this field's own Zone
        // (+0x28) if it owns a loot entry (slot 0x7c, .text:06262dd0 MOV EAX,[this+0x84]);
        // otherwise null.
        // retail: get_lootable_zone
        Universe::IZone const* GetLootableZone(Vector const& pos) const;
        void SetFillDist(int dist);  // retail: set_fill_dist
        void SetEmptyFreq(float freq);  // retail: set_empty_freq

        // 0x0633bae0 (ICF with CECargo::SetCount): `*(this+0x28) = param`. Called only from
        // freelancer.exe FUN_0051ff50 (CliAsteroid load), not from Common.dll.
        void SetZone(Universe::IZone const* inZone);  // retail: set_zone

        int AddRef();
        int Release();

        int m_RefCount;
        std::map<unsigned long, AsteroidCube> m_Cubes;
        // Retail field+0x28: IZone pointer, assigned by set_zone (exe CliAsteroid path);
        // Common.dll only reads it. Typed as the port's plain Universe::IZone.
        Universe::IZone* m_Zone;
        // Retail field+0x2c: the cached asteroid_marker list built by get_changes and freed by
        // flush_changes; zeroed by the ctor (.text:062a475c).
        AsteroidMarker* m_Changes;
        // Retail field+0x30: owned, destroyed by ~CAsteroidField (0x062a47a0).
        Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
        // Retail field+0x40: populate_asteroids_internal stamps it onto each new cube's
        // SystemId (every spawned CAsteroid's SystemId).
        unsigned m_SystemID;
        // Retail field+0x50: passed as init()'s Rot argument.
        AxisRotations m_Rotations;
        // Retail field+0x44 (set_cube_size, 0x062a33b0; default 250). near_field and
        // near_field_fraction add m_FillDist to it for their margin.
        int m_CubeSize;
        // Retail field+0x48 (set_fill_dist, 0x062a33c0; default 1000).
        int m_FillDist;
        // Retail field+0x4c (set_empty_freq, 0x062a33d0; default 0.0f).
        float m_EmptyFreq;
        // Retail field+4 (Head) / +8 (Count), the per-field "AsteroidCubeArch" spawn list, is
        // AsteroidCubeArch::archList (the base above), populated by load()'s "asteroid" key and
        // consumed by CAsteroidCube::init's spawn loop.
        // Retail +0x34 (allocator) / +0x38 (head) / +0x3c (count): a VC6 std::list of zone
        // pointers (0xc-byte nodes, the zone at node+8), appended by load()'s [LootableZone]
        // section when a "zone" key resolved a zone (.text:062a5205..062a5235) and walked by
        // get_lootable_zone (.text:062a5e80).
        std::list<Universe::IZone*> m_LootZones;

    private:
        // CmnAsteroid::CAsteroidField::populate_asteroids_internal (private per retail's
        // mangled name). Pos = the fixed reference position populate_asteroids was called with; Candidate
        // = one grid-snapped cube-center position to evaluate; DistSqThreshold = the
        // caller-supplied squared-distance gate (populate_asteroids passes a different
        // fixed value per call site -- see its own comment).
        // retail: populate_asteroids_internal
        void PopulateAsteroidsInternal(Vector const& pos, Vector const& candidate, float distSqThreshold);
    };

    // CmnAsteroid::CAsteroidSystem (.text:062a4250 ctor .. 062a4640 FindNext). One per
    // loaded universe system, held by value in the registry map; owns the CAsteroidField
    // instances created for it (one reference each, released by the destructor).
    class COMMON_API AsteroidSystem  // retail: CAsteroidSystem
    {
    public:
        AsteroidSystem();
        ~AsteroidSystem();

        // .text:062a4410. Creates a field with RefCount 1, links it into Fields,
        // and stamps it with this system's SystemId.
        AsteroidField* CreateField();  // retail: create_field
        // .text:062a44c0: flush_changes on every field; for every IObjDB candidate (mask
        // 0x7f0000) not on a trade lane, near_field / populate_asteroids(Pos, -forward) on at
        // most two fields; then update(Dt) on every field.
        void Update(IObjDB* objDB, float dt);  // retail: update

        int AddRef();
        int Release();

        AsteroidField* FindFirst();
        AsteroidField* FindNext();

        // .text:062d1ad0 (ordinal 3021, ICF-folded `MOV EAX,[this+4]; RET`).
        unsigned GetSysID() { return m_SystemID; }  // retail: get_sys_id
        // .text:06309b30 (ordinal 3673, ICF-folded `MOV [this+4],arg; RET 4`).
        void SetSysID(unsigned sysID) { m_SystemID = sysID; }  // retail: set_sys_id

        int m_RefCount;                                   // +0x00
        unsigned m_SystemID;                              // +0x04
        std::list<AsteroidField*> m_Fields;              // +0x08 (allocator, head, size)
        std::list<AsteroidField*>::iterator m_FindIter;  // +0x14 FindFirst / FindNext cursor
    };

    // Global registry (CmnAsteroid::Load/Unload/Find/Update/CreateAsteroidField), keyed
    // by universe SystemId: the file-scope std::map at DAT_063fc294 (common_casteroidsystem.cpp,
    // GAsteroidSystems).
    COMMON_API int __cdecl Load(unsigned systemID);
    COMMON_API int __cdecl Unload(unsigned systemID);
    COMMON_API void __cdecl Update(IObjDB* objDB, float dt);
    COMMON_API AsteroidField* __cdecl CreateAsteroidField(unsigned systemID);
    COMMON_API AsteroidSystem* __cdecl Find(unsigned systemID);
}
