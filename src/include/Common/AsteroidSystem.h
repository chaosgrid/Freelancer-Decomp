// CmnAsteroid: the asteroid field simulation of Common.dll, the grid of cubes that spawns and
// culls asteroids.
//
// Distinct from the CAsteroid / CDynamicAsteroid object classes in Asteroid.h. The original's
// hand-built list and map nodes are std::list and std::map here, with the same observable
// behaviour.
//
// Retail: Common.dll, Common\CAsteroidSystem.cpp.

#pragma once

#include "Exports.h"
#include "Object.h"
#include "Common/AsteroidArchetype.h"
#include "ExclusionZoneMgr.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct IObjDB;
struct IObjRW;

namespace CmnAsteroid
{
    // The state of one cube. PopulateAsteroidsInternal stamps CUBE_STATE_ACTIVE on a freshly
    // inserted cube before AsteroidCube::Init() populates it; its existing-cube path treats
    // CUBE_STATE_ACTIVE like CUBE_STATE_NEAR and leaves the cube alone. AsteroidField::Update
    // only moves cubes out of CUBE_STATE_UNKNOWN.
    enum CubeState
    {
        CUBE_STATE_UNKNOWN = 0,
        CUBE_STATE_ACTIVE = 1,
        CUBE_STATE_NEAR = 2,
        CUBE_STATE_FAR = 3,
    };

    // ComputeCubeOrientation indexes each axis with a 0..3 random value into a 4-entry preset
    // list; AsteroidField's constructor sets the default list for all 3 axes to
    // {0, PI/2, PI, 3*PI/2}, i.e. axis-aligned "snap" rotations.
    struct AxisRotations
    {
        float Angles[3][4];
    };

    // Snaps coord to the nearest multiple of cubeSize plus/minus halfSize depending on sign.
    // retail: closest_cube_coord
    COMMON_API int __cdecl ClosestCubeCoord(int coord, int cubeSize, int halfSize);

    // Packs a position's 128-unit grid coordinate into a single id: bits 21 and up = X
    // (10 bits and a sign bit), bits 10-20 = Z (10 bits and a sign bit), bits 0-9 = Y (9 bits
    // and a sign bit). Returns 0 if any axis falls outside the packable range.
    COMMON_API unsigned long __cdecl ComputeCubeID(Vector const& pos);  // retail: compute_cube_id

    // Reseeds a CRT-rand-style LCG directly from seed (bypassing the process-wide rand()
    // stream), burns 0-3 extra steps, then (unless freq < 0) rolls one probability draw
    // against freq and returns false when the cube is empty. Otherwise draws one axis-preset
    // index per axis from rot and composes three row-mixing rotations (rows 1&2, then 0&2,
    // then 0&1) directly into *inOutOrient, so the caller must pre-initialize *inOutOrient
    // (every caller passes an identity matrix; composing 90-degree-multiple presets onto
    // identity is what gives AsteroidField its axis-aligned cube "snap" rotations).
    // retail: compute_cube_orientation
    COMMON_API bool __cdecl ComputeCubeOrientation(unsigned long seed, Matrix* inOutOrient, AxisRotations const& rot, float freq);

    // AsteroidField::Load's "[LootableZone]" record, one per block: the four ids cleared, the
    // counts and difficulties defaulting to 1/1/1/1/100/1. The dynamic_loot_* keys fill the
    // Dynamic fields. As in the original, the asteroid_loot_* keys are recognised but stored
    // nowhere, so the Asteroid fields keep their defaults; they still reach the target zone's
    // SetLootableInfo with the rest of the record.
    struct LootableZoneEntry
    {
        IDString AsteroidLootContainerID;  // default-cleared; "asteroid_loot_container" recognized-but-dead (see above)
        IDString DynamicLootContainerID;   // "dynamic_loot_container"
        IDString AsteroidLootCommodityID;  // default-cleared; "asteroid_loot_commodity" recognized-but-dead (see above)
        IDString DynamicLootCommodityID;   // "dynamic_loot_commodity"
        int AsteroidLootCountMin;           // default 1; "asteroid_loot_count" recognized-but-dead (see above)
        int AsteroidLootCountMax;           // default 1; ditto
        int DynamicLootCountMin;            // "dynamic_loot_count" value 0, clamped >=1 then min(Min,Max)
        int DynamicLootCountMax;            // "dynamic_loot_count" value 1, clamped >=1
        int AsteroidLootDifficulty;         // default 100; "asteroid_loot_difficulty" recognized-but-dead (see above)
        int DynamicLootDifficulty;          // "dynamic_loot_difficulty", clamped [1,100]
    };

    class AsteroidField;

    // One entry of AsteroidField's spawn list: Load's "asteroid" key appends one per rock and
    // AsteroidCube::Init walks the list to spawn one CAsteroid per entry. A std::list, so
    // entries never move, which matters because each one releases its archetype.
    //
    // Lifetime: Load appends a default entry, then stores the archetype into it without an
    // AddRef. Destroying an entry releases its archetype, which balances the archetype's
    // Load() in AsteroidField::Load. Copies are plain as well, so a copied list releases the
    // same archetypes again, as in the original.
    struct AsteroidCubeArchEntry
    {
        // No archetype, zero extent, identity orientation, no flags.
        AsteroidCubeArchEntry()
            : Arch(nullptr)
            , Extent{0.0f, 0.0f, 0.0f}
            , Mine(false)
            , InstantKill(false)
        {
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    Orient.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }

        // Releases the archetype when one is set.
        ~AsteroidCubeArchEntry()
        {
            if (Arch != nullptr)
                Arch->Release();
        }

        AsteroidCubeArchEntry(AsteroidCubeArchEntry const&) = default;
        AsteroidCubeArchEntry& operator=(AsteroidCubeArchEntry const&) = default;

        Archetype::CAsteroidArchetype* Arch;
        // Per-axis placement offset of this rock within the cube: INI values 1/2/3, clamped
        // to [-1,1], then pre-scaled by half the field's cube size at Load() time (see the
        // "asteroid" key's handling in AsteroidField::Load, AsteroidField.cpp). Combined
        // with the cube's own Orient via AsteroidCube::Init's TransformMatrix call
        // to get the rock's final world-space offset from the cube center.
        Vector Extent;
        // Per-rock orientation offset, composed from INI values 4/5/6 (Euler angles in
        // degrees) via the same row-mixing math as ComputeCubeOrientation (see
        // AsteroidField::Load). Combined with the cube's own Orient via AsteroidCube::Init's
        // MulMatrix call to get the rock's final world orientation.
        Matrix Orient;
        bool Mine;
        bool InstantKill;
    };

    // The part of a field that AsteroidCube::Init reads: the spawn list and the cube size its
    // extents are scaled by. AsteroidField derives from it, so the field converts to it
    // implicitly; Init's only caller passes the field itself, as in the original.
    struct AsteroidCubeArch
    {
        std::list<AsteroidCubeArchEntry> ArchList;
        // The cube size the entries' extents are scaled by. AsteroidField::Load and
        // SetCubeSize store the field's cube size here as well as in m_CubeSize, and Load's
        // "asteroid" key reads it back. The default constructor leaves it unset.
        int ArchCubeSize;
    };

    // One node of the singly linked "changes" list that AsteroidCube::GetChanges builds per
    // live asteroid and AsteroidField::GetChanges concatenates over every cube. Server.dll and
    // freelancer.exe read the list; Common frees it in AsteroidField::FlushChanges.
    struct AsteroidMarker  // retail: asteroid_marker
    {
        // Every field zeroed.
        AsteroidMarker()
            : CubeID(0)
            , AsteroidID(0)
            , ObjID(0)
            , CubeActive(false)
            , Mine(false)
            , InstantKill(false)
            , Next(nullptr)
        {
        }
        // Deletes the rest of the chain.
        ~AsteroidMarker()
        {
            if (Next != nullptr)
                delete Next;
        }

        unsigned long CubeID;       // owning cube's id
        unsigned long AsteroidID;   // CAsteroid::GetAsteroidID()
        unsigned ObjID;             // the asteroid's object id
        bool CubeActive;           // cube State == CUBE_STATE_ACTIVE
        bool Mine;                 // CAsteroid::IsMine()
        bool InstantKill;          // CAsteroid::IsInstantKill()
        AsteroidMarker* Next;
    };

    // One grid cell of an AsteroidField: its position, snap orientation and state, and the
    // asteroids it spawned, which the destructor releases. The original also has a byte that
    // the constructor writes with a stale value; nothing reads it.
    class COMMON_API AsteroidCube  // retail: CAsteroidCube
    {
    public:
        // The "shell" constructor PopulateAsteroidsInternal uses when it inserts a new cube
        // into the field's map: stamps the owning field and zeroes the rest; the caller and
        // the following Init() call fill in the cube's data.
        explicit AsteroidCube(AsteroidField* ownerField);
        ~AsteroidCube();

        // The accessors are non-const, as in the original.
        Vector GetPos();  // retail: get_pos
        Matrix GetOrient();  // retail: get_orient
        unsigned long GetID();  // retail: get_id
        CubeState GetState();  // retail: get_state
        void SetSize(int sizeValue);  // retail: set_size
        void SetSystem(unsigned systemID);  // retail: set_system
        void SetState(CubeState state);  // retail: set_state

        // Stamps CubeID/Pos/StateTimer and rolls this cube's snap rotation via
        // ComputeCubeOrientation; on success, walks the spawn list and spawns one CAsteroid
        // per entry. The rock's offset is CI3DMathEngine::TransformMatrix (Orient times the
        // entry's Extent), fed to ComputeAsteroidID and then added to Pos; its orientation is
        // MulMatrix (Orient times the entry's Orient). Both go through Acquire3DMathEngine().
        // retail: init
        void Init(Vector const& pos, unsigned long cubeIDValue, AsteroidCubeArch* cubeArch, AxisRotations const& rot, float freq);

        // Null for an Empty cube and for any State other than CUBE_STATE_ACTIVE/
        // CUBE_STATE_FAR; otherwise one freshly allocated AsteroidMarker per live asteroid,
        // linked in list order, head returned.
        AsteroidMarker* GetChanges();  // retail: get_changes

        unsigned long CubeID;
        // Owning field's back-pointer, set by the constructor; Init()'s spawn loop reads it
        // for each new asteroid's CreateParms::OwnerField.
        AsteroidField* Owner;
        Matrix Orient;
        Vector Pos;
        // The cube's edge size. AsteroidField::PopulateAsteroidsInternal stores the field's
        // cube size here right after the map insert. Nothing in Common.dll reads it.
        int Size;
        CubeState State;
        // Elapsed-time accumulator backing AsteroidField::Update's CUBE_STATE_UNKNOWN ->
        // CUBE_STATE_NEAR/CUBE_STATE_FAR transition.
        float StateTimer;
        unsigned SystemID;
        std::list<CObject*> Asteroids;
        // Init() stores !ComputeCubeOrientation(...) here and skips the spawn loop when it is
        // set; GetChanges returns null for such a cube.
        bool Empty;

    private:
        // Packs pos into a 30-bit local asteroid id (10 bits per
        // axis: abs(round(coord)) >> 1, sign folded into bit 9) via the same
        // truncate-with-epsilon convention as AsteroidField::CreateCubeID/
        // ClosestCubePos. Pure function of pos: does not read or write any AsteroidCube
        // state despite being a member. Returns false (leaving outID untouched) if any
        // axis doesn't fit in 10 bits.
        // retail: compute_asteroid_id
        bool ComputeAsteroidID(Vector const& pos, unsigned long& outID);
    };

    // One asteroid field: a grid of AsteroidCube keyed by ComputeCubeID, plus field-wide spawn
    // parameters and an optional exclusion zone manager.
    class COMMON_API AsteroidField : public AsteroidCubeArch  // retail: CAsteroidField
    {
    public:
        AsteroidField();
        ~AsteroidField();

        // Stores the cube size (m_CubeSize and ArchCubeSize), then parses [Cube]
        // (x/y/zaxis_rotation, asteroid -> ArchList), [Exclusion Zones] (m_ExclusionMgr) and
        // [LootableZone] (a heap LootableZoneEntry handed to the zone's SetLootableInfo, the
        // zone appended to m_LootZones).
        void Load(INIReader& reader, int cubeSize);  // retail: load

    private:
        // Private; its one caller is AsteroidSystem::Update, a friend.
        friend class AsteroidSystem;
        // Every CUBE_STATE_UNKNOWN cube accumulates dt into StateTimer and turns
        // CUBE_STATE_FAR above 3.0f, CUBE_STATE_NEAR otherwise.
        void Update(float dt);  // retail: update

    public:

        // The field's zone (set by SetZone from the exe's CliAsteroid load) answers these
        // through Universe::IZone's immersion, position, radius and extent along a direction.
        // With no zone: 1.0f / true / 1.0f.
        // The zone's immersion at pos.
        float GetImmersion(Vector const& pos);  // retail: get_immersion
        // pos lies within (m_CubeSize + m_FillDist) * 1.74 of the zone surface.
        bool NearField(Vector const& pos);  // retail: near_field
        // 1 - (distance outside the surface) / dist, 0 when farther than dist;
        // dist <= 0 defaults to (m_FillDist + m_CubeSize) * 1.2.
        float NearFieldFraction(Vector const& pos, float dist);  // retail: near_field_fraction

        // Snaps pos to this field's cube grid (via ClosestCubeCoord) and returns the packed
        // id for that cube via ComputeCubeID.
        unsigned long CreateCubeID(Vector const& pos);  // retail: create_cube_id

        // Same per-axis snap as CreateCubeID (ClosestCubeCoord and the same
        // truncate-with-epsilon convention), but returns the snapped Vector directly
        // instead of hashing it into a cube id.
        Vector ClosestCubePos(Vector const& pos);  // retail: closest_cube_pos

        // Map lookup by cube id: the cube if present, nullptr otherwise.
        AsteroidCube* FindCube(unsigned long cubeID);  // retail: find_cube

        // Called from AsteroidSystem::Update with pos = an observer's current position and
        // dir = its negated forward direction. Snaps pos onto this field's cube grid
        // (ClosestCubePos) and, gated by two flags that are always true
        // (g_AsteroidGridSearch / g_AsteroidAheadSearch), calls PopulateAsteroidsInternal for
        // the 8 grid-neighbour candidates around the snapped position (a 2x2x2 offset lattice
        // covering the grid-cell ambiguity at pos, threshold (m_CubeSize*0.99)^2) plus one
        // more candidate ahead of pos along dir (pos + m_CubeSize*1.25*dir, threshold a fixed
        // 1000000.0f).
        void PopulateAsteroids(Vector const& pos, Vector const& dir);  // retail: populate_asteroids

        // Every CUBE_STATE_FAR cube is erased, every other cube is reset to
        // CUBE_STATE_UNKNOWN; then the cached AsteroidMarker list is deleted and the cache
        // cleared.
        void FlushChanges();  // retail: flush_changes
        // The cached list if one exists; otherwise the concatenation of every cube's
        // AsteroidCube::GetChanges in map order, cached.
        AsteroidMarker* GetChanges();  // retail: get_changes

        int GetCubeSize();  // retail: get_cube_size
        void SetCubeSize(int size);  // retail: set_cube_size
        void SetSystem(unsigned systemIDValue);  // retail: set_system
        AxisRotations& GetAxisRotations();  // retail: get_axis_rotations
        Exclusion::CAsteroidExclusionZoneMgr* GetExclusionMgr();  // retail: get_exclusion_mgr
        // The first zone in m_LootZones whose immersion at pos is non-zero; otherwise this
        // field's own zone if it holds a loot entry; otherwise null.
        // retail: get_lootable_zone
        Universe::IZone const* GetLootableZone(Vector const& pos) const;
        void SetFillDist(int dist);  // retail: set_fill_dist
        void SetEmptyFreq(float freq);  // retail: set_empty_freq

        // Called only from freelancer.exe (the CliAsteroid load), not from Common.dll.
        void SetZone(Universe::IZone const* inZone);  // retail: set_zone

        int AddRef();
        int Release();

    private:
        int m_RefCount;
        std::map<unsigned long, AsteroidCube> m_Cubes;
        // Assigned by SetZone (the exe's CliAsteroid path); Common.dll only reads it.
        Universe::IZone* m_Zone;
        // The cached AsteroidMarker list built by GetChanges and freed by FlushChanges.
        AsteroidMarker* m_Changes;
        // Owned; the destructor deletes it.
        Exclusion::CAsteroidExclusionZoneMgr* m_ExclusionMgr;
        // PopulateAsteroidsInternal stamps it onto each new cube's SystemID (and so onto every
        // spawned CAsteroid).
        unsigned m_SystemID;
        // Passed as AsteroidCube::Init()'s rot argument.
        AxisRotations m_Rotations;
        // Default 250. NearField and NearFieldFraction add m_FillDist to it for their margin.
        int m_CubeSize;
        // Default 1000.
        int m_FillDist;
        // Default 0.0f.
        float m_EmptyFreq;
        // The spawn list is AsteroidCubeArch::ArchList (the base above), filled by Load's
        // "asteroid" key and walked by AsteroidCube::Init's spawn loop.
        // The zones that took a [LootableZone] block through a "zone" key; walked by
        // GetLootableZone.
        std::list<Universe::IZone*> m_LootZones;

    public:
        const AxisRotations& GetRotations() const { return m_Rotations; }

    private:
        // pos = the reference position PopulateAsteroids was called with; candidate = one
        // grid-snapped cube-centre position to evaluate; distSqThreshold = the squared-distance
        // gate (PopulateAsteroids passes a different value per call site; see its comment).
        // retail: populate_asteroids_internal
        void PopulateAsteroidsInternal(Vector const& pos, Vector const& candidate, float distSqThreshold);
    };

    // One per loaded universe system, held by value in the registry map; owns the
    // AsteroidField instances created for it (one reference each, released by the
    // destructor).
    class COMMON_API AsteroidSystem  // retail: CAsteroidSystem
    {
    public:
        AsteroidSystem();
        ~AsteroidSystem();

        // Creates a field with a reference count of 1, links it into Fields, and stamps it
        // with this system's SystemID.
        AsteroidField* CreateField();  // retail: create_field
        // FlushChanges on every field; for every ship in objDB not on a trade lane,
        // NearField / PopulateAsteroids(pos, -forward) on at most two fields; then Update(dt)
        // on every field.
        void Update(IObjDB* objDB, float dt);  // retail: update

        int AddRef();
        int Release();

        AsteroidField* FindFirst();
        AsteroidField* FindNext();

        unsigned GetSysID() { return SystemID; }  // retail: get_sys_id
        void SetSysID(unsigned sysID) { SystemID = sysID; }  // retail: set_sys_id

        int RefCount;
        unsigned SystemID;
        std::list<AsteroidField*> Fields;
        std::list<AsteroidField*>::iterator FindIter;  // FindFirst / FindNext cursor
    };

    // Global registry, keyed by universe system id: the file-scope g_AsteroidSystems map in
    // AsteroidSystem.cpp.
    COMMON_API int __cdecl Load(unsigned systemID);
    COMMON_API int __cdecl Unload(unsigned systemID);
    COMMON_API void __cdecl Update(IObjDB* objDB, float dt);
    COMMON_API AsteroidField* __cdecl CreateAsteroidField(unsigned systemID);
    COMMON_API AsteroidSystem* __cdecl Find(unsigned systemID);
}
