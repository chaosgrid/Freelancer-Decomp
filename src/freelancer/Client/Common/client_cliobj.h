// The client ICliObj companions and their factory: one typed class for every retail
// Archetype::Cli* class, built per archetype by CCliObjFactoryArchetype.
//
// The classes are CliSolar, CliShip, CliAsteroid, CliDynamicAsteroid, CliEQEngine, Shield,
// ShieldGenerator, Thruster, Launcher, Gun, Light, Tractor, AttachedFX, InternalFX, RepairDroid,
// TradeLane, CliProj and CliMunition; their member functions are in client_cliobj.cpp and the
// type-to-class table is documented on CCliObjFactoryArchetype::Create. Types with no class of their own
// get the bare CliRoot. Common.dll only sees ICliObjFactory (src/include/common_cliobj.h);
// nothing here is exported from any DLL.
//
// Retail: freelancer.exe, the Archetype::Cli* classes.

#pragma once

#include "Common/ICliObjFactory.h"
#include "ColorRGB.h"

#include <cstddef>

// Retail exe DAT_006164a0 / FUN_0040ca50 is the factory; the bare CliRoot (0x54 bytes) is
// FUN_004068d0 and the LOD list at +0x04 is FUN_004023f0. See docs/re/common_archetype.md.

struct IFileSystem;
struct EffectArch; // vis_effect_arch.h
struct EquipDescVector; // common_goods.h

namespace Archetype
{
    // MaterialLib path-cache entry (Client\cmn\MaterialLib.cpp); layout in client_cliobj.cpp.
    struct CliMaterialEntry;

    // VC6 std::vector empty-allocator shape: 1-byte cookie + 3 pad + begin/end/cap. The
    // companions' material-path list (ICliObj +0x20) and the list Gf::ObjectProp builds from a
    // PetalDB record (FUN_00446160) both have this shape and both reach FUN_0041af40.
    template <typename T>
    struct CliVc6Vector
    {
        unsigned char cookie;
        T* begin;
        T* end;
        T* capacity;
    };

    static_assert(sizeof(CliVc6Vector<void*>) == 0x10, "VC6 vector header 0x10");

    // MaterialLib path pair (stride 8). First dword is char* path into FUN_0041aa50 /
    // MaterialLib::Load — not a CreateID hash. Arg is FUN_0041aa50's third
    // argument (-1 from FUN_00446160).
    struct CliMaterialPathPair
    {
        char const* path;
        unsigned arg;
    };

    static_assert(sizeof(CliMaterialPathPair) == 8, "material path pair stride 8");

    // FUN_0040d830 insert-at-end for a material path list (stride 8).
    void PushMaterialPathPair(CliVc6Vector<CliMaterialPathPair>* vec, char const* path,
                              unsigned arg);

    // FUN_0041aa50 (cdecl) — find-or-load the MaterialLib cache entry for Path, ++RefCount.
    // bForceApply = retail arg 2, Arg = retail arg 3 (-1 from FUN_00420dd0 / FUN_00420f30).
    CliMaterialEntry* ResolveMaterialEntry(char const* path, bool forceApply, unsigned arg);

    // FUN_0041ade0 (cdecl) — the same cache lookup for a file system the caller already
    // opened (FUN_0041c540 passes the .cmp's own): find-or-insert Path, and for a new entry
    // load its textures, materials, material animations and meshes from Filesys.
    CliMaterialEntry* ResolveMaterialEntryFromFs(IFileSystem* filesys, char const* path,
                                                  bool forceApply, unsigned arg);

    // FUN_0041af40 (cdecl) — resolve at most Max entries of Paths through FUN_0041aa50 (with
    // bForceApply) into Out, FDUMP an error first when Paths holds more than Max. Returns the
    // number written; 0 for a null Paths.
    int ResolveMaterialEntryList(CliVc6Vector<CliMaterialPathPair> const* paths,
                                 CliMaterialEntry** out, int maximum);

    // FUN_0041b030 — DecRef a cache entry through its slot; frees libs + erases at 0.
    int ReleaseMaterialEntrySlot(CliMaterialEntry** slot);

    // FUN_0041b150 (cdecl) — WinMain teardown: give every cached entry's texture,
    // material, material-animation and mesh handles back to their libraries regardless of the
    // reference counts, empty the cache, return how many entries there were.
    int FlushMaterialCache();

    // The companion (ICliObj) fields and methods other client code reads by raw offset in
    // retail: +0x10 the envmap material name (CacheString), +0x20 the material path list, and
    // FUN_00406cd0, the explicit-parameter LOD recompute.
    char const* CliObjEnvmapMaterial(ICliObj* companion);
    CliVc6Vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion);
    // A solar archetype's companion (CliSolar) +0x60: its shape_name text. Companion must be a
    // CliSolar (retail reads the offset without a type test).
    char const* CliSolarShapeName(ICliObj* companion);
    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip);
    // FUN_00406c50 -- recompute the companion's m_LODPick from its bound archetype (kept as is
    // while that archetype is not loaded). Thiscall on the companion in retail.
    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource);
    // FUN_004022b0 (cdecl) -- store the two ArchLod globals: DAT_00616470 (byte) and
    // DAT_006101d4 (float, the LOD distance scale). Caller: the level_of_detail apply
    // LAB_005b4560.
    void CliObjSetArchLODGlobals(unsigned char mute, float scale);
    // FUN_004022d0 (cdecl) -- *OutScale = DAT_006101d4 when OutScale is not null; returns the
    // byte DAT_00616470. Caller: the gameobj draw submit FUN_00539980.
    unsigned char CliObjGetArchLODGlobals(float* outScale);

    // freelancer.exe FUN_004023f0 node: 0x34, next at +0x30, CRC at +0x24.
    struct FLODNode
    {
        float ranges[8];
        float terminator;
        unsigned objCRC;
        unsigned char unk28;    // 0 at creation (FUN_00402310 / FUN_004023f0); 1 on the head and
                                // the matched node once applied (.text:00401fbe); no reader found
        int minSpecLOD;
        FLODNode* next;
    };

    static_assert(sizeof(FLODNode) == 0x34, "LOD node sizeof 0x34");
    static_assert(offsetof(FLODNode, objCRC) == 0x24, "LOD CRC +0x24");
    static_assert(offsetof(FLODNode, minSpecLOD) == 0x2C, "MinSpecLOD +0x2C");
    static_assert(offsetof(FLODNode, next) == 0x30, "LOD next +0x30");

    // Distance / FX record at +0x44 (stride 0x24). EffectArch id list + live instances.
    // Layout from FUN_00555810 / 00555860 / 005559c0 (not StarSys code).
    // +0x04/+0x14 are VC6 vector cookies (FUN_00406dc0 surface_hit_effects pushes into +0x04).
    struct CliDistanceRecord
    {
        float m_DistanceThreshold; // +0x00
        unsigned char m_EffectIDCookie; // +0x04
        unsigned char m_EffectIDPad[3];
        unsigned* m_EffectIDBegin; // +0x08  CreateID keys → FUN_0040f080
        unsigned* m_EffectIDEnd;   // +0x0C
        unsigned* m_EffectIDCap;   // +0x10
        unsigned char m_LiveCookie; // +0x14  IDPMsgHandler this for live vector
        unsigned char m_LivePad[3];
        EffectArch** m_LiveBegin; // +0x18  EffectArch*
        EffectArch** m_LiveEnd;   // +0x1C
        EffectArch** m_LiveCap;   // +0x20

        // FUN_00555810 — random pick from the live EffectArch* vector.
        EffectArch* Activate();
        // FUN_005559c0 — Release every live EffectArch* and reset end = begin (also inlined
        // in FUN_00555860).
        void ClearLiveEffects();
        // FUN_00555860 — rebuild the live list from the EffectId keys.
        void Apply(unsigned arg);
        // FUN_00407000 — free the Live (+0x18) then the EffectId (+0x08) buffers.
        void DestroyBuffers();
        // FUN_0040e0a0 — retail's operator=: threshold, the id vector (skipped only on
        // self-assignment), then the live vector. Cookies are not copied.
        void Assign(CliDistanceRecord const* src);
    };

    static_assert(sizeof(CliDistanceRecord) == 0x24, "distance record stride 0x24");
    static_assert(offsetof(CliDistanceRecord, m_EffectIDBegin) == 0x08, "effect ids +0x08");
    static_assert(offsetof(CliDistanceRecord, m_LiveBegin) == 0x18, "live effects +0x18");
    static_assert(offsetof(CliDistanceRecord, m_EffectIDCookie) == 0x04, "id vector header +0x04");
    static_assert(offsetof(CliDistanceRecord, m_LiveCookie) == 0x14, "live vector header +0x14");

    // Retail default case FUN_0040ca50: operator_new(0x54) + FUN_004068d0.
    // Layout +0x1C…+0x50: see the CliRoot table in docs/re/freelancer_cliobj.md.
    class CCliObjArchetype : public ICliObj
    {
    public:
        CCliObjArchetype();
        ~CCliObjArchetype();

        void AddRef() override;
        void Release() override;
        bool ReadUnknown(INIReader* reader) override;
        void LOD(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Bind(CRootArchetype* record) override;
        void FreeResources() override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void* ScalarDeletingDtor(unsigned flags) override;
        void RealizeMaterials() override;
        void ReleaseResources() override;
        void LoadHitEffects(unsigned arg) override;
        void ReleaseHitEffects() override;

        // FUN_00407310 — public non-virtual thunk into FUN_00407100.
        bool PreloadMaterials(bool applyNow) { return BuildMaterialCache(applyNow); }

        // FUN_00407450 — not a vtable slot; distance-threshold pick into record payload.
        EffectArch* PickDistanceRecord(float distance);

        // FUN_00406c50 — recompute m_LODPick from m_BoundRoot; keeps stale value if !is_loaded.
        void RecomputeLODPick(float const* blendSource);
        // FUN_00406cd0 — same with caller-supplied engine index / flag (no Root lookup).
        void RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                      bool solarOrShip);

        // Layout public so offsetof can verify retail offsets (like Archetype::Root).
        FLODNode* m_LODHead;              // +0x04
        float m_DistanceRender;           // +0x08 default -1
        float m_LODPick;                  // +0x0C default -1
        CacheString m_EnvmapMaterial;     // +0x10
        CRootArchetype* m_BoundRoot;                // +0x14
        int m_RefCount;                   // +0x18
        void* m_PendingLoad;             // +0x1C
        CliVc6Vector<CliMaterialPathPair> m_MaterialPaths;   // +0x20…+0x2C
        CliVc6Vector<CliMaterialEntry*> m_ResolvedEntries;   // +0x30…+0x3C
        CliVc6Vector<CliDistanceRecord> m_DistanceRecords;   // +0x40…+0x4C
        unsigned char m_StateFlags;       // +0x50

    protected:
        // FUN_004086c0 -- CliRoot::operator= (compiler-generated): +0x04..+0x1C copied raw
        // (m_LODHead shallow), the three vectors assigned, the +0x50 flag bits and then the
        // whole +0x50 dword. Every derived Inherit (slot 7) runs it, inlined or called.
        void AssignRootMembers(CCliObjArchetype const* src);
        bool BuildMaterialCache(bool applyNow); // FUN_00407100
        void PushResolvedEntry(CliMaterialEntry* entry);
        void FreeVectorBuffers();
        // Not an ICliObj slot — appended after Slot13 so retail 0–13 stay aligned.
        virtual void DestroyMostDerived();
    };

    static_assert(sizeof(CCliObjArchetype) == 0x54, "ICliObj base sizeof 0x54");
    static_assert(offsetof(CCliObjArchetype, m_PendingLoad) == 0x1C, "ICliObj+0x1C PendingLoad");
    static_assert(offsetof(CCliObjArchetype, m_MaterialPaths) == 0x20, "ICliObj+0x20 MaterialPaths");
    static_assert(offsetof(CCliObjArchetype, m_ResolvedEntries) == 0x30, "ICliObj+0x30 ResolvedEntries");
    static_assert(offsetof(CCliObjArchetype, m_DistanceRecords) == 0x40, "ICliObj+0x40 DistanceRecords");
    static_assert(offsetof(CCliObjArchetype, m_StateFlags) == 0x50, "ICliObj+0x50 StateFlags");

    // Retail CliShip — operator_new(0x88), cockpit CacheString at +0x60.
    class CCliShipArchetype : public CCliObjArchetype
    {
    public:
        CCliShipArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

    protected:
        void DestroyMostDerived() override;

    public:
        // Layout public for offsetof static_asserts (same pattern as CCliObjArchetype).
        // Retail has a dword at +0x54 that its ctor leaves uninitialised and only the member-wise
        // copy in Inherit (00407b67) touches; the port leaves it out, so the members below sit 4
        // lower than in retail.
        IDString m_BayDoorsOpenSnd;   // +0x54 (retail +0x58) bay_doors_open_snd
        IDString m_BayDoorsCloseSnd;  // +0x58 (retail +0x5C) bay_doors_close_snd
        CacheString m_CockpitINI;      // +0x5C (retail +0x60) shiparch cockpit = …
        IDString m_PilotMesh;         // +0x60 (retail +0x64) pilot_mesh
        float m_CameraOffsetX;         // +0x64 (retail +0x68)
        float m_CameraOffsetY;         // +0x68 (retail +0x6C)
        float m_CamAngularAccel;       // +0x6C (retail +0x70)
        float m_CamAngularSlerp;       // +0x70 (retail +0x74)
        float m_CamHorizontalTurnAngle;   // +0x74 (retail +0x78) camera_horizontal_turn_angle (radians)
        float m_CamVerticalTurnUpAngle;   // +0x78 (retail +0x7C) camera_vertical_turn_up_angle
        float m_CamVerticalTurnDownAngle; // +0x7C (retail +0x80) camera_vertical_turn_down_angle
        float m_CamTurnLookAhead;      // +0x80 (retail +0x84)
    };

    static_assert(sizeof(CCliShipArchetype) == 0x84, "CliShip sizeof 0x84 (retail 0x88)");
    static_assert(offsetof(CCliShipArchetype, m_CockpitINI) == 0x5c, "CliShip cockpit +0x5c");
    static_assert(offsetof(CCliShipArchetype, m_CamAngularSlerp) == 0x70, "CliShip cam slerp +0x70");

    // Retail case 2: operator_new(0x88), FUN_004068d0, PTR_FUN_005c7908.
    // Two ID_String clears at +0x54/+0x58 (not init_docking_points).
    // Inline texture at +0x5C length / +0x60 32-byte "DEFAULT_TEXTURE".
    class CCliSolarArchetype : public CCliObjArchetype
    {
    public:
        CCliSolarArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;   // FUN_0040a0e0
        void Inherit(ICliObj* donor) override;

        // +0x54 open_sound / +0x58 close_sound, read raw by the solar notify FUN_005478f0.
        IDString const* DoorSound(bool open) const
        {
            return open ? &m_OpenSound : &m_CloseSound;
        }

        // +0x60 shape_name (default "DEFAULT_TEXTURE"), read raw by the nav map.
        char const* ShapeName() const
        {
            return m_ShapeNameText;
        }

    protected:
        void DestroyMostDerived() override;

    private:
        IDString m_OpenSound;        // +0x54 open_sound
        IDString m_CloseSound;       // +0x58 close_sound
        unsigned m_ShapeNameLen;      // +0x5C
        char m_ShapeNameText[32];     // +0x60 shape_name
        unsigned m_IDsInfo;           // +0x80 infocard_ids / ids_info
        unsigned char m_AnimatedTextures; // +0x84 animated_textures
    };

    static_assert(sizeof(CCliSolarArchetype) == 0x88, "CliSolar sizeof 0x88");

    // Retail Archetype::CliProj (RTTI .?AUCliProj@Archetype@@, vtable 005c79a8), sizeof 0x60.
    // Factory types 0x20 (Mine) / 0x21 (CounterMeasure) at 0040cc44 / 0040cc92, and the
    // base of CliMunition. Slots: ReadUnknown 00407e60, Redefine 00407f00, Inherit 00407fc0.
    class CCliProjArchetype : public CCliObjArchetype
    {
    public:
        CCliProjArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        float m_ConstEffectDelay;     // +0x54 (ctor stores dword 0)
        IDString m_ConstEffect;      // +0x58
        IDString m_OneShotSound;     // +0x5C
    };

    static_assert(sizeof(CCliProjArchetype) == 0x60, "CliProj sizeof 0x60");
    static_assert(offsetof(CCliProjArchetype, m_ConstEffectDelay) == 0x54, "CliProj +0x54");
    static_assert(offsetof(CCliProjArchetype, m_OneShotSound) == 0x5C, "CliProj +0x5c");

    // Retail Archetype::CliEQAttachedFX (vtable 005c7fe0), sizeof 0x5C, factory type 0x17 at
    // 0040cfda. Slots: ReadUnknown 0040b6d0, Redefine 0040b740, Inherit 0040b7f0.
    class CCliEQAttachedFXArchetype : public CCliObjArchetype
    {
    public:
        CCliEQAttachedFXArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString m_Particles;         // +0x54 "particles"
        bool m_UseThrottle;           // +0x58 "use_throttle"
    };

    static_assert(sizeof(CCliEQAttachedFXArchetype) == 0x5C, "CliEQAttachedFX sizeof 0x5c");
    static_assert(offsetof(CCliEQAttachedFXArchetype, m_UseThrottle) == 0x58, "CliEQAttachedFX +0x58");

    // Retail Archetype::CliAsteroid (vtable 005c7a3c), sizeof 0x54, factory type 4 at 0040ccc2.
    // ReadUnknown 00408ac0 only forwards to FUN_00406dc0 (the base parser, so no override);
    // Inherit 00408ae0 is CliRoot::operator= without the base Inherit's FUN_00402500 step.
    class CCliAsteroidArchetype : public CCliObjArchetype
    {
    public:
        void Inherit(ICliObj* donor) override;
    };

    static_assert(sizeof(CCliAsteroidArchetype) == 0x54, "CliAsteroid sizeof 0x54");

    // Retail Archetype::CliDynamicAsteroid (vtable 005c7a78), sizeof 0x5C, factory type 5 at
    // 0040ccf8. Slots: ReadUnknown 00408cd0, Inherit 00408d20 (Redefine is the base 00407050).
    class CCliDynamicAsteroidArchetype : public CCliObjArchetype
    {
    public:
        CCliDynamicAsteroidArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString m_ParticleEffect;    // +0x54 "particle_effect"
        bool m_HasParticleEffect;     // +0x58 set with it
    };

    static_assert(sizeof(CCliDynamicAsteroidArchetype) == 0x5C, "CliDynamicAsteroid sizeof 0x5c");
    static_assert(offsetof(CCliDynamicAsteroidArchetype, m_HasParticleEffect) == 0x58, "+0x58");

    // Retail Archetype::CliEQTractor (vtable 005c7f78), sizeof 0x60, factory type 0x16 at
    // 0040cf7c. Slots: ReadUnknown 0040b320, Redefine 0040b3f0, Inherit 0040b4c0.
    class CCliTractorArchetype : public CCliObjArchetype
    {
    public:
        CCliTractorArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        unsigned char m_Color[3];      // +0x54 "color" (bytes via ftol), ctor 0xff each
        IDString m_OperatingEffect;   // +0x58 "operating_effect"
        IDString m_CompleteSound;     // +0x5c "tractor_complete_snd"
    };

    static_assert(sizeof(CCliTractorArchetype) == 0x60, "CliEQTractor sizeof 0x60");
    static_assert(offsetof(CCliTractorArchetype, m_OperatingEffect) == 0x58, "CliEQTractor +0x58");

    // Retail Archetype::CliEQThruster (vtable 005c7d98), sizeof 0x5C, factory type 0xF at
    // 0040cf27. Slots: ReadUnknown 0040a060, Redefine 0040a0e0 (shared with CliSolar),
    // Inherit 0040a190.
    class CCliEQThrusterArchetype : public CCliObjArchetype
    {
    public:
        CCliEQThrusterArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString m_Particles;        // +0x54 "particles"
        CacheString m_HPParticles;    // +0x58 "hp_particles"
    };

    static_assert(sizeof(CCliEQThrusterArchetype) == 0x5C, "CliEQThruster sizeof 0x5c");
    static_assert(offsetof(CCliEQThrusterArchetype, m_HPParticles) == 0x58, "CliEQThruster +0x58");

    // Retail Archetype::CliEQInternalFX (vtable 005c802c), sizeof 0x64, factory type 0x18 at
    // 0040d029. Slots: ReadUnknown 0040b9f0, Redefine 0040bab0, Inherit 0040bb90.
    class CCliInternalFXArchetype : public CCliObjArchetype
    {
    public:
        CCliInternalFXArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString m_UseSound;              // +0x54 "use_sound"
        float m_InsideSoundCone;           // +0x58 "inside_sound_cone", ctor 360
        float m_OutsideSoundCone;          // +0x5c "outside_sound_cone", ctor 360
        float m_OutsideConeAttenuation;    // +0x60 "outside_cone_attenuation", ctor 0
    };

    static_assert(sizeof(CCliInternalFXArchetype) == 0x64, "CliEQInternalFX sizeof 0x64");
    static_assert(offsetof(CCliInternalFXArchetype, m_OutsideConeAttenuation) == 0x60, "+0x60");

    // Retail Archetype::CliEQLight (vtable 005c7eb8), sizeof 0x98, factory type 0x15 at
    // 0040cef8 (ctor FUN_0040a9e0). Slots: ReadUnknown 0040ab30, Redefine 0040ae70, Inherit
    // 0040b0a0. flash_light.cpp reads the fields by these offsets.
    class CCliEQLightArchetype : public CCliObjArchetype
    {
    public:
        CCliEQLightArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        ColorRGB m_Color;          // +0x54 "color" / 255
        ColorRGB m_GlowColor;      // +0x60 "glow_color" / 255 (seeded by color while all zero)
        ColorRGB m_MinColor;       // +0x6c "min_color" / 255
        float m_BulbSize;          // +0x78 "bulb_size", ctor 1
        float m_GlowSize;          // +0x7c "glow_size", ctor 1
        float m_AvgDelay;          // +0x80 "avg_delay", ctor 0
        float m_BlinkDuration;     // +0x84 "blink_duration", ctor 0.3
        float m_Intensity;         // +0x88 "intensity", ctor 0
        float m_FlareConeCos[2];   // +0x8c cos(value 1), +0x90 cos(value 0); ctor -1, -1
        float m_LightsourceCone;   // +0x94 "lightsource_cone", ctor 180
    };

    static_assert(sizeof(CCliEQLightArchetype) == 0x98, "CliEQLight sizeof 0x98");
    static_assert(offsetof(CCliEQLightArchetype, m_MinColor) == 0x6c, "CliEQLight +0x6c");
    static_assert(offsetof(CCliEQLightArchetype, m_BulbSize) == 0x78, "CliEQLight +0x78");
    static_assert(offsetof(CCliEQLightArchetype, m_FlareConeCos) == 0x8c, "CliEQLight +0x8c");
    static_assert(offsetof(CCliEQLightArchetype, m_LightsourceCone) == 0x94, "CliEQLight +0x94");

    // Retail Archetype::CliMunition : CliProj (vtable 005c8420), sizeof 0x84, factory type
    // 0x1F at 0040cbbd. Slots: ReadUnknown 004083a0, Redefine 004084b0, Inherit 00408520,
    // Load 004081c0, scalar dtor 0040d1c0 (body 0040d1e0), Slot11 004089a0.
    // Hit-effect CreateID list at +0x64; live EffectArch* at +0x74.
    class CCliMunitionArchetype : public CCliProjArchetype
    {
    public:
        CCliMunitionArchetype();
        ~CCliMunitionArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void ReleaseResources() override;

        // FUN_00408a70 — random pick from m_LiveEffects.
        EffectArch* PickLiveEffect();

    protected:
        void DestroyMostDerived() override;

        void ReleaseLiveEffects();
        void RebuildLiveEffects(unsigned arg);

    public:
        CacheString m_HPTrailParent;                 // +0x60
        CliVc6Vector<unsigned> m_HitEffectIDs;      // +0x64…+0x70
        CliVc6Vector<EffectArch*> m_LiveEffects;   // +0x74…+0x80
    };

    static_assert(sizeof(CCliMunitionArchetype) == 0x84, "CliMunition sizeof 0x84");
    static_assert(offsetof(CCliMunitionArchetype, m_HitEffectIDs) == 0x64, "hit ids +0x64");
    static_assert(offsetof(CCliMunitionArchetype, m_LiveEffects) == 0x74, "live effects +0x74");

    // Retail Archetype::CliEQShield (vtable 005c83e4), sizeof 0x54, factory type 0xD at
    // 0040cd7c (FUN_004068d0, then the vptr). Every slot is CliRoot's except slot 10
    // (005c840c), which is 00401e90 -- a bare RET: a shield companion never realizes its
    // resolved materials nor unloads engine components the way FUN_00407320 does.
    class CCliEQShieldArchetype : public CCliObjArchetype
    {
    public:
        void RealizeMaterials() override;
    };

    static_assert(sizeof(CCliEQShieldArchetype) == 0x54, "CliEQShield sizeof 0x54");

    // Retail Archetype::CliEQRepairDroid (vtable 005c83a8), sizeof 0x58, factory type 0x19 at
    // 0040d0ab. Slots: ReadUnknown 0040c810, Redefine 00409bd0 (shared with
    // CliEQShieldGenerator), Inherit 0040c860.
    class CCliRepairDroidArchetype : public CCliObjArchetype
    {
    public:
        CCliRepairDroidArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString m_ActiveEffect;      // +0x54 "active_effect"
    };

    static_assert(sizeof(CCliRepairDroidArchetype) == 0x58, "CliEQRepairDroid sizeof 0x58");

    // Retail Archetype::CliEQShieldGenerator (vtable 005c7cfc), sizeof 0x70, factory type 0xE
    // at 0040cdba. Slots: ReadUnknown 004098b0, Redefine 00409bd0, Inherit 00409c80, scalar
    // dtor 00409780 (body 004097a0), Slot12 00409fb0, Slot13 0040a010. The +0x60 vector holds
    // the same 0x24-byte records as CliRoot's surface_hit_effects list at +0x40.
    class CCliShieldGeneratorArchetype : public CCliObjArchetype
    {
    public:
        CCliShieldGeneratorArchetype();
        ~CCliShieldGeneratorArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        void LoadHitEffects(unsigned arg) override;
        void ReleaseHitEffects() override;

        // FUN_00409f10 -- not a vtable slot; the shield-hit twin of PickDistanceRecord over
        // the +0x60 list. Retail callers 0x0052e81a / 0x0052e96a.
        EffectArch* PickShieldHitEffect(float distance);

    protected:
        void DestroyMostDerived() override;

    public:
        IDString m_CollapseParticle;                       // +0x54 "shield_collapse_particle"
        IDString m_CollapseSound;                           // +0x58 "shield_collapse_sound"
        IDString m_RebuiltSound;                            // +0x5c "shield_rebuilt_sound"
        CliVc6Vector<CliDistanceRecord> m_ShieldHitEffects; // +0x60 "shield_hit_effects"
    };

    static_assert(sizeof(CCliShieldGeneratorArchetype) == 0x70, "CliEQShieldGenerator sizeof 0x70");
    static_assert(offsetof(CCliShieldGeneratorArchetype, m_ShieldHitEffects) == 0x60, "+0x60 hit effects");

    // Retail Archetype::CliEQLauncher (vtable 005c7df0), sizeof 0x84, factory types 0x12 / 0x13
    // (MineDropper / CounterMeasureDropper) at 0040ce88. Slots: ReadUnknown 0040a4d0, Redefine
    // 0040a5e0, Inherit 0040a720, Load 0040a3b0.
    class CCliLauncherArchetype : public CCliObjArchetype
    {
    public:
        CCliLauncherArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;

        IDString m_FlashParticle;     // +0x54 "flash_particle_name"
        float m_FlashRadius;           // +0x58 "flash_radius", ctor 4.0
        unsigned m_LightAnimLength;    // +0x5c
        char m_LightAnim[0x20];        // +0x60 "light_anim", at most 0x1f chars + NUL
        IDString m_DryFireSound;      // +0x80 "dry_fire_sound"

    protected:
        // The fixed-string assign retail inlines at 0040a524, 0040a6b7 and 0040a7e7: a null
        // source empties it; otherwise strlen clamped to 0x1f, copied, NUL-terminated, and the
        // length stored at +0x5c.
        void AssignLightAnim(char const* text);
    };

    static_assert(sizeof(CCliLauncherArchetype) == 0x84, "CliEQLauncher sizeof 0x84");
    static_assert(offsetof(CCliLauncherArchetype, m_FlashParticle) == 0x54, "CliEQLauncher +0x54");
    static_assert(offsetof(CCliLauncherArchetype, m_FlashRadius) == 0x58, "CliEQLauncher +0x58");
    static_assert(offsetof(CCliLauncherArchetype, m_LightAnimLength) == 0x5c, "CliEQLauncher +0x5c");
    static_assert(offsetof(CCliLauncherArchetype, m_LightAnim) == 0x60, "CliEQLauncher +0x60");
    static_assert(offsetof(CCliLauncherArchetype, m_DryFireSound) == 0x80, "CliEQLauncher +0x80");

    // Retail Archetype::CliEQGun : CliEQLauncher (vtable 005c7e6c), sizeof 0x88, factory type
    // 0x11 at 0040ce1a. Slots: ReadUnknown 0040a850 (chains to 0040a4d0 first), Redefine
    // 0040a5e0 and Load 0040a3b0 inherited, Inherit 0040a8a0.
    class CCliGunArchetype : public CCliLauncherArchetype
    {
    public:
        CCliGunArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString m_TurretSound;       // +0x84 "turret_sound"
    };

    static_assert(sizeof(CCliGunArchetype) == 0x88, "CliEQGun sizeof 0x88");
    static_assert(offsetof(CCliGunArchetype, m_TurretSound) == 0x84, "CliEQGun +0x84");

    // Retail Archetype::CliEQEngine (vtable 005c7ac4), sizeof 0xAC, factory type 0xC at
    // 0040cd4d (ctor FUN_00408f20). Slots: ReadUnknown 00408ff0, Redefine 004093e0, Inherit
    // 004094e0.
    class CCliEngineArchetype : public CCliObjArchetype
    {
    public:
        CCliEngineArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        unsigned m_InsideSoundCone;         // +0x54 get_value_int, ctor 0
        unsigned m_OutsideSoundCone;        // +0x58 get_value_int, ctor 0x168
        float m_OutsideConeAttenuation;     // +0x5c
        IDString m_RumbleSound;            // +0x60
        int m_RumblePitchRange[2];          // +0x64
        int m_RumbleAttenRange[2];          // +0x6c
        IDString m_CharacterStartSound;    // +0x74
        IDString m_CharacterLoopSound;     // +0x78
        int m_CharacterPitchRange[2];       // +0x7c
        IDString m_EngineKillSound;        // +0x84
        IDString m_CruiseStartSound;       // +0x88
        IDString m_CruiseLoopSound;        // +0x8c
        IDString m_CruiseStopSound;        // +0x90
        IDString m_CruiseDisruptSound;     // +0x94
        IDString m_CruiseBackfireSound;    // +0x98
        IDString m_FlameEffect;            // +0x9c
        IDString m_TrailEffect;            // +0xa0
        IDString m_TrailEffectPlayer;      // +0xa4
        IDString m_CruiseDisruptEffect;    // +0xa8
    };

    static_assert(sizeof(CCliEngineArchetype) == 0xAC, "CliEQEngine sizeof 0xac");
    static_assert(offsetof(CCliEngineArchetype, m_RumbleSound) == 0x60, "CliEQEngine +0x60");
    static_assert(offsetof(CCliEngineArchetype, m_CharacterPitchRange) == 0x7c, "CliEQEngine +0x7c");
    static_assert(offsetof(CCliEngineArchetype, m_EngineKillSound) == 0x84, "CliEQEngine +0x84");
    static_assert(offsetof(CCliEngineArchetype, m_CruiseDisruptEffect) == 0xa8, "CliEQEngine +0xa8");

    // Retail Archetype::CliEQTradeLane (vtable 005c8074), sizeof 0xC8, factory type 0x1D at
    // 0040d083 (ctor FUN_0040bd90). Slots: ReadUnknown 0040be90, Redefine 0040c290, Inherit
    // 0040c4d0. Non-virtual: FUN_0040c690 (effect AddRef, caller 0x00516cb0) and FUN_0040c7d0
    // (effect Release, caller 0x00516be4).
    class CCliTradeLaneArchetype : public CCliObjArchetype
    {
    public:
        CCliTradeLaneArchetype();

        bool ReadUnknown(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        void AddEffectRef();          // FUN_0040c690
        int ReleaseEffectRef();       // FUN_0040c7d0

        IDString m_PlayerEnter;        // +0x54 "tl_player_enter"
        IDString m_PlayerTravel;       // +0x58 "tl_player_travel"
        IDString m_PlayerSplash;       // +0x5c "tl_player_splash"
        IDString m_PlayerExit;         // +0x60 "tl_player_exit"
        IDString m_PlayerDisrupt;      // +0x64 "tl_player_disrupt"
        IDString m_ShipEnter;          // +0x68 "tl_ship_enter"
        IDString m_ShipTravel;         // +0x6c "tl_ship_travel"
        IDString m_ShipSplash;         // +0x70 "tl_ship_splash"
        IDString m_ShipExit;           // +0x74 "tl_ship_exit"
        IDString m_ShipDisrupt;        // +0x78 "tl_ship_disrupt"
        IDString m_RingActive;         // +0x7c "tl_ring_active"
        IDString m_RingShield;         // +0x80 "tl_ring_shield"
        IDString m_RingTube;           // +0x84 "tl_ring_tube"
        IDString m_RingActiveStart;    // +0x88 "tl_ring_active_start"
        IDString m_RingActiveLoop;     // +0x8c "tl_ring_active_loop"
        IDString m_RingActiveEnd;      // +0x90 "tl_ring_active_end"
        float m_SecsBeforeEnter;        // +0x94 ctor 1
        float m_SecsBeforeExit;         // +0x98 ctor 1
        float m_SecsBeforeSplash;       // +0x9c ctor 1
        float m_ActivationStart;        // +0xa0 ctor 600
        float m_ActivationEnd;          // +0xa4 ctor 300
        float m_SpinAccel;              // +0xa8 ctor 25
        float m_SpinMax;                // +0xac ctor 50
        int m_EffectRefCount;           // +0xb0 ctor 0
        EffectArch* m_Effects[5];      // +0xb4 player effect, else the ship one (0040c690)
    };

    static_assert(sizeof(CCliTradeLaneArchetype) == 0xC8, "CliEQTradeLane sizeof 0xc8");
    static_assert(offsetof(CCliTradeLaneArchetype, m_PlayerEnter) == 0x54, "CliEQTradeLane +0x54");
    static_assert(offsetof(CCliTradeLaneArchetype, m_RingActiveEnd) == 0x90, "CliEQTradeLane +0x90");
    static_assert(offsetof(CCliTradeLaneArchetype, m_SpinMax) == 0xac, "CliEQTradeLane +0xac");
    static_assert(offsetof(CCliTradeLaneArchetype, m_Effects) == 0xb4, "CliEQTradeLane +0xb4");

    class CCliObjFactoryArchetype final : public ICliObjFactory
    {
    public:
        void Create(int typeID, ICliObj** out) override;
    };

    // Retail DAT_006164a0 — the factory WinMain hands to DataConfig::startup.
    extern CCliObjFactoryArchetype g_CliObjFactory;

    // FUN_00407310 — non-virtual thunk into FUN_00407100 (build the companion's material
    // cache; retail's zero applies now, nonzero defers application). Caller: FUN_00553100.
    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply);

    // FUN_0040c690 -- a TradeLane companion's (CliEQTradeLane) effect reference: the first one
    // resolves its five player-or-ship EffectArch pointers and AddRefs them. Caller: the
    // TradeLane equipment FX constructor FUN_00516c30.
    void CliTradeLaneAddEffectRef(ICliObj* companion);
    // FUN_0040c7d0 -- the matching release; the last one releases and clears the five.
    // Returns the remaining count. Caller: the TradeLane equipment FX dtor FUN_00516bc0.
    int CliTradeLaneReleaseEffectRef(ICliObj* companion);

    // FUN_00407450 (thiscall on the companion, RET 4) -- CliRoot's distance-record pick: a
    // random live effect of the record the distance falls into, or null. Callers: GameObject
    // slots 104 and 105.
    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance);
    // FUN_00409f10 (thiscall on the companion, RET 4) -- the same pick over a
    // CliEQShieldGenerator's shield_hit_effects.
    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance);
    // FUN_00408a70 (thiscall on the companion) -- a random entry of a CliMunition's live
    // effects, or null.
    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion);
    // A CliShip companion's bay door sound ids: +0x58 bay_doors_open_snd when bOpen, else +0x5c
    // bay_doors_close_snd. Reader: the ship notify FUN_00545670 case 2.
    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open);
    // A CliSolar companion's +0x54 open_sound when bOpen, else +0x58 close_sound. Reader: the
    // solar notify FUN_005478f0 codes 0 and 1.
    IDString const* CliSolarDoorSound(ICliObj* companion, bool open);
    // A CliEQEngine companion's +0x9c flame_effect, +0x60 rumble_sound and +0x78
    // character_loop_sound. Companion must be a CliEQEngine (retail reads the offsets after an
    // Engine class test on the archetype). Readers: Gf ObjectShip FUN_00446ca0 and FUN_00447f90.
    IDString const* CliEngineFlameEffect(ICliObj* companion);
    IDString const* CliEngineRumbleSound(ICliObj* companion);
    IDString const* CliEngineCharacterLoopSound(ICliObj* companion);

    // A CliProj companion's (projectiles: CliMunition and the rest) +0x58 const_effect and
    // +0x54 const_effect_delay. Readers: Projectile slot 92 FUN_005426e0 and slot 93
    // FUN_00542790.
    IDString const* CliProjConstEffect(ICliObj* companion);
    float CliProjConstEffectDelay(ICliObj* companion);
    // A CliMunition companion's +0x60 HP_trail_parent (CacheString text; "" when unset, never
    // null after the ctor's clear). Reader: Guided slot 112 LAB_0053f030.
    char const* CliMunitionHPTrailParent(ICliObj* companion);
    // A CliDynamicAsteroid companion's +0x58 flag and +0x54 particle_effect. Reader: the
    // dynamic asteroid update FUN_00525c80, no class test.
    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion);
    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion);

    // FUN_004252d0 (cdecl) -- Load(LoadMode) the companion (Root +0x04, vt+0x20) of every
    // mounted, non-internal equipment in the vector whose archetype resolves. Callers: the
    // player ship build FUN_0054b520 (LoadMode 1) and three gameobj sites.
    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode);
    // FUN_00425480 (cdecl) -- hook up the materials (IMatHookUp slot 3) of an engine instance
    // and of every instance IEngine::GetRelatedInstance(Instance, 1, ...) walks to. Callers:
    // FUN_0054b520 and eight Gameobj/equipment paths.
    void HookUpInstanceTreeMaterials(long engineIndex);
}
