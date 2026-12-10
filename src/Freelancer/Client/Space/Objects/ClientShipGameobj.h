// Declarations of the ship game object (CClientShipGameobj) and its tradelane and ship flag
// bits.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#pragma once

#include "EquippedObj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"

// Bits of CClientShipGameobj::m_TradeLaneShipFlags, kept by TradeLaneRingRuntime.cpp.
enum TradeLaneShipFlag
{
    TRADE_LANE_FLAG_SIDE_KEY = 0x1,   // the ring node's side key; picks the side of the ring's lane hardpoint
    TRADE_LANE_FLAG_RING_SIDE = 0x2,  // the ship's side of the exit ring (GetRingSide)
    TRADE_LANE_FLAG_TRAVEL_FX = 0x20, // the travel effect was started (once)
    TRADE_LANE_FLAG_TUNNEL_FX = 0x40, // the player's tunnel companion (TradeLaneTunnelCompanion) is running
    TRADE_LANE_FLAG_RIDING = 0x80    // the ship is riding the lane
};

// CClientShipGameobj::m_ShipFlags.
enum ShipFlag
{
    // Set by OnMunitionHit for a non-shield hit; the first-person camera shakes and clears it.
    SHIP_FLAG_HULL_HIT = 0x1,
    SHIP_FLAG_SHIELD_HIT = 0x2,    // set by OnMunitionHit for a shield hit; the camera shakes and clears it
    // IClientImpl.cpp: a pending trade request; HUDReputationColor shows the ship purple.
    SHIP_FLAG_TRADE_REQUEST = 0x4,
    SHIP_FLAG_LANDING = 0x8,      // set by RequestLand; the atmosphere burn effect leaves the list
};

// The game object of a ship: jumps, docking, tradelanes, the pilot mesh and the ship's
// IObjAffect calls.
class CClientShipGameobj : public CClientEquippedObj
{
public:
    CClientShipGameobj();
    ~CClientShipGameobj() override;

    // INotify.
    void Notify(Event code, void* param) override;

    // CreateOfClass(CLASS_SHIP, arch), Open, CEqObj::Connect(INotify*).
    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned const& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    void UpdateDrawLighting(CSpaceCamera* camera) override;
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    void ApplyDamageList(DamageList const& damage) override;
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    void Explode(Vector const* pos) override;
    void UpdateNebula(float dt) override;
    // CClientEquippedObj's LightFuse and, when it lit g_DeathCommFuse, the formation / follow
    // followers' behaviours are told (EVENT_OBJECT_DYING with this ship's id) and the player
    // drops this ship as its target.
    bool LightFuse(unsigned sourceID, IDString const* fuseID, unsigned short subObjID, float atT,
                 float lifetime) override;
    // The body is CClientEquippedObj::ShipHandleEquipUpdate (ClientShipGameobj.cpp).
    unsigned char HandleEquipMsg(SpaceCommand const* command) override;
    // The "fire failed" beep, rate-limited by m_FireFailedCooldown.
    virtual void PlayFireFailedSound();

    // IObjAffect overrides.
    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    int SetFormationLeader(IObjRW* leader) override;
    int SetFormationOffset(Vector const& offset) override;
    int AddFormationFollower(IObjRW* follower) override;
    int RemoveFormationFollower(IObjRW* follower) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                int flag, CRequestCB* callback) override;
    int RequestCancel(int requestType, unsigned const* targetID, int arg3) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     bool fastExit, float speed) override;
    int StopTradelane() override;
    int PlayShipVoice(int argA, int argB) override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

    // The client side of a launch, called by the IClient launch handler with the dock game
    // object found in the ObjDB and the launch-point index. Only the player's character
    // launches (GetID against GetPlayerCharacterID): CShip::Launch, seven seconds of suppressed
    // player collisions, and -- when this is the watched player ship -- the docking camera
    // placed on the dock's "HPLaunchCam<A+Index>" hardpoint, else "HPDockCam<A+Index>", else
    // the player camera.
    void LaunchFromDock(CClientGameobj* dockGo, int launchIndex);

    // The client side of a landing, called by the IClient land handler with the dock game
    // object (null when it is not in the ObjDB) and the base id. SHIP_FLAG_LANDING; with a
    // dock, a CAction_Land (ActionLand.h), the axis throttle zeroed and, for the watched player
    // ship, the docking camera on the dock's "HPDockCam" 'A' hardpoint and its three-second
    // fade. Without a dock the player's ship asks for the base straight away and cuts the
    // screen to black; any other ship goes through MarkForRemoval(true).
    void RequestLand(CClientGameobj* dockGo, unsigned const* baseID);

    // The jump state machine (JumpState): idle, jump out (the CAction_JumpOut swing), into the
    // tunnel, system switch requested, jump in, done. Each state runs its entry work (and the
    // JumpShipEffect's hook); any other value warns. The state lands in m_JumpState and the
    // effect's clock restarts.
    void SetJumpState(int state);
    // The jump out through gate (the gate / hole solar game object): a fresh JumpShipEffect for
    // it in m_JumpEffect, JUMP_STATE_JUMP_OUT, and a CAction_JumpOut over the effect's
    // JumpOutTime. Caller: the IClient system-switch-out handler.
    void BeginJumpOut(CClientGameobj* gate);
    // The jump in at pos / orient: m_JumpInReady = 1; the player's ship stores them in its
    // effect and raises the camera cut, any other ship gets a fresh no-gate JumpShipEffect with
    // them and goes to JUMP_STATE_JUMP_IN. Caller: the IClient system-switch-in handler.
    void BeginJumpIn(Vector const* pos, Matrix const* orient);
    // `this` is never read: gate narrowed to a CSolar ((class & 0x303) == 0x303), its
    // destination system stored as the pending jump system (flag 0). Caller: the
    // system-switch-out handler for a gate type with neither bit 0x40 nor 0x800.
    void RequestSystemSwitch(CClientGameobj* gate);
    // The object narrowed to a CShip ((class & 0x503) == 0x503), then
    // CShip::AirlockIn(pos, orient). Caller: the system-switch-in handler.
    void AirlockIn(Vector const& pos, Matrix const& orient);
    // The pilot mesh: with a non-empty pilotMesh and an "HpPilot" hardpoint on the ship, the
    // simple archetype pilotMesh names goes to m_PilotMeshArch (load, companion Load(0),
    // CreateInstance -> m_PilotMeshHolder), and m_PilotTransform becomes {HpPilot's
    // orientation, HpPilot's position minus the pilot mesh's "HpConnect" position}. Caller:
    // PostCreateInit with the ship companion's pilot_mesh.
    void AttachPilotMesh(IDString const* pilotMesh);
    // The connection id is never read. The next target: every object in the ship's scanner
    // list (EquipManager::FindFirst(EQUIP_TYPE_SCANNER)) that the CShip calls an enemy and that
    // is not dying; a CSimple also needs a type bit of OBJ_SHIP_MASK or a watch-listed game
    // object. The nearest watch-listed one wins, else the nearest of all; null without a
    // scanner. Caller: HUD_Target.
    IObjRW* PickNextTarget(int connectionID);
    // The player's target: IObjAffect SetTarget with the player's connection, then every gun
    // (EquipTraverser(EQUIP_TYPE_GUN)) re-aimed at it through
    // CClientEquippedObj::SetGunTarget. Caller: HUD_Target.
    void SetTargetWithGuns(IObjRW* target, unsigned short subTarget);
    // The tractor: false without a tractor (FindFirst(EQUIP_TYPE_TRACTOR)); with a target and
    // a tractor that is not destroyed, a CLoot target ((class & 0x803) == 0x803) gets
    // IObjAffect TractorSingle; otherwise ToggleItem with false. True whenever there is a
    // tractor. Caller: HUD_Target.
    bool RequestTractor(IObjRW* target);
    // The answer to the request RequestEvent sent: the pending callback (m_PendingRequestCB)
    // hears (result, code, extra) and is dropped when it answers false (no callback: "stale
    // request detected"); the player's ship then plays the docking voice line for result 0 / 2
    // and code 0..5. Caller: the IClient REQUEST_RETURNED handler, on
    // whatever game object the id names.
    void RequestReturned(int result, int code, int extra);
    // g_SndCargoJettisoned at the hull's hpBaySurface hardpoint (the bay-door sequence of
    // Notify's BAY_STATE_CHANGED, with that sound). Caller: the CREATELOOT handler for a
    // jettison request, on the owner's game object.
    void PlayCargoJettisonSound();

    int GetJumpState() const { return m_JumpState; }
    // Clears the whole trade lane flag dword (both flag bytes and the two unused ones).
    void ResetTradeLaneFlags() { m_TradeLaneFlags = 0; }
    unsigned char GetTradeLaneShipFlags() const { return m_TradeLaneShipFlags; }
    void SetTradeLaneShipFlags(unsigned char flags) { m_TradeLaneShipFlags = flags; }
    void AddTradeLaneShipFlags(unsigned char flags) { m_TradeLaneShipFlags |= flags; }
    void ClearTradeLaneShipFlags(unsigned char flags) { m_TradeLaneShipFlags &= ~flags; }
    unsigned char GetTradeLaneOneshotFlags() const { return m_TradeLaneOneshotFlags; }
    void AddTradeLaneOneshotFlags(unsigned char flags) { m_TradeLaneOneshotFlags |= flags; }
    void ClearTradeLaneOneshotFlags(unsigned char flags) { m_TradeLaneOneshotFlags &= ~flags; }
    JumpShipEffect* GetJumpEffect() const { return m_JumpEffect; }
    unsigned char GetShipFlags() const { return m_ShipFlags; }
    void AddShipFlags(unsigned char flags) { m_ShipFlags = (unsigned char)(m_ShipFlags | flags); }
    void ClearShipFlags(unsigned char flags) { m_ShipFlags = (unsigned char)(m_ShipFlags & ~flags); }

private:
    // ---- data (the constructor zeroes all of it) ----------------------------------------
    // While the countdown is non-zero the update runs it down by dt; once it reaches 0,
    // CShip::CloseBay runs m_BayCloseCount times and both return to 0. The writer is the
    // server arm of JettisonCargo: one more close per jettison, the countdown += OpenBay's
    // result + CShip::JETTISON_CLEARANCE_TIME.
    float m_BayCloseTimer;
    int m_BayCloseCount;
    CRequestCB* m_PendingRequestCB;             // RequestEvent stores its callback, RequestCancel clears it
    ISoundSource* m_ThrusterSound;          // the destructor stops and releases it
    // An effect companion (arch, sound, particle, light) the destructor clears.
    EffectCompanion m_AtmosphereBurnCompanion;
    Archetype::CRootArchetype* m_PilotMeshArch;      // the destructor releases it
    CMeshHolder m_PilotMeshHolder;
    Transform m_PilotTransform;             // identity orientation, zero position
    Archetype::ISound* m_FireFailedSoundArch;     // fire-failed sound archetype
    ISoundSource* m_FireFailedSound;         // the destructor stops and releases it
    float m_FireFailedCooldown;                 // the update runs it down by dt while above 0
    unsigned char m_HullBreachWarned;
    // The JumpState SetJumpState stores last. Readers: the draw pass (the tunnel states),
    // StarSys music, SetJumpState itself (JUMP_STATE_ARRIVED).
    int m_JumpState;
    unsigned char m_JumpInReady;         // BeginJumpIn sets 1
public:
    // The tradelane ring the ship is on and the two tradelane ring effect companions.
    TradeLaneRingRuntime* TradeLaneRing; // the ring node the ship is on (TradeLaneRingRuntime.cpp)
    EffectCompanion TradeLaneShipCompanion;   // companion (arch, sound, particle, light)
    EffectCompanion TradeLaneTunnelCompanion; // companion
private:
    union
    {
        unsigned m_TradeLaneFlags;              // the constructor and the trade lane code clear the dword
        struct
        {
            unsigned char m_TradeLaneShipFlags;    // TradeLaneShipFlag
            // The one-shot effects already started: bit 0 splash, bit 1 enter, bit 2 exit /
            // disrupt.
            unsigned char m_TradeLaneOneshotFlags;
            // The two bytes after it are never accessed on their own (only by the dword clears).
        };
    };
    // Built by BeginJumpOut or BeginJumpIn, deleted by SetJumpState(JUMP_STATE_NONE),
    // BeginJumpOut, BeginJumpIn and the destructor. SetJumpState's tail clears its clock.
    JumpShipEffect* m_JumpEffect;
    // ShipFlag bits: SHIP_FLAG_HULL_HIT / SHIP_FLAG_SHIELD_HIT set by OnMunitionHit, both
    // cleared by PostCreateInit, SHIP_FLAG_LANDING set by RequestLand. The constructor clears
    // the two hit bits and then stores 0.
    unsigned char m_ShipFlags;
};
