// Gf ObjectShip: the player's ship as a room object in the base view, a singleton built by the
// room's player-ship pad. RTTI .?AVShipObject@@.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp.

#pragma once

// RTTI .?AVShipObject@@ at vtable 0x005cbdf0 [-4] -> COL 0x005e8c64. The pad table deletes the
// ship through slot 0 (FUN_004486d0 / FUN_004488f0).
//
// Vtable (13 slots over RoomObject 0x005e14a4): 0 FUN_00446f90 (deleting dtor), 1 / 2
// FUN_0044fd00 (false), 3 / 4 the RoomObject float, 5 LAB_004473a0, 6 LAB_00451360, 7
// LAB_00447500, 8 LAB_00447570, 9 LAB_004475b0, 10..12 the shared no-op
// (IDPMsgHandler::OnReceive).

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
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

// The description FUN_004487f0 builds on the stack and the ctor reads (0x44 bytes).
struct ObjectShipDesc
{
    // FUN_00446bf0 -- everything zero, the orientation identity.
    ObjectShipDesc();
    // FUN_00446c50 -- malloc_strfree on +0x34.
    ~ObjectShipDesc();

    Archetype::CShipArchetype* ship;             // +0x00
    Vector pos;                        // +0x04
    Matrix orient;                     // +0x10
    char* launchScript;                // +0x34 malloc_strcpy'd; FUN_004487f0: the pad's
                                       //       ShipPlaceInfo::m_LaunchingScript
    unsigned char shadow;             // +0x38 FUN_004487f0: 1
    float floorHeight;                 // +0x3c RoomObject slot 3; FUN_004487f0: the pad's y
    EquipDescList const* equipment;    // +0x40 copied into the ship's own list

private:
    ObjectShipDesc(ObjectShipDesc const&) = delete;
    ObjectShipDesc& operator=(ObjectShipDesc const&) = delete;
};

// One engine flame effect (0x44 bytes, array +0xa0, one per hardpoint of the ship model).
struct ObjectShipEngineFX
{
    // LAB_00446c60 -- Particles zero, Instance -1, m_Stopping 0, Lifetime 0.
    ObjectShipEngineFX();
    // FUN_00446c80 -- FUN_005574a0 (Particles.Destroy), Instance -1, m_Stopping 0, Lifetime 0.
    ~ObjectShipEngineFX();

    // FUN_00446ca0 -- the old effect destroyed, the frame kept, and for an engine (class 0xc)
    // with a flame_effect whose EffectArch resolves: the effect created and, on success,
    // Lifetime = InLifetime. An unknown flame effect FDUMPs (ObjectShip.cpp 0x84).
    void Start(unsigned archID, float inLifetime, InstanceIndex inInstance, Vector const& inPos,
               Matrix const& inOrient);
    // FUN_00446d90 -- with an effect: its frame placed and updated; then either the stop
    // count-down (a negative Lifetime never ends) or, once stopping, destroyed when finished.
    void Update(float delta);

    FLightsCameraParticles m_Particles;  // +0x00
    InstanceIndex m_Instance;            // +0x08 the hardpoint's engine instance
    Vector m_Pos;                        // +0x0c the hardpoint's local position
    Matrix m_Orient;                     // +0x18 the hardpoint's local orientation
    unsigned char m_Stopping;           // +0x3c
    float m_Lifetime;                    // +0x40 seconds left, negative = endless

private:
    ObjectShipEngineFX(ObjectShipEngineFX const&) = delete;
    ObjectShipEngineFX& operator=(ObjectShipEngineFX const&) = delete;
};

// One engine sound (8 bytes, arrays +0xa4 / +0xa8).
struct ObjectShipEngineSound
{
    // LAB_00446eb0 -- Instance -1, Source 0.
    ObjectShipEngineSound();
    // FUN_00446ec0 -- the source's looping is cleared, but the reference is not released
    // (retail).
    ~ObjectShipEngineSound();

    InstanceIndex instance;            // +0x00 the hardpoint's engine instance
    ISoundSource* source;              // +0x04

private:
    ObjectShipEngineSound(ObjectShipEngineSound const&) = delete;
    ObjectShipEngineSound& operator=(ObjectShipEngineSound const&) = delete;
};

// CObjectShip::m_ScriptState.
enum ShipScriptState : int
{
    SHIP_SCRIPT_NONE = 0,
    SHIP_SCRIPT_LAUNCHING = 1, // PlayLaunchScript (FUN_00447cd0)
    SHIP_SCRIPT_LANDING = 2,   // PlayLandingScript (FUN_00447c30)
};

class CObjectShip : public CRoomObject
{
public:
    // FUN_00446ef0 -- the members cleared (+0x70 = -1), then Load(Desc); Pos / Orient are left
    // for Load to write.
    CObjectShip(CRoomRuntime* inOwner, ObjectShipDesc const& desc);
    // FUN_00446fb0 (FUN_00446f90 is the deleting form).
    ~CObjectShip() override;

    bool IsVisible() override;                      // 2  FUN_0044fd00
    void Update(double deltaSeconds) override;      // 5  LAB_004473a0
    InstanceIndex GetEngineInstance() override;             // 6  LAB_00451360
    void DrawOpaque(ICamera* camera) override;      // 7  LAB_00447500
    void DrawTranslucent(ICamera* camera) override; // 8  LAB_00447570
    void DrawEffects(ICamera* camera) override;     // 9  LAB_004475b0

    // FUN_0043d940. Caller: the Gf spawn's PlayerShip target.
    CHardpointSummary* GetHardpointSummary() const { return m_Visuals.GetSummary(); }

    // FUN_00447d70 -- start the engine particle effects: on each "HpEngine0<n>" hardpoint
    // (n = 1..the ship's m_NumExhaustNozzles) of the model, the flame effect of the first engine
    // in the player's equipment. Caller: Thorn_PlayerEnginePsys IPSysControl slot 3
    // (LAB_00454150).
    void StartEngineEffects();
    // FUN_00447f00 -- every effect told to stop. Caller: slot 4 (LAB_00454170).
    void StopEngineEffects();
    // FUN_00447f50 -- slot 6 on every effect. Caller: slot 6 (LAB_004541a0).
    void SetEngineSparam(float sparam);

    // FUN_00447f90 -- start the engine sounds: on the same hardpoints, the engines'
    // character_loop_sound (+0xa4) and rumble_sound (+0xa8), looped and positioned. Caller:
    // Thorn_PlayerEngineSound ISoundControl slot 3 (LAB_004579a0).
    void StartEngineSound();
    // FUN_004481b0 -- every sound's looping cleared. Callers: slot 4 (LAB_004579c0) and
    // identity slot 14 (LAB_00457980).
    void StopEngineSound();
    // FUN_00448210 -- every sound's attenuation. Callers: slots 5 / 9 (LAB_004579e0 /
    // LAB_00457a30).
    void SetEngineSoundAttenuation(float attenuation);

    // FUN_00448540 -- replace the ship's equipment list (+0x6c) with a copy of List. Every
    // caller follows it with RebuildModel; one is NN_Inventory with the player's +0x34c list.
    void SetEquipment(EquipDescList const* list);
    // FUN_00448680.
    void SetShipArchetype(unsigned archID);
    // FUN_00447210 -- rebuild the ship model; DAT_00668a9c = this. Also reached through the
    // thunk 0x004482a0.
    void RebuildModel();
    // FUN_004477d0 -- mount a newly added item. The cargo bay (EquipDesc::CARGO_BAY_HP_NAME,
    // by pointer) -> nothing; a hardpoint the model lacks -> FDUMP (ObjectShip.cpp 0x275);
    // bCombined clear -> attached. Id, Count and Health are not read.
    void MountEquipment(int combined, unsigned archID, unsigned short id,
                        CacheString const* hardpoint, int count, float health);
    // FUN_00447850 -- unmount a removed item. Cargo bay -> nothing; missing hardpoint -> FDUMP
    // (ObjectShip.cpp 0x295); RemoveResult 0 (the item erased) -> detached. ArchId, Id and
    // Count (what the player-equipment callers pass) are not read.
    void UnmountEquipment(int removeResult, unsigned archID, unsigned id,
                          CacheString const* hardpoint, unsigned count);

    // FUN_00447cd0 -- with a launch script (+0x64): a Gf sequence playing it, +0xac = 1, then
    // FUN_00558c00; without one FUN_00558a30.
    void PlayLaunchScript();
    // FUN_00447c30 -- cut to black and fade in, then a Gf sequence playing Script, +0xac = 2.
    // Caller: the room pad FUN_00448a20 with the pad's landing script.
    void PlayLandingScript(char const* script);

private:
    Archetype::CShipArchetype* m_Ship;              // +0x30
    Vector m_Pos;                         // +0x34
    Matrix m_Orient;                      // +0x40
    char* m_LaunchScript;                 // +0x64 malloc_strcpy'd
    unsigned char m_Shadow;              // +0x68
    EquipDescList* m_Equipment;           // +0x6c owned (operator new(0xc))
    InstanceIndex m_Instance;             // +0x70 -1 when no model
    EquipVisualSet m_Visuals;            // +0x74 (summary +0x74, count +0x78)
    ObjectShipEngineFX* m_EngineFX;      // +0xa0 new[count]
    ObjectShipEngineSound* m_LoopSounds; // +0xa4 new[count] character_loop_sound
    ObjectShipEngineSound* m_RumbleSounds; // +0xa8 new[count] rumble_sound
    int m_ScriptState;                    // +0xac ShipScriptState

    // FUN_00447120.
    void Load(ObjectShipDesc const& desc);
    // FUN_00447690 -- the three per-hardpoint arrays, the sounds bound to the hardpoints'
    // instances.
    void BuildHardpointArrays();
    // LAB_00448270 (cdecl) -- the Gf sequence stop callback: +0xac 1 -> FUN_00558a30; 2 ->
    // +0xac = 0; 0 -> nothing.
    static void __cdecl OnScriptStopped(void* shipPtr, void* unused, unsigned char arg);

    CObjectShip(CObjectShip const&) = delete;
    CObjectShip& operator=(CObjectShip const&) = delete;
};

// FUN_00446be0 -- DAT_00668a9c.
CObjectShip* GFObjectShip();

// The description FUN_00448700 builds on the stack for a ship dealer's for-sale ship (0x40
// bytes, ctor FUN_00443770; its destructor is the shared empty function at 0x004487cc).
struct DealerShipDesc
{
    // FUN_00443770 -- everything zero, the orientation identity.
    DealerShipDesc();

    Archetype::CShipArchetype* ship;             // +0x00
    Vector pos;                        // +0x04
    Matrix orient;                     // +0x10
    unsigned char shadow;             // +0x34 FUN_00448700: 1
    float height;                      // +0x38 FUN_00448700: the pad's y
    EquipDescList const* loadout;      // +0x3c the package's addon list (GoodInfo +0x94)

private:
    DealerShipDesc(DealerShipDesc const&) = delete;
    DealerShipDesc& operator=(DealerShipDesc const&) = delete;
};

// DealerShipObject (RTTI .?AVDealerShipObject@@, vtable 0x005cb8d4, size 0x64) -- a ship for
// sale standing on a ship dealer's pad, built by the room's pad table (FUN_00448700) for every
// ship package the base's market sells.
//
// Vtable (13 slots): 0 FUN_00443880 (deleting dtor), 1 / 2 FUN_0044fd00 (false), 3 / 4 the
// RoomObject float, 5 LAB_00443a10, 6 LAB_00443870 (ICF-shared with Gf::ObjectProp), 7
// FUN_00443a30, 8 / 9 and 10..12 the shared no-ops.
class CDealerShipObject : public CRoomObject
{
public:
    // FUN_004437d0.
    CDealerShipObject(CRoomRuntime* inOwner, DealerShipDesc const& desc);
    // FUN_004438a0 (FUN_00443880 the deleting form).
    ~CDealerShipObject() override;

    bool IsVisible() override;                      // 2  FUN_0044fd00
    void Update(double deltaSeconds) override;      // 5  LAB_00443a10
    InstanceIndex GetEngineInstance() override;             // 6  LAB_00443870
    void DrawOpaque(ICamera* camera) override;      // 7  FUN_00443a30

private:
    InstanceIndex m_Instance;            // +0x30 -1 when no model
    unsigned char m_Shadow;             // +0x34
    EquipVisualSet m_Visuals;           // +0x38 (count +0x3c)

    // FUN_00443920.
    void Load(DealerShipDesc const& desc);

    CDealerShipObject(CDealerShipObject const&) = delete;
    CDealerShipObject& operator=(CDealerShipObject const&) = delete;
};

// FUN_004482b0 (cdecl) -- the player's collision-group damage on a ship model: every part of
// the compound whose group is destroyed (health 0) is removed, and each such group's dmg_obj
// meshes are hung on their dmg_hp hardpoints ("DpConnect"). Callers: RebuildModel and
// ShipViewControl.
void GFShipApplyCollisionDamage(InstanceIndex instance);

// FUN_00448c40 (cdecl) -- place Instance so that its "HpMount" hardpoint (identity when it has
// none) lands on Frame, then Engine UpdateInstance(Instance, 0, 0). Callers: the
// CObjectShip and CDealerShipObject model loads.
void GFShipPlaceOnMount(InstanceIndex instance, Csys const* frame);

// FUN_004478c0 (cdecl, hidden return) -- HpName's frame relative to RootInstance: the inverse
// of the hardpoint's local frame times the inverse of its instance's world transform times the
// root's world transform; {0, identity} when Summary does not know HpName. Caller: the Gf
// spawn's PlayerShip target with "HpMount".
Csys GFShipMountOffset(CHardpointSummary const* summary, char const* hpName, InstanceIndex rootInstance);

// FUN_00447be0 (cdecl Out, M, V) -- Out = M^T * V through ObjectShip.cpp's lazily acquired
// 3DMathEngine DAT_00668a98 (TransposeTransform, slot +0x38) into a local, copied to *Out.
// Retail has one body for all five call sites: FUN_004478c0 (twice), FUN_00448c40, the engine
// nozzles FUN_00528d70 and Debris.cpp FUN_005301d0.
class Vector;
class Matrix;
void ShipTransposeRotate(Vector& out, Matrix const& m, Vector const& v);
