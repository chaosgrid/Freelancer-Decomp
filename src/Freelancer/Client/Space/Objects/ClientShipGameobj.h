// Declarations of the ship game object (CClientShipGameobj) and its tradelane and ship flag
// bits.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#pragma once

#include "EquippedObj.h"          // CClientEquippedObj
#include "Common/Graphics/MeshHolder.h"   // CMeshHolder (+0x108)
#include "Common/Csys.h"                        // Transform (+0x118)

// Bits of CClientShipGameobj::m_TradeLaneShipFlags (+0x184), kept by TradeLaneRingRuntime.cpp.
enum TradeLaneShipFlag
{
    TRADE_LANE_FLAG_SIDE_KEY = 0x1,   // the ring node's side key; picks the side of the ring's lane hardpoint
    TRADE_LANE_FLAG_RING_SIDE = 0x2,  // the ship's side of the exit ring (get_ring_side)
    TRADE_LANE_FLAG_TRAVEL_FX = 0x20, // FUN_00514750 started the travel effect (once)
    TRADE_LANE_FLAG_TUNNEL_FX = 0x40, // the player's tunnel companion (+0x174) is running
    TRADE_LANE_FLAG_RIDING = 0x80    // the ship is riding the lane
};

// CClientShipGameobj::m_ShipFlags (+0x18c).
enum ShipFlag
{
    SHIP_FLAG_HULL_HIT = 0x1,      // set by OnMunitionHit (FUN_00545ed0) for a non-shield hit; the first-person camera shakes and clears it
    SHIP_FLAG_SHIELD_HIT = 0x2,    // set by OnMunitionHit for a shield hit; the camera shakes and clears it
    SHIP_FLAG_TRADE_REQUEST = 0x4, // IClientImpl.cpp FUN_005a61c0: a pending trade request; HUDReputationColor shows the ship purple
    SHIP_FLAG_LANDING = 0x8,      // set by RequestLand (FUN_00543b40); the atmosphere burn effect leaves the list
};

class CClientShipGameobj : public CClientEquippedObj
{
public:
    // FUN_00543380.
    CClientShipGameobj();
    // FUN_005444a0; deleting wrapper FUN_00543500.
    ~CClientShipGameobj() override;

    // INotify -- FUN_00545670.
    void Notify(Event code, void* param) override;

    // 90 +0x168 LAB_00546550: FUN_00539bc0(0x503, Arch), open, CEqObj::connect(INotify*).
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_005465d0.
    bool Find(unsigned const& id) override;
    // 92 +0x170 FUN_005447b0.
    void PostCreateInit() override;
    // 93 +0x174 FUN_00545050.
    void Update(float dt) override;
    // 97 +0x184 FUN_00546480.
    void UpdateDrawLighting(CSpaceCamera* camera) override;
    // 98 +0x188 FUN_00546050.
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    // 102 +0x198 FUN_00545f50.
    void ApplyDamageList(DamageList const& damage) override;
    // 104 +0x1a0 FUN_00545e90.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // 105 +0x1a4 FUN_00545ed0.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 108 +0x1b0 FUN_00545d80.
    void Explode(Vector const* pos) override;
    // 110 +0x1b8 FUN_005455b0.
    void UpdateNebula(float dt) override;
    // 112 +0x1c0 FUN_00545a90: EquippedObj's ignite and, when it lit DEATH_COMM_FUSE, the
    // formation / follow followers' behaviours are told (event 7 with this ship's id) and the
    // player drops this ship as its target.
    bool LightFuse(unsigned sourceID, IDString const* fuseID, unsigned short subObjID, float atT,
                 float lifetime) override;
    // 115 +0x1cc FUN_00544d70. Port: CClientEquippedObj::ShipHandleEquipUpdate (ClientShipGameobj.cpp).
    unsigned char HandleEquipMsg(SpaceCommand const* command) override;
    // 116 +0x1d0 LAB_00545cc0: empty.
    virtual void PlayFireFailedSound();

    // IObjAffect overrides (.rdata:005dfcec).
    int SetThrottle(float throttle) override;                               // 00546640
    int SetAxisThrottle(Vector const& axisThrottle) override;              // 00546680
    int SetNudgeVec(Vector const& nudgeVec) override;                      // 005466c0
    int SetStrafeDir(StrafeDir dir) override;                              // 00546700
    int SetFormationLeader(IObjRW* leader) override;                       // 00547140
    int SetFormationOffset(Vector const& offset) override;                 // 005470f0
    int AddFormationFollower(IObjRW* follower) override;                   // 00547190
    int RemoveFormationFollower(IObjRW* follower) override;                // 005471c0
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override; // 005467e0
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override; // 005468e0
    int ToggleCruise(bool engage, bool arg2, int sourceClient) override;        // 00546a10
    int ToggleThrusters(bool activate, int sourceClient) override;                  // 00546b50
    int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                int flag, CRequestCB* callback) override;                   // 00546df0
    int RequestCancel(int requestType, unsigned const* targetID, int arg3) override; // 00546e40
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     bool fastExit, float speed) override;                  // 00546e90
    int StopTradelane() override;                                           // 00546f80
    int Slot6C(int argA, int argB) override;                                // 00547250
    int LaunchComplete(unsigned baseObjID) override;                        // 005471f0
    int JumpInComplete(unsigned systemID) override;                         // 00547220

    // FUN_00543d50 -- the client side of a launch, called by the IClient launch handler
    // (LAB_0053d7e0) with the dock gameobj found in bucket 0 and the launch-point index. Only the player's character launches (get_id vs DAT_00673378):
    // CShip::launch, seven seconds of suppressed player collisions (FUN_005544d0), and -- when
    // this is the watched player ship -- the docking camera placed on the dock's
    // "HPLaunchCam<A+Index>" hardpoint, else "HPDockCam<A+Index>", else the player camera.
    void LaunchFromDock(CClientGameobj* dockGo, int launchIndex);

    // FUN_00543b40 -- the client side of a landing, called by the IClient land handler
    // FUN_0053d720 with the dock gameobj (null when it is not in the ObjDB) and the base id. Flag bit 3 of +0x18c; with a dock, an Action_Land
    // (ActionLand.h), the axis throttle zeroed and, for the watched player ship, the
    // docking camera on the dock's "HPDockCam" 'A' hardpoint and its three-second fade. Without
    // a dock the player's ship asks for the base straight away and cuts the screen to black;
    // any other ship goes through slot 87 with true.
    void RequestLand(CClientGameobj* dockGo, unsigned const* baseID);

    // FUN_005437d0 -- the jump state machine: 0 idle, 1 jump out (the
    // CAction_JumpOut swing), 2 into the tunnel, 3 system switch requested, 4 jump in, 5 done.
    // Each state runs its entry work (and the JumpShipEffect's hook); any other value warns
    // (ship.cpp line 0x272). The state lands in +0x158 and the effect's clock (+0x70) restarts.
    void SetJumpState(int state);
    // FUN_00543530 -- the jump out through Gate (the gate / hole solar gameobj): a fresh
    // JumpShipEffect for it at +0x188, state 1, and an CAction_JumpOut over the effect's
    // JumpOutTime. Caller: the IClient system-switch-out handler.
    void BeginJumpOut(CClientGameobj* gate);
    // FUN_00543630 -- the jump in at Pos / Orient: +0x15c = 1; the player's ship stores them in
    // its effect and raises the camera cut, any other ship gets a fresh no-gate JumpShipEffect
    // with them and goes to state 4. Caller: the IClient system-switch-in handler.
    void BeginJumpIn(Vector const* pos, Matrix const* orient);
    // FUN_00543750 (`this` is never read) -- Gate narrowed to a CSolar ((class & 0x303) ==
    // 0x303), its DestSystem (+0x1b4) stored as the pending jump system (FUN_00548ed0, flag 0).
    // Caller: the system-switch-out handler for a gate type with neither bit 0x40 nor 0x800.
    void RequestSystemSwitch(CClientGameobj* gate);
    // FUN_005437a0 -- the object narrowed to a CShip ((class & 0x503) == 0x503), then
    // CShip::airlock_in(Pos, Orient). Caller: the system-switch-in handler.
    void AirlockIn(Vector const& pos, Matrix const& orient);
    // FUN_00544380 -- the pilot mesh: with a non-empty PilotMesh and an
    // "HpPilot" hardpoint on the ship, the simple archetype PilotMesh names goes to +0x104
    // (load, companion Load(0), create_instance -> +0x10c), and +0x118 becomes {HpPilot's
    // orientation, HpPilot's position minus the pilot mesh's "HpConnect" position}. Caller:
    // slot 92 (FUN_005447b0) with the ship companion's pilot_mesh (+0x64).
    void AttachPilotMesh(IDString const* pilotMesh);
    // FUN_005449f0 (the connection id is never read) -- the next
    // target: every object in the ship's scanner list (CEquipManager::FindFirst(0x80000),
    // ScanList +0x24 / count +0x824) that the CShip calls an enemy and that is not dying; a
    // CSimple also needs m_TypeBits & 0x7f0000 or a watch-listed gameobj (+0xa8). The nearest
    // watch-listed one wins, else the nearest of all; null without a scanner. Caller: HUD_Target
    // event 0x26.
    IObjRW* PickNextTarget(int connectionID);
    // FUN_00544b90 -- the player's target: IObjAffect set_target with the player's connection,
    // then every gun (CEquipTraverser(0x80)) re-aimed at it through FUN_005351d0
    // (CClientEquippedObj::slot_44). Callers: HUD_Target events 0x24 / 0x25 /
    // 0x26.
    void SetTargetWithGuns(IObjRW* target, unsigned short subTarget);
    // FUN_00544c30 -- the tractor: false without a tractor (FindFirst(0x100000)); with a Target
    // and a tractor that is not destroyed, a CLoot target ((class & 0x803) == 0x803) gets
    // IObjAffect vt+0x40; otherwise vt+0x4c with false. True whenever there is a tractor.
    // Caller: HUD_Target event 0x8b.
    bool RequestTractor(IObjRW* target);
    // FUN_00546d00 -- the answer to the request slot_5c sent: the pending callback (+0xec) hears
    // (Result, Code, Extra) and is dropped when it answers false (no callback: "stale request
    // detected"); the player's ship then plays the docking voice line for Result 0 / 2 and Code
    // 0..5. Caller: the IClient REQUEST_RETURNED handler LAB_0053bf80, on whatever gameobj the
    // id names.
    void RequestReturned(int result, int code, int extra);
    // FUN_00543f50 -- SND_CARGO_JETTISONED at the hull's m_HPBaySurface hardpoint (the bay-door
    // sequence of the notify, case 2, with that sound). Caller: the CREATELOOT handler
    // FUN_0053b910 for a kind-1 request, on the owner's gameobj.
    void PlayCargoJettisonSound();

    int GetJumpState() const { return m_JumpState; }
    TradeLaneRingRuntime* GetTradeLaneRing() const { return m_TradeLaneRing; }
    void SetTradeLaneRing(TradeLaneRingRuntime* ring) { m_TradeLaneRing = ring; }
    EffectCompanion const& GetTradeLaneShipCompanion() const { return m_TradeLaneShipCompanion; }
    EffectCompanion& GetTradeLaneShipCompanion() { return m_TradeLaneShipCompanion; }
    EffectCompanion const& GetTradeLaneTunnelCompanion() const { return m_TradeLaneTunnelCompanion; }
    EffectCompanion& GetTradeLaneTunnelCompanion() { return m_TradeLaneTunnelCompanion; }
    void StopTradeLaneShipCompanion() { m_TradeLaneShipCompanion.StopAndClear(); }
    void StopTradeLaneTunnelCompanion() { m_TradeLaneTunnelCompanion.StopAndClear(); }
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
    // ---- data (FUN_00543380 zeroes all of it) ------------------------------------------
    // +0xe4 / +0xe8 -- while the countdown is non-zero the update (FUN_00545050) runs it down by
    // Dt; once it reaches 0, CShip::close_bay runs +0xe8 times and both return to 0. The writer
    // is the server arm of IObjAffect slot 14 (FUN_005467e0): one more close per jettison, the
    // countdown += open_bay's result + CShip::JETTISON_CLEARANCE_TIME.
    float m_BayCloseTimer;                  // +0xe4
    int m_BayCloseCount;                    // +0xe8
    CRequestCB* m_PendingRequestCB;             // +0xec  slot_5c stores its callback, slot_60 clears
    ISoundSource* m_ThrusterSound;          // +0xf0  the dtor stops (vt+0x60) and releases (vt+8) it
    // +0xf4 .. +0x103 -- a 0x10 effect companion (arch, sound, particle, light): the dtor
    // releases +0xfc (FUN_004f7a90), +0xf8 (vt+8), +0x100 (FUN_00537ad0), then zeroes +0xf4.
    EffectCompanion m_AtmosphereBurnCompanion;
    Archetype::CRootArchetype* m_PilotMeshArch;      // +0x104 the dtor releases it
    CMeshHolder m_PilotMeshHolder;           // +0x108 FUN_00420d40 (the dtor runs FUN_00420f70)
    Transform m_PilotTransform;             // +0x118 identity orientation, zero position
    Archetype::ISound* m_FireFailedSoundArch;     // +0x148 fire-failed sound archetype
    ISoundSource* m_FireFailedSound;         // +0x14c the dtor stops and releases it
    float m_FireFailedCooldown;                 // +0x150 the update runs it down by Dt while above 0
    unsigned char m_HullBreachWarned;         // +0x154
    // +0x158 -- the JumpState FUN_005437d0 stores last. Readers: the draw pass (2 and 3),
    // StarSys music, FUN_005437d0 itself (== 5).
    int m_JumpState;
    unsigned char m_JumpInReady;         // +0x15c FUN_00543630 sets 1
    // +0x160 .. +0x183 -- one 0x24-byte member whose destructor is FUN_00544710 (inlined in the
    // Ship dtor): a dword, then two 0x10 effect companions -- the tradelane ring FX binders
    // (+0x164 / +0x174). (The Ship dtor runs with ESI = this + 0xc, so its "+0x17c" is the
    // +0x188 object below.)
    TradeLaneRingRuntime* m_TradeLaneRing; // +0x160 the ring node the ship is on (TradeLaneRingRuntime.cpp)
    EffectCompanion m_TradeLaneShipCompanion;   // +0x164 companion (arch, sound, particle, light)
    EffectCompanion m_TradeLaneTunnelCompanion; // +0x174 companion
    union
    {
        unsigned m_TradeLaneFlags;              // +0x184 the ctor and the trade lane code clear the dword
        struct
        {
            unsigned char m_TradeLaneShipFlags;    // +0x184 TradeLaneShipFlag
            // +0x185 the one-shot effects already started: bit 0 splash (FUN_00514960), bit 1
            // enter (FUN_005145a0), bit 2 exit / disrupt (FUN_00514bf0 / FUN_00514f20)
            unsigned char m_TradeLaneOneshotFlags;
            // +0x186/+0x187 are never accessed on their own (only by the dword clears).
        };
    };
    // +0x188 -- a 0xdc-byte object built by FUN_00543530 (FUN_00503440(this, Arg)) or
    // FUN_00543630 (FUN_005038c0(this)), destroyed by FUN_00503a80 + free (FUN_005437d0 case 0,
    // FUN_00543530, FUN_00543630, the dtor). FUN_005437d0's tail clears its +0x70.
    JumpShipEffect* m_JumpEffect;
    // +0x18c -- flag byte: bit 0 / bit 1 set by slot 105 (FUN_00545ed0), both cleared by slot 92
    // (FUN_005447b0), bit 3 set by FUN_00543b40. The ctor clears bits 0..1 and then stores 0
    // (retail: 0 over the whole dword).
    unsigned char m_ShipFlags;
};
