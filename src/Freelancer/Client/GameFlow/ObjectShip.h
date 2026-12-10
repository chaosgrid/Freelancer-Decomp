// CObjectShip: the player's ship as a room object in the base view, a singleton built by the
// room's player-ship pad.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp, class ShipObject.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "Space/Effects/EquipVisualSet.h"
#include "Space/Effects/FLightsCameraParticles.h"
#include "RoomControl.h"

class EquipDescList;
class CHardpointSummary;
struct CacheString;
struct ICamera;
struct ISoundSource;

namespace Archetype
{
    struct CShipArchetype;
}

// The description the room's player-ship pad builds and the ctor reads.
struct ObjectShipDesc
{
    // Everything zero, the orientation identity.
    ObjectShipDesc();
    // MallocStrfree on LaunchScript.
    ~ObjectShipDesc();

    Archetype::CShipArchetype* Ship;
    Vector Pos;
    Matrix Orient;
    // MallocStrcpy'd; the pad's ShipPlaceInfo::LaunchingScript.
    char* LaunchScript;
    unsigned char Shadow;
    float FloorHeight;                 // the room object's floor height: the pad's y
    EquipDescList const* Equipment;    // copied into the ship's own list

private:
    ObjectShipDesc(ObjectShipDesc const&) = delete;
    ObjectShipDesc& operator=(ObjectShipDesc const&) = delete;
};

// One engine flame effect, one per hardpoint of the ship model.
struct ObjectShipEngineFX
{
    // Particles cleared, Instance -1, Stopping 0, Lifetime 0.
    ObjectShipEngineFX();
    // Particles.Destroy, Instance -1, Stopping 0, Lifetime 0.
    ~ObjectShipEngineFX();

    // The old effect destroyed, the frame kept, and for an engine
    // with a flame_effect whose EffectArch resolves: the effect created and, on success,
    // Lifetime = inLifetime. An unknown flame effect FDUMPs (ObjectShip.cpp 0x84).
    void Start(unsigned archID, float inLifetime, InstanceIndex inInstance, Vector const& inPos,
               Matrix const& inOrient);
    // With an effect: its frame placed and updated; then either the stop
    // count-down (a negative Lifetime never ends) or, once stopping, destroyed when finished.
    void Update(float delta);

    FLightsCameraParticles Particles;
    InstanceIndex Instance;            // the hardpoint's engine instance
    Vector Pos;                        // the hardpoint's local position
    Matrix Orient;                     // the hardpoint's local orientation
    unsigned char Stopping;
    float Lifetime;                    // seconds left, negative = endless

private:
    ObjectShipEngineFX(ObjectShipEngineFX const&) = delete;
    ObjectShipEngineFX& operator=(ObjectShipEngineFX const&) = delete;
};

// One engine sound, in m_LoopSounds / m_RumbleSounds.
struct ObjectShipEngineSound
{
    // Instance -1, Source null.
    ObjectShipEngineSound();
    // The source's looping is cleared, but the reference is not released, as in the
    // original.
    ~ObjectShipEngineSound();

    InstanceIndex Instance;            // the hardpoint's engine instance
    ISoundSource* Source;

private:
    ObjectShipEngineSound(ObjectShipEngineSound const&) = delete;
    ObjectShipEngineSound& operator=(ObjectShipEngineSound const&) = delete;
};

// CObjectShip::m_ScriptState.
enum ShipScriptState : int
{
    SHIP_SCRIPT_NONE = 0,
    SHIP_SCRIPT_LAUNCHING = 1, // PlayLaunchScript
    SHIP_SCRIPT_LANDING = 2,   // PlayLandingScript
};

class CObjectShip : public CRoomObject
{
public:
    // The members cleared (m_Instance = -1), then Load(desc); m_Pos / m_Orient are left for
    // Load to write.
    CObjectShip(CRoomRuntime* inOwner, ObjectShipDesc const& desc);
    ~CObjectShip() override;

    bool IsVisible() override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() override;
    void DrawOpaque(ICamera* camera) override;
    void DrawTranslucent(ICamera* camera) override;
    void DrawEffects(ICamera* camera) override;

    // Caller: the Gf spawn's PlayerShip target.
    CHardpointSummary* GetHardpointSummary() const { return m_Visuals.GetSummary(); }

    // Start the engine particle effects: on each "HpEngine0<n>" hardpoint
    // (n = 1..the ship's numExhaustNozzles) of the model, the flame effect of the first engine
    // in the player's equipment. Caller: the Thorn_PlayerEnginePsys control's start.
    void StartEngineEffects();
    // Every effect told to stop. Caller: the same control's stop.
    void StopEngineEffects();
    // The sparam on every effect. Caller: the same control.
    void SetEngineSparam(float sparam);

    // Start the engine sounds: on the same hardpoints, the engines'
    // character_loop_sound (m_LoopSounds) and rumble_sound (m_RumbleSounds), looped and
    // positioned. Caller: the Thorn_PlayerEngineSound control's start.
    void StartEngineSound();
    // Every sound's looping cleared. Callers: two methods of the same control.
    void StopEngineSound();
    // Every sound's attenuation. Callers: two methods of the same control.
    void SetEngineSoundAttenuation(float attenuation);

    // Replace m_Equipment with a copy of list. Every caller follows it with RebuildModel; one
    // is NN_Inventory with the player's list.
    void SetEquipment(EquipDescList const* list);
    void SetShipArchetype(unsigned archID);
    // Rebuild the ship model; the CObjectShip singleton becomes this.
    void RebuildModel();
    // Mount a newly added item. The cargo bay (EquipDesc::CARGO_BAY_HP_NAME,
    // by pointer) -> nothing; a hardpoint the model lacks -> FDUMP (ObjectShip.cpp 0x275);
    // combined clear -> attached. id, count and health are not read.
    void MountEquipment(int combined, unsigned archID, unsigned short id,
                        CacheString const* hardpoint, int count, float health);
    // Unmount a removed item. Cargo bay -> nothing; missing hardpoint -> FDUMP
    // (ObjectShip.cpp 0x295); removeResult 0 (the item erased) -> detached. archID, id and
    // count (what the player-equipment callers pass) are not read.
    void UnmountEquipment(int removeResult, unsigned archID, unsigned id,
                          CacheString const* hardpoint, unsigned count);

    // With a launch script: a Gf sequence playing it, m_ScriptState = SHIP_SCRIPT_LAUNCHING,
    // then RequestGameflowStateFive; without one RequestGameflowMissionBriefing.
    void PlayLaunchScript();
    // Cut to black and fade in, then a Gf sequence playing script, m_ScriptState =
    // SHIP_SCRIPT_LANDING. Caller: the room pad with the pad's landing script.
    void PlayLandingScript(char const* script);

private:
    Archetype::CShipArchetype* m_Ship;
    Vector m_Pos;
    Matrix m_Orient;
    char* m_LaunchScript;                 // MallocStrcpy'd
    unsigned char m_Shadow;
    EquipDescList* m_Equipment;           // owned
    InstanceIndex m_Instance;             // -1 when no model
    EquipVisualSet m_Visuals;
    ObjectShipEngineFX* m_EngineFX;      // new[count]
    ObjectShipEngineSound* m_LoopSounds; // new[count] character_loop_sound
    ObjectShipEngineSound* m_RumbleSounds; // new[count] rumble_sound
    int m_ScriptState;                    // ShipScriptState

    void Load(ObjectShipDesc const& desc);
    // The three per-hardpoint arrays, the sounds bound to the hardpoints'
    // instances.
    void BuildHardpointArrays();
    // The Gf sequence stop callback: SHIP_SCRIPT_LAUNCHING -> RequestGameflowMissionBriefing;
    // SHIP_SCRIPT_LANDING -> SHIP_SCRIPT_NONE; SHIP_SCRIPT_NONE -> nothing.
    static void __cdecl OnScriptStopped(void* shipPtr, void* unused, unsigned char arg);

    CObjectShip(CObjectShip const&) = delete;
    CObjectShip& operator=(CObjectShip const&) = delete;
};

// The CObjectShip singleton.
CObjectShip* GFObjectShip();

// The description the room's pad table builds for a ship dealer's for-sale ship.
struct DealerShipDesc
{
    // Everything zero, the orientation identity.
    DealerShipDesc();

    Archetype::CShipArchetype* Ship;
    Vector Pos;
    Matrix Orient;
    unsigned char Shadow;
    float Height;                      // the pad's y
    EquipDescList const* Loadout;      // the package's addon list (CGoodInfo)

private:
    DealerShipDesc(DealerShipDesc const&) = delete;
    DealerShipDesc& operator=(DealerShipDesc const&) = delete;
};

// A ship for sale standing on a ship dealer's pad, built by the room's pad table for every
// ship package the base's market sells.
class CDealerShipObject : public CRoomObject  // retail: DealerShipObject
{
public:
    CDealerShipObject(CRoomRuntime* inOwner, DealerShipDesc const& desc);
    ~CDealerShipObject() override;

    bool IsVisible() override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() override;
    void DrawOpaque(ICamera* camera) override;

private:
    InstanceIndex m_Instance;            // -1 when no model
    unsigned char m_Shadow;
    EquipVisualSet m_Visuals;

    void Load(DealerShipDesc const& desc);

    CDealerShipObject(CDealerShipObject const&) = delete;
    CDealerShipObject& operator=(CDealerShipObject const&) = delete;
};

// The player's collision-group damage on a ship model: every part of
// the compound whose group is destroyed (health 0) is removed, and each such group's dmg_obj
// meshes are hung on their dmg_hp hardpoints ("DpConnect"). Callers: RebuildModel and
// ShipViewControl.
void GFShipApplyCollisionDamage(InstanceIndex instance);

// Place instance so that its "HpMount" hardpoint (identity when it has
// none) lands on frame, then the engine updates the instance. Callers: the
// CObjectShip and CDealerShipObject model loads.
void GFShipPlaceOnMount(InstanceIndex instance, Csys const* frame);

// hpName's frame relative to rootInstance: the inverse of the hardpoint's local frame times
// the inverse of its instance's world transform times the root's world transform;
// {0, identity} when summary does not know hpName. Caller: the Gf spawn's PlayerShip target
// with "HpMount".
Csys GFShipMountOffset(CHardpointSummary const* summary, char const* hpName, InstanceIndex rootInstance);

// out = m^T * v through ObjectShip.cpp's lazily acquired 3DMathEngine (TransposeTransform)
// into a local, copied to out. One body for all call sites: GFShipMountOffset (twice),
// GFShipPlaceOnMount, the engine nozzles and Debris.cpp.
class Vector;
class Matrix;
void ShipTransposeRotate(Vector& out, Matrix const& m, Vector const& v);
