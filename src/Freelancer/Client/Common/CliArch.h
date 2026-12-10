// The client ICliObj companions and their factory: one typed class for every retail
// Archetype::Cli* class, built per archetype by CCliObjFactoryArchetype.
//
// There is one class per companion kind: solar, ship, asteroid, dynamic asteroid, engine,
// shield, shield generator, thruster, launcher, gun, light, tractor, attached FX, internal FX,
// repair droid, trade lane, projectile and munition; their member functions are in CliArch.cpp
// and the type-to-class table is in CCliObjFactoryArchetype::Create. Types with no class of their
// own get a bare CCliObjArchetype. Common.dll only sees ICliObjFactory
// (src/include/Common/ICliObjFactory.h); nothing here is exported from any DLL.
//
// Retail: freelancer.exe, Client\cmn\CliArch.cpp.

#pragma once

#include "Common/ICliObjFactory.h"
#include "ColorRGB.h"
#include "CliVc6Vector.h"
#include "Common/Graphics/ArchLod.h"
#include "Common/Graphics/MaterialLib.h"

#include <cstddef>

struct EffectArch; // VisEffectArch.h
struct EquipDescVector; // EquipDesc.h

namespace Archetype
{
    // Insert-at-end for a material path list.
    void PushMaterialPathPair(CliVc6Vector<CliMaterialPathPair>* vec, char const* path,
                              unsigned arg);

    // The companion (ICliObj) fields and methods other client code reads: the envmap material
    // name (CacheString), the material path list, and the explicit-parameter LOD recompute.
    char const* CliObjEnvmapMaterial(ICliObj* companion);
    CliVc6Vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion);
    // A solar archetype's companion's shape_name text. The companion must be a
    // CCliSolarArchetype; there is no type test.
    char const* CliSolarShapeName(ICliObj* companion);
    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip);
    // CliObjRecomputeLODPickExplicit with no blend source and the flag clear, unless engineIndex
    // is -1. Used by the room prop and the room ship.
    void CliObjRecomputeInstanceLODPick(ICliObj* companion, long engineIndex);
    // Recompute the companion's m_LODPick from its bound archetype (kept as is
    // while that archetype is not loaded).
    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource);

    // A distance-banded hit-effect record: the distance threshold, the EffectArch id list and
    // the live instances. +0x04/+0x14 are VC6 vector cookies (surface_hit_effects pushes into
    // the +0x04 list).
    struct CliDistanceRecord
    {
        float DistanceThreshold; // +0x00
    private:
        unsigned char m_EffectIDCookie; // +0x04
        unsigned char m_EffectIDPad[3];
        unsigned* m_EffectIDBegin; // +0x08  CreateID keys for FindEffectArch
        unsigned* m_EffectIDEnd;   // +0x0C
        unsigned* m_EffectIDCap;   // +0x10
        unsigned char m_LiveCookie; // +0x14
        unsigned char m_LivePad[3];
        EffectArch** m_LiveBegin; // +0x18  EffectArch*
        EffectArch** m_LiveEnd;   // +0x1C
        EffectArch** m_LiveCap;   // +0x20

        struct LayoutCheck;

        // The +0x04 and +0x14 blocks are VC6 vector headers (cookie, begin, end, cap).
        CliVc6Vector<unsigned>* GetEffectIDVector() { return reinterpret_cast<CliVc6Vector<unsigned>*>(&m_EffectIDCookie); }
        CliVc6Vector<void*>* GetLiveVector() { return reinterpret_cast<CliVc6Vector<void*>*>(&m_LiveCookie); }

    public:

        // Copy-constructs a record in raw storage at dst.
        static void CopyConstruct(CliDistanceRecord* dst, CliDistanceRecord const* src);
        // Appends effectID to the id vector (doubling the buffer when full); nothing for a null
        // record.
        static void PushEffectID(CliDistanceRecord* record, unsigned effectID);
        // Frees both buffers and nulls the six pointers; the live EffectArch references are
        // not released.
        void FreeBuffers();

        // Random pick from the live EffectArch* vector.
        EffectArch* Activate();
        // Release every live EffectArch* and reset end = begin.
        void ClearLiveEffects();
        // Rebuild the live list from the effect id keys.
        void Apply(unsigned arg);
        // Free the live (+0x18) then the effect id (+0x08) buffers.
        void DestroyBuffers();
        // The record's operator=: threshold, the id vector (skipped only on self-assignment),
        // then the live vector. Cookies are not copied.
        void Assign(CliDistanceRecord const* src);
    };

    struct CliDistanceRecord::LayoutCheck
    {
    static_assert(sizeof(CliDistanceRecord) == 0x24, "distance record stride 0x24");
    static_assert(offsetof(CliDistanceRecord, m_EffectIDBegin) == 0x08, "effect ids +0x08");
    static_assert(offsetof(CliDistanceRecord, m_LiveBegin) == 0x18, "live effects +0x18");
    static_assert(offsetof(CliDistanceRecord, m_EffectIDCookie) == 0x04, "id vector header +0x04");
    static_assert(offsetof(CliDistanceRecord, m_LiveCookie) == 0x14, "live vector header +0x14");
    };

    // The base companion: material library paths, LOD list, envmap material, surface hit
    // effects and the bound archetype. Types without a class of their own get it bare.
    // Retail: freelancer.exe, class Archetype::CliRoot.
    class CCliObjArchetype : public ICliObj
    {
    public:
        CCliObjArchetype();
        ~CCliObjArchetype();

        void AddRef() override;
        void Release() override;
        bool Read(INIReader* reader) override;
        void ReadLODSection(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Bind(CRootArchetype* record) override;
        void FreeResources() override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void RealizeMaterials() override;
        void ReleaseResources() override;
        void LoadHitEffects(unsigned arg) override;
        void ReleaseHitEffects() override;

        // Public non-virtual entry into BuildMaterialCache.
        bool PreloadMaterials(bool applyNow) { return BuildMaterialCache(applyNow); }

        // Non-virtual; a random live effect of the record the distance falls into.
        EffectArch* PickDistanceRecord(float distance);

        // Recompute m_LODPick from m_BoundRoot; keeps the stale value while it is not loaded.
        void RecomputeLODPick(float const* blendSource);
        // Same with caller-supplied engine index / flag (no Root lookup).
        void RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                      bool solarOrShip);

        float GetDistanceRender() const { return m_DistanceRender; }
        float GetLODPick() const { return m_LODPick; }
        CacheString const& GetEnvmapMaterial() const { return m_EnvmapMaterial; }
        CliVc6Vector<CliMaterialPathPair> const& GetMaterialPaths() const { return m_MaterialPaths; }

    protected:
        FLODNode* m_LODHead;
        float m_DistanceRender;           // default -1

    private:
        float m_LODPick;                  // default -1
        CacheString m_EnvmapMaterial;

    protected:
        CRootArchetype* m_BoundRoot;
        int m_RefCount;

    private:
        void* m_PendingLoad;
        CliVc6Vector<CliMaterialPathPair> m_MaterialPaths;
        CliVc6Vector<CliMaterialEntry*> m_ResolvedEntries;
        CliVc6Vector<CliDistanceRecord> m_DistanceRecords;

    protected:
        unsigned char m_StateFlags;

        // The original's compiler-generated operator=: the scalar members copied raw
        // (m_LODHead shallow), the three vectors assigned, then m_StateFlags.
        // Every Inherit runs it.
        void AssignRootMembers(CCliObjArchetype const* src);
        bool BuildMaterialCache(bool applyNow);
        void PushResolvedEntry(CliMaterialEntry* entry);
        void FreeVectorBuffers();
    };

    // The ship companion: bay door sounds, cockpit ini, pilot mesh and the camera block.
    // Retail: freelancer.exe, class Archetype::CliShip.
    class CCliShipArchetype : public CCliObjArchetype
    {
    public:
        CCliShipArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        // The original has a dword before BayDoorsOpenSnd that its constructor leaves unset and
        // only Inherit copies; nothing reads it.
        IDString BayDoorsOpenSnd;   // bay_doors_open_snd
        IDString BayDoorsCloseSnd;  // bay_doors_close_snd
        CacheString CockpitINI;      // shiparch cockpit = …
        IDString PilotMesh;         // pilot_mesh
        float CameraOffsetX;
        float CameraOffsetY;
        float CamAngularAccel;
        float CamAngularSlerp;
        float CamHorizontalTurnAngle;   // camera_horizontal_turn_angle (radians)
        float CamVerticalTurnUpAngle;   // camera_vertical_turn_up_angle
        float CamVerticalTurnDownAngle; // camera_vertical_turn_down_angle
        float CamTurnLookAhead;
    };

    // The solar companion: door sounds, the inline shape name (default "DEFAULT_TEXTURE"),
    // infocard and animated_textures.
    // Retail: freelancer.exe, class Archetype::CliSolar.
    class CCliSolarArchetype : public CCliObjArchetype
    {
    public:
        CCliSolarArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        // open_sound / close_sound, read by the solar notify.
        IDString const* DoorSound(bool open) const
        {
            return open ? &m_OpenSound : &m_CloseSound;
        }

        // shape_name (default "DEFAULT_TEXTURE"), read by the nav map.
        char const* ShapeName() const
        {
            return m_ShapeNameText;
        }

    private:
        IDString m_OpenSound;        // open_sound
        IDString m_CloseSound;       // close_sound
        unsigned m_ShapeNameLen;
        char m_ShapeNameText[32];     // shape_name
        unsigned m_IDsInfo;           // infocard_ids / ids_info
        unsigned char m_AnimatedTextures; // animated_textures
    };

    // The projectile companion of mines and countermeasures, and the base of
    // CCliMunitionArchetype.
    // Retail: freelancer.exe, class Archetype::CliProj.
    class CCliProjArchetype : public CCliObjArchetype
    {
    public:
        CCliProjArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        float GetConstEffectDelay() const { return m_ConstEffectDelay; }
        IDString const& GetConstEffect() const { return m_ConstEffect; }
        IDString const& GetOneShotSound() const { return m_OneShotSound; }

    protected:
        float m_ConstEffectDelay;     // ctor stores 0
        IDString m_ConstEffect;
        IDString m_OneShotSound;
    };

    // The attached-FX companion: particles and use_throttle.
    // Retail: freelancer.exe, class Archetype::CliEQAttachedFX.
    class CCliEQAttachedFXArchetype : public CCliObjArchetype
    {
    public:
        CCliEQAttachedFXArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticles() const { return m_Particles; }
        bool IsThrottleUsed() const { return m_UseThrottle; }

    private:
        IDString m_Particles;         // "particles"
        bool m_UseThrottle;           // "use_throttle"
    };

    // The asteroid companion. Its Read only forwards to the base parser (so no override);
    // Inherit is the root assignment without the base Inherit's deep LOD copy.
    // Retail: freelancer.exe, class Archetype::CliAsteroid.
    class CCliAsteroidArchetype : public CCliObjArchetype
    {
    public:
        void Inherit(ICliObj* donor) override;
    };

    // The dynamic asteroid companion: particle_effect. Redefine is the base one.
    // Retail: freelancer.exe, class Archetype::CliDynamicAsteroid.
    class CCliDynamicAsteroidArchetype : public CCliObjArchetype
    {
    public:
        CCliDynamicAsteroidArchetype();

        bool Read(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticleEffect() const { return m_ParticleEffect; }
        bool HasParticleEffect() const { return m_HasParticleEffect; }

    private:
        IDString m_ParticleEffect;   // "particle_effect"
        bool m_HasParticleEffect;     // set with it
    };

    // The tractor companion: beam color, operating effect and completion sound.
    // Retail: freelancer.exe, class Archetype::CliEQTractor.
    class CCliTractorArchetype : public CCliObjArchetype
    {
    public:
        CCliTractorArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetOperatingEffect() const { return m_OperatingEffect; }
        IDString const& GetCompleteSound() const { return m_CompleteSound; }
        // The beam colour bytes: red, green, blue.
        unsigned char const* GetColor() const { return m_Color; }

    private:
        unsigned char m_Color[3];     // "color" (truncated to bytes), ctor 0xff each
        IDString m_OperatingEffect;   // "operating_effect"
        IDString m_CompleteSound;     // "tractor_complete_snd"
    };

    // The thruster companion: particles and hp_particles. In the original its Redefine is
    // shared with CCliSolarArchetype.
    // Retail: freelancer.exe, class Archetype::CliEQThruster.
    class CCliEQThrusterArchetype : public CCliObjArchetype
    {
    public:
        CCliEQThrusterArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetParticles() const { return m_Particles; }
        CacheString const& GetHPParticles() const { return m_HPParticles; }

    private:
        IDString m_Particles;        // "particles"
        CacheString m_HPParticles;    // "hp_particles"
    };

    // The internal-FX companion: use sound and its sound cones.
    // Retail: freelancer.exe, class Archetype::CliEQInternalFX.
    class CCliInternalFXArchetype : public CCliObjArchetype
    {
    public:
        CCliInternalFXArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetUseSound() const { return m_UseSound; }

    private:
        IDString m_UseSound;             // "use_sound"
        float m_InsideSoundCone;           // "inside_sound_cone", ctor 360
        float m_OutsideSoundCone;          // "outside_sound_cone", ctor 360
        float m_OutsideConeAttenuation;    // "outside_cone_attenuation", ctor 0
    };

    // The light companion: colors, bulb and glow sizes, blinking and flare cone.
    // FlashLight.cpp reads the fields.
    // Retail: freelancer.exe, class Archetype::CliEQLight.
    class CCliEQLightArchetype : public CCliObjArchetype
    {
    public:
        CCliEQLightArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        ColorRGB Color;         // "color" / 255
        ColorRGB GlowColor;      // "glow_color" / 255 (seeded by color while all zero)
        ColorRGB MinColor;       // "min_color" / 255
        float BulbSize;          // "bulb_size", ctor 1
        float GlowSize;          // "glow_size", ctor 1
        float AvgDelay;          // "avg_delay", ctor 0
        float BlinkDuration;     // "blink_duration", ctor 0.3
        float Intensity;         // "intensity", ctor 0
        float FlareConeCos[2];   // "flare_cone": cos(value 1), cos(value 0); ctor -1, -1
        float LightsourceCone;   // "lightsource_cone", ctor 180
    };

    // The munition companion: the projectile keys, HP_trail_parent, the munition_hit_effect
    // CreateID list and the live EffectArch* built from it.
    // Retail: freelancer.exe, class Archetype::CliMunition.
    class CCliMunitionArchetype : public CCliProjArchetype
    {
    public:
        CCliMunitionArchetype();
        ~CCliMunitionArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;
        void ReleaseResources() override;

        // Random pick from m_LiveEffects.
        EffectArch* PickLiveEffect();

        CacheString const& GetHPTrailParent() const { return m_HPTrailParent; }

    protected:
        void ReleaseLiveEffects();
        void RebuildLiveEffects(unsigned arg);

    private:
        CacheString m_HPTrailParent;
        CliVc6Vector<unsigned> m_HitEffectIDs;
        CliVc6Vector<EffectArch*> m_LiveEffects;
    };

    // The shield companion: the base companion with an empty RealizeMaterials, so it never
    // realizes its resolved materials nor hooks up engine components the way the base does.
    // Retail: freelancer.exe, class Archetype::CliEQShield.
    class CCliEQShieldArchetype : public CCliObjArchetype
    {
    public:
        void RealizeMaterials() override;
    };

    // The repair droid companion: active_effect. In the original its Redefine is shared with
    // CCliShieldGeneratorArchetype.
    // Retail: freelancer.exe, class Archetype::CliEQRepairDroid.
    class CCliRepairDroidArchetype : public CCliObjArchetype
    {
    public:
        CCliRepairDroidArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetActiveEffect() const { return m_ActiveEffect; }

    private:
        IDString m_ActiveEffect;     // "active_effect"
    };

    // The shield generator companion: collapse and rebuild effects, and shield_hit_effects,
    // held in the same distance records as the base's surface_hit_effects.
    // Retail: freelancer.exe, class Archetype::CliEQShieldGenerator.
    class CCliShieldGeneratorArchetype : public CCliObjArchetype
    {
    public:
        CCliShieldGeneratorArchetype();
        ~CCliShieldGeneratorArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        void LoadHitEffects(unsigned arg) override;
        void ReleaseHitEffects() override;

        // Non-virtual; the shield-hit twin of PickDistanceRecord over m_ShieldHitEffects.
        EffectArch* PickShieldHitEffect(float distance);

        IDString const& GetCollapseParticle() const { return m_CollapseParticle; }
        IDString const& GetCollapseSound() const { return m_CollapseSound; }
        IDString const& GetRebuiltSound() const { return m_RebuiltSound; }

    private:
        IDString m_CollapseParticle;                       // "shield_collapse_particle"
        IDString m_CollapseSound;                           // "shield_collapse_sound"
        IDString m_RebuiltSound;                            // "shield_rebuilt_sound"
        CliVc6Vector<CliDistanceRecord> m_ShieldHitEffects; // "shield_hit_effects"
    };

    // The launcher companion of mine and countermeasure droppers, and the base of
    // CCliGunArchetype: muzzle flash, light animation and dry-fire sound.
    // Retail: freelancer.exe, class Archetype::CliEQLauncher.
    class CCliLauncherArchetype : public CCliObjArchetype
    {
    public:
        CCliLauncherArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;
        unsigned long Load(int loadMode) override;

        IDString FlashParticle;     // "flash_particle_name"
        float FlashRadius;           // "flash_radius", ctor 4.0

        unsigned LightAnimLength;

        char LightAnim[0x20];       // "light_anim", at most 0x1f chars + NUL
        IDString DryFireSound;      // "dry_fire_sound"

    protected:
        // The fixed-string assign of LightAnim: a null source empties it; otherwise strlen
        // clamped to 0x1f, copied, NUL-terminated, and the length stored in LightAnimLength.
        void AssignLightAnim(char const* text);
    };

    // The gun companion: the launcher plus turret_sound. Read chains to the launcher's first;
    // Redefine and Load are the launcher's.
    // Retail: freelancer.exe, class Archetype::CliEQGun.
    class CCliGunArchetype : public CCliLauncherArchetype
    {
    public:
        CCliGunArchetype();

        bool Read(INIReader* reader) override;
        void Inherit(ICliObj* donor) override;

        IDString const& GetTurretSound() const { return m_TurretSound; }

    private:
        IDString m_TurretSound;      // "turret_sound"
    };

    // The engine companion: sound cones, rumble, character and cruise sounds with their
    // ranges, and the flame, trail and cruise-disrupt effects.
    // Retail: freelancer.exe, class Archetype::CliEQEngine.
    class CCliEngineArchetype : public CCliObjArchetype
    {
    public:
        CCliEngineArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        unsigned GetInsideSoundCone() const { return m_InsideSoundCone; }
        unsigned GetOutsideSoundCone() const { return m_OutsideSoundCone; }
        float GetOutsideConeAttenuation() const { return m_OutsideConeAttenuation; }
        IDString const& GetRumbleSound() const { return m_RumbleSound; }
        int const* GetRumblePitchRange() const { return m_RumblePitchRange; }
        int const* GetRumbleAttenRange() const { return m_RumbleAttenRange; }
        IDString const& GetCharacterLoopSound() const { return m_CharacterLoopSound; }
        int const* GetCharacterPitchRange() const { return m_CharacterPitchRange; }
        IDString const& GetFlameEffect() const { return m_FlameEffect; }
        IDString const& GetTrailEffect() const { return m_TrailEffect; }
        IDString const& GetTrailEffectPlayer() const { return m_TrailEffectPlayer; }
        IDString const& GetCruiseDisruptEffect() const { return m_CruiseDisruptEffect; }

        // The sound cue members in the order of the engine's sound emitter slots.
        static IDString CCliEngineArchetype::* const SOUND_CUES[];

    private:
        unsigned m_InsideSoundCone;        // GetValueInt, ctor 0
        unsigned m_OutsideSoundCone;        // GetValueInt, ctor 0x168
        float m_OutsideConeAttenuation;
        IDString m_RumbleSound;
        int m_RumblePitchRange[2];
        int m_RumbleAttenRange[2];
        IDString m_CharacterStartSound;
        IDString m_CharacterLoopSound;
        int m_CharacterPitchRange[2];
        IDString m_EngineKillSound;
        IDString m_CruiseStartSound;
        IDString m_CruiseLoopSound;
        IDString m_CruiseStopSound;
        IDString m_CruiseDisruptSound;
        IDString m_CruiseBackfireSound;
        IDString m_FlameEffect;
        IDString m_TrailEffect;
        IDString m_TrailEffectPlayer;
        IDString m_CruiseDisruptEffect;
    };

    // The trade lane companion: player and ship effect ids, ring effects, timings and spin,
    // and the five effects resolved while the lane holds a reference.
    // Retail: freelancer.exe, class Archetype::CliEQTradeLane.
    class CCliTradeLaneArchetype : public CCliObjArchetype
    {
    public:
        CCliTradeLaneArchetype();

        bool Read(INIReader* reader) override;
        void Redefine(ICliObj* donor) override;
        void Inherit(ICliObj* donor) override;

        void AddEffectRef();
        int ReleaseEffectRef();


        IDString PlayerEnter;        // "tl_player_enter"
        IDString PlayerTravel;       // "tl_player_travel"
        IDString PlayerSplash;       // "tl_player_splash"
        IDString PlayerExit;         // "tl_player_exit"
        IDString PlayerDisrupt;      // "tl_player_disrupt"
        IDString ShipEnter;          // "tl_ship_enter"
        IDString ShipTravel;         // "tl_ship_travel"
        IDString ShipSplash;         // "tl_ship_splash"
        IDString ShipExit;           // "tl_ship_exit"
        IDString ShipDisrupt;        // "tl_ship_disrupt"
        IDString RingActive;         // "tl_ring_active"
        IDString RingShield;         // "tl_ring_shield"
        IDString RingTube;           // "tl_ring_tube"
        IDString RingActiveStart;    // "tl_ring_active_start"
        IDString RingActiveLoop;     // "tl_ring_active_loop"
        IDString RingActiveEnd;      // "tl_ring_active_end"
        float SecsBeforeEnter;        // ctor 1
        float SecsBeforeExit;         // ctor 1
        float SecsBeforeSplash;       // ctor 1
        float ActivationStart;        // ctor 600
        float ActivationEnd;          // ctor 300
        float SpinAccel;              // ctor 25
        float SpinMax;                // ctor 50
        int EffectRefCount;           // ctor 0
        EffectArch* Effects[5];      // player effect, else the ship one (AddEffectRef)
    };

    class CCliObjFactoryArchetype final : public ICliObjFactory
    {
    public:
        void Create(int typeID, ICliObj** out) override;
    };

    // The factory WinMain hands to DataConfig::startup.
    extern CCliObjFactoryArchetype g_CliObjFactory;

    // Build the companion's material cache; false applies now, true defers application.
    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply);

    // A trade lane companion's (CCliTradeLaneArchetype) effect reference: the first one
    // resolves its five player-or-ship EffectArch pointers and AddRefs them. Called by the
    // trade lane equipment FX constructor.
    void CliTradeLaneAddEffectRef(ICliObj* companion);
    // The matching release; the last one releases and clears the five. Returns the remaining
    // count. Called by the trade lane equipment FX destructor.
    int CliTradeLaneReleaseEffectRef(ICliObj* companion);

    // The base companion's distance-record pick: a random live effect of the record the
    // distance falls into, or null. Called by the game object's surface hit effects.
    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance);
    // The same pick over a CCliShieldGeneratorArchetype's shield_hit_effects.
    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance);
    // A random entry of a CCliMunitionArchetype's live effects, or null.
    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion);
    // A CCliShipArchetype companion's bay door sound ids: bay_doors_open_snd when open, else
    // bay_doors_close_snd. Read by the ship notify.
    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open);
    // A CCliSolarArchetype companion's open_sound when open, else close_sound. Read by the
    // solar notify.
    IDString const* CliSolarDoorSound(ICliObj* companion, bool open);
    // A CCliEngineArchetype companion's flame_effect, rumble_sound and character_loop_sound.
    // The companion must be a CCliEngineArchetype (callers test the archetype's class first).
    // Read by the ship object.
    IDString const* CliEngineFlameEffect(ICliObj* companion);
    IDString const* CliEngineRumbleSound(ICliObj* companion);
    IDString const* CliEngineCharacterLoopSound(ICliObj* companion);

    // A CCliProjArchetype companion's (projectiles: CCliMunitionArchetype and the rest)
    // const_effect and const_effect_delay. Read by the projectile object.
    IDString const* CliProjConstEffect(ICliObj* companion);
    float CliProjConstEffectDelay(ICliObj* companion);
    // A CCliMunitionArchetype companion's HP_trail_parent (CacheString text; "" when unset,
    // never null after the ctor's clear). Read by the guided munition.
    char const* CliMunitionHPTrailParent(ICliObj* companion);
    // A CCliDynamicAsteroidArchetype companion's has-effect flag and particle_effect. Read by
    // the dynamic asteroid update, with no class test.
    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion);
    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion);

    // Load(loadMode) the companion of every mounted, non-internal equipment in the vector
    // whose archetype resolves. Called by the player ship build (loadMode 1) and three game
    // object sites.
    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode);
    // Hook up the materials (IMatHookUp) of an engine instance and of every instance
    // IEngine::GetRelatedInstance(instance, 1, ...) walks to. Called by the player ship build
    // and eight game object and equipment paths.
    void HookUpInstanceTreeMaterials(long engineIndex);
}
