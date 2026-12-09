// Declarations of the client game object base (CClientGameobj and CClientSimpleGameobj), its
// effect list, the explosion archetype references and the watch list. The derived classes are
// in Objects/EquippedObj.h, ClientSolarGameobj.h, ClientShipGameobj.h and Munition.h.
//
// The RTTI and constructor notes of each retail class follow below.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h" // CMeshHolder (Ship +0x108, FUN_00420d40)
#include "Common/Explosion.h"
#include "Common/Archetype.h"
#include "Space/Effects/EffectBase.h" // EffectCompanion / EffectListNode
#include "Common/Csys.h" // Transform (Ship +0x118)
#include "Common/Equip.h" // INotify
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h" // TString (Solar +0xe8)
#include "Common/Fonts/FontString.h" // FontString (GameObject +0x48)
#include "Common/ColorRGB.h"

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>

struct SpaceCommand;       // Space/Cameras/SpaceCamera.h
struct EffectArch;         // VisEffectArch.h
struct CParticleEffect;
struct JumpGateEffect;     // Effects/JumpEffect.h
struct JumpShipEffect;     // Effects/JumpEffect.h
struct TradeLaneRingRuntime; // Effects/TradeLaneRingRuntime.h
struct EquipFXListNode;    // Effects/ClientEquipFX.h
struct FuseBurnNode;       // Effects/ClientFuse.h
struct CStarSphere;         // StarSphere.h (Solar +0xe4)
struct CNebulaEffect;       // NebulaEffect.h (Gameobj +0x38)
struct CSpaceCamera;        // Cameras/SpaceCamera.h
struct ISoundSource;
struct CliDynamicAsteroid;  // Environment/CliAsteroid.h (DynamicAsteroid's owner at +0xa8)
namespace Archetype { struct ISound; }

// ===========================================================================
// RTTI and constructors (sizes from the operator_new calls, vtables from the ctor stores):
//   GameObject  : IObjInspectImpl  ctor FUN_005392d0(kind)  0xac  IObjRW 005de7ec
//                                  IObjAffect 005de76c, CBase 005de764 -> FUN_00539480
//   Simple      : GameObject       ctor FUN_00547440(kind)  0xac  IObjRW 005e00a4
//                                  IObjAffect 005e0024, CBase 005e0018 -> FUN_00547470
//   EquippedObj : Simple, INotify  ctor FUN_00532bc0(kind)  0xe4  IObjRW 005de23c
//                                  IObjAffect 005de1bc, CBase 005de1b0 -> FUN_00532d00,
//                                  INotify at +0xac 005de1a8 -> FUN_00534730
//   Ship        : EquippedObj      ctor FUN_00543380        0x190 IObjRW 005dfd6c
//                                  IObjAffect 005dfcec, CBase 005dfce0 -> FUN_00543500,
//                                  INotify 005dfcd8 -> FUN_00545670
//   Solar       : EquippedObj      ctor FUN_005475b0        0x208 IObjRW 005e0304
//                                  IObjAffect 005e0284, CBase 005e0278 -> FUN_00547650,
//                                  INotify 005e0270 -> FUN_005478f0
// EquippedObj is declared in EquippedObj.h, Ship in ClientShipGameobj.h, Solar in
// ClientSolarGameobj.h; Projectile / Munition / Beam / Mine / CounterMeasure / Guided and Loot
// in Munition.h; Debris in Debris.h, the asteroids in CliAsteroidMed.h /
// CliDynamicAsteroidGameobj.h.
//
// THE EXTENSION VTABLE IS DECLARED IN RETAIL SLOT ORDER. IObjInspect's 85 slots come first
// (IObjInspectImpl.h), so the first virtual below is slot 85 (+0x154) and every following one is
// the next retail slot; the byte offset and the base body sit next to each. Neither
// IObjInspectImpl's nor these classes' destructors add a primary slot -- they override CBase's
// (the +0x0c sub-object), where retail keeps them. Do not insert a virtual between two of these
// without a retail slot for it. Slot names are not recovered (the exe exports none of them):
// `create`, `find` and `update` borrow Server.dll GameObject's names for the slots of the same
// shape and meaning (SrvGameObject.h); every other slot is `SlotNNN` after its byte offset.
// ===========================================================================

enum class ClientGameobjKind : int
{
    NONE = 0,
    SHIP = 1,
    SOLAR = 2,
    BEAM = 3, // FUN_0052dde0
    GUIDED = 4, // FUN_0053d080
    MINE = 5, // FUN_0053ca40
    COUNTER_MEASURE = 6, // FUN_0053cd70
    LOOT = 7, // FUN_0053e470
    MED_ASTEROID = 8, // FUN_00524cb0 (CliAsteroidMed.h)
    DYNAMIC_ASTEROID = 9, // FUN_00526650 (CliDynamicAsteroidGameobj.h)
    DEBRIS = 10, // FUN_00530620 / FUN_005306e0
};

// CClientShipGameobj::m_JumpState, set by SetJumpState (FUN_005437d0). The update (FUN_00545050)
// moves 1 -> 5 as the jump effect's clock passes JumpOutTime, JumpOutTunnelTime,
// JumpInTunnelTime (with m_JumpInReady) and JumpInTime; 5 -> 0 once the clock passes 1.0.
enum JumpState : int
{
    JUMP_STATE_NONE = 0,
    JUMP_STATE_JUMP_OUT = 1,        // BeginJumpOut: the effect's StartJumpOut
    JUMP_STATE_JUMP_OUT_TUNNEL = 2,  // the effect enters the tunnel; other ships are removed
    JUMP_STATE_JUMP_IN_TUNNEL = 3,   // the destination system becomes the pending one
    JUMP_STATE_JUMP_IN = 4,         // BeginJumpIn: placed at the exit frame
    JUMP_STATE_ARRIVED = 5,        // the arrival caption
};

// GameObject+0x28 -- the gameobj's effect list: a VC6 std::list whose node is 0x18 bytes
// (next, prev, then the 0x10-byte effect companion {slot0, ISoundSource*, particle, light}).
// FUN_004fcea0 inserts, FUN_004fcef0 removes one, FUN_004fd0d0 clears, FUN_004fd040 sweeps
// (Effects/EffectCompanion.cpp).
//
// Two layers, as retail's EH tables show: GameobjEffectListStorage is the bare list (ctor
// inlined in FUN_005392d0, dtor FUN_0053aa40); GameobjEffectList is the member whose
// destructor is FUN_005393e0 -- FUN_004fd0d0(0) and then the storage's destructor. Retail
// unwinds a half-built GameObject through FUN_005393e0, so the list is a real sub-object.
struct GameobjEffectListStorage
{
    explicit GameobjEffectListStorage(unsigned char inAllocatorByte);
    ~GameobjEffectListStorage();
    GameobjEffectListStorage(GameobjEffectListStorage const&) = delete;
    GameobjEffectListStorage& operator=(GameobjEffectListStorage const&) = delete;

    // FUN_0053aab0: unlink Where, release its companion (FUN_00502d90's sequence), free the
    // node; returns the next node.
    EffectListNode* Erase(EffectListNode* where);

    // FUN_004fcea0 -- a new node at the end with a copy of Payload (FUN_004fd480), ++count.
    // Payload: [0] arch, [1] sound, [2] particle or beam, [3] light.
    void Insert(void const* payload);
    // FUN_004fcef0 -- the node holding Payload's effect, sound and light: its references
    // dropped, Payload stopped and cleared (FUN_00502d90); 1 when found. The node is not
    // unlinked.
    unsigned char Remove(EffectCompanion* payload);
    // FUN_004fd0d0 -- stop and release every node's companion (or, with a non-zero EffectType,
    // only the nodes whose slot 0 is non-null and whose effect arch has that EFT_* type), then
    // erase every node. Callers: GameObject's dtor, the list's own dtor FUN_005393e0 and slot
    // 108.
    void Clear(int effectType);
    // FUN_004fd230 -- every node whose engine instance is PartIndex or a descendant leaves the
    // list: with NewOwner, a still-alive one is moved to the end of NewOwner's list (FUN_004fd420
    // + FUN_004f7d80); the rest are stopped and released. Callers: EquippedObj notify 5/6/7/8,
    // FUN_00533d10.
    void DetachPart(long partIndex, CClientGameobj* newOwner);

private:
    unsigned char m_AllocatorByte; // +0x00  the ctor copies the kind's low byte here

protected:
    EffectListNode* m_Head;       // +0x04  sentinel node, operator_new(0x18), next/prev = self
    int m_Count;                   // +0x08

private:
    // FUN_004fd420 -- a new node before Where with a copy of Payload, ++count.
    EffectListNode* InsertBefore(EffectListNode* where, EffectCompanion const* payload);
};

// Retail size 0xc.
struct GameobjEffectList : public GameobjEffectListStorage
{
    explicit GameobjEffectList(unsigned char inAllocatorByte)
        : GameobjEffectListStorage(inAllocatorByte)
    {
    }
    // FUN_005393e0
    ~GameobjEffectList();

    // FUN_004fd040 (thiscall on GameObject+0x28) -- sweep the effect list: dead companions are
    // cleared and their nodes freed, live particles re-armed. Callers: the gameobj draw submit
    // (in this file) and the dynamic asteroid draw FUN_005261b0.
    void Sweep();
};

// GameObject+0x84 element: the destructor stops (vt+0x60, ISoundSource::Stop) and releases
// (vt+0x8) the interface at +4 of every 8-byte element.
// Retail size 0x8.
struct GameobjSound
{
    unsigned SourceID;    // +0x00  sound owner / source id (FUN_0053a4c0)
    ISoundSource* Source; // +0x04
};

struct CClientEquip;

// The 0x24-byte record FUN_0052fc20 builds for slot 101's first argument (the vectors negated
// for side A).
// Retail size 0x24.
struct ClientCollisionRecord
{
    Vector Point;            // +0x00  event +0x10
    Vector SurfaceNormal;    // +0x0c  event +0x1c
    Vector RelativeVelocity; // +0x18  event +0x28
};

class CClientGameobj : public IObjInspectImpl
{
public:
    // FUN_005392d0. Kind lands in m_ManagerKind and its low byte in the two allocator bytes
    // (+0x28, +0x80).
    explicit CClientGameobj(ClientGameobjKind kind);
    // FUN_005394b0 (this = the CBase sub-object); deleting wrapper FUN_00539480.
    ~CClientGameobj() override;

    // IObjInspect slot 8 (+0x20) LAB_00524e70 -- shared by every client gameobj vtable: the
    // object narrowed to a CSimple ((class & 3) == 3) gives its Id (+0xb0); no object or another
    // class gives 0. Common's IObjInspectImpl::get_id has no such test.
    unsigned int const GetID() const override;

    // ---- the extension vtable, retail slot order --------------------------------------
    // 85 +0x154 LAB_00524e20: bit 2 of Flags (set by destroy(1)).
    virtual bool IsExploding() const;
    // 86 +0x158 LAB_00524e30: bit 0 of Flags. FUN_005424e0 (the ObjDB reap) removes and deletes
    // every gameobj that answers true.
    virtual bool IsDead() const;
    // 87 +0x15c FUN_00539c10: bit 0 of Flags = the argument; then, when there is an object,
    // CObject::enable_collisions_r(false), whatever the argument was.
    virtual void MarkForRemoval(bool value);
    // 88 +0x160 LAB_00524e40: bit 1 of Flags.
    virtual bool Slot160() const;
    // 89 +0x164 LAB_00539c40: bit 1 of Flags = the argument.
    virtual void Slot164(bool value);
    // 90 +0x168 LAB_005396f0: CObject::Alloc(1) into Object, Arch->create_instance, engine
    // UpdateInstance, CBase::advise(true). Simple, EquippedObj and the projectile branch make it
    // pure again. No caller reads a result.
    virtual void Create(Archetype::CRootArchetype* arch);
    // 91 +0x16c pure in GameObject: attach to the CObject with this id (Ship FUN_005465d0,
    // Solar FUN_00547760: CObject::Find(Id, Class), advise(true), connect).
    virtual bool Find(unsigned const& id) = 0;
    // 92 +0x170 FUN_00539740: resolve the archetype's explosion into m_ExplosionArch (+ preload),
    // FDUMP a warning when the archetype names one that does not exist, then join the watch list
    // when get_type & 0x107ffdff and bWatchListed.
    virtual void PostCreateInit();
    // 93 +0x174 FUN_00539c60: Actions.update(Dt), then UpdateNebula(Dt).
    virtual void Update(float dt);
    // 94 +0x178 FUN_00539810: the object's physical radius about Center.
    virtual float GetPhysicalRadiusAndCenter(Vector& center);
    // 95 +0x17c FUN_00539820: the LOD pick; returns its first argument. A non-zero low word in
    // *CachedLod is copied straight to *OutLod, otherwise the pick runs.
    virtual unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD);
    // 96 +0x180 LAB_00401e90: empty (EquippedObj overrides).
    virtual void PreSubmitDraw();
    // 97 +0x184 FUN_00539b40: per-object lighting (FUN_005554d0). Defined in
    // SceneObjDraw.cpp.
    virtual void UpdateDrawLighting(CSpaceCamera* camera);
    // 98 +0x188 FUN_00539980: draw submit -- PreSubmitDraw, PickLOD, the LOD gate (a failed gate
    // writes the LOD to *OutLod and returns), the effect-list sweep, UpdateDrawLighting, the
    // player flags, get_index, the envmap arm, IRenderer2::Slot7(Camera, Inst, 1.0f, Flags,
    // Xform, Extra). A non-null Xform ors 0x120 into the flags; Extra is the IFLAppearance
    // Slot8 out-param when it was null. The draw drain calls this slot through the node
    // LAB_0051f7a0.
    virtual unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                              void* extra);
    // 99 +0x18c LAB_00524e50: *OutB = m_NebulaFogFactor; return m_CurrentNebula.
    virtual CNebulaEffect* GetNebula(float* outB);
    // 100 +0x190 LAB_00524e60: m_CurrentNebula = m_NebulaFogFactor = 0, m_NebulaUpdateTimer = 10.0f.
    virtual void ResetNebula();
    // 101 +0x194 FUN_00539c90: the collision pair -- Other->OnSurfaceCollisionHit(A, D, this, B),
    // then this->ReportCollisionToServer(A, B, Other, D).
    virtual void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d);
    // 102 +0x198 LAB_0053e4a0: empty. Simple FUN_005474a0 applies the root entry.
    virtual void ApplyDamageList(DamageList const& damage);
    // 103 +0x19c FUN_0053a820: DestroyType 0 -> MarkForRemoval(true); 1 -> Flags |= 4 and
    // Explode(nullptr); anything else FDUMPs "Invalid DestroyType!".
    virtual void Destroy(int destroyType);
    // 104 +0x1a0 FUN_00539cd0: surface-hit effect (PickDistanceRecord 0x00407450,
    // FUN_00539f90). Contact holds two Vectors: the hit point (+0x00) and the surface normal
    // (+0x0c); B and D are not read.
    virtual void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                         void const* d);
    // 105 +0x1a4 FUN_00539d80: munition-hit effect (0x00408a70, FUN_0053a230). The munition
    // gameobj is the THIRD argument (Munition's slot 101 pushes `this` last).
    virtual void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition);
    // 106 +0x1a8 LAB_0053f780: empty. The arguments are EquippedObj's (FUN_005356c0): a gun
    // hardpoint's sub-object id, the target object id and its sub-object.
    virtual void SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj);
    // 107 +0x1ac FUN_00539e70: multiplayer collision report through the server interface
    // DAT_0067ecd0 vt+0xdc.
    virtual void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d);
    // 108 +0x1b0 FUN_0053a880: explode at Pos (null = get_position()) through Action_Explode
    // (FUN_005361e0) + Actions.add, or MarkForRemoval(true) when there is no explosion.
    virtual void Explode(Vector const* pos);
    // 109 +0x1b4 FUN_0053a4c0: the hit sound. SourceId keys the per-source voice pool at +0x80;
    // SoundArch is an EffectArch's +0x18 (vt+0x30 tested first). Caller: FUN_00539f90.
    virtual void PlayHitSound(unsigned sourceID, Archetype::ISound* soundArch, Vector const* pos);
    // 110 +0x1b8 LAB_0053e4a0: empty.
    virtual void UpdateNebula(float dt);

    // ---- non-virtual members --------------------------------------------------------
    // FUN_0053a960: the cached attitude towards the player, refreshed through FUN_0045a490
    // every eighth call (m_AttitudeCountdown).
    int GetCachedAttitude();
    // FUN_0053a9c0 / FUN_0053a9d0: read / write +0xa4.
    unsigned char GetFieldA4() const { return m_FactionDiscovered; }
    void SetFieldA4(unsigned char value) { m_FactionDiscovered = value; }
    // FUN_0053a9e0: the address of the font string at +0x48.
    FontString* GetFontString48() { return &m_HUDLabel; }
    // FUN_0053a9f0: Flags bit 3, but only while +0x7c still equals the surface width
    // DAT_00610850; false otherwise.
    bool GetFlag3IfSurfaceWidthUnchanged() const;
    // FUN_0053aa10: Flags bit 3 = the argument; when it ends up set, +0x7c takes the current
    // surface width DAT_00610850.
    void SetFlag3(bool value);

    // FUN_00539f90: the surface-hit particle -- a new ParticleEffect for EffectArch->VisEffect
    // in one of the three m_HitEffects slots, attached at Pos / Normal in object space -- then
    // PlayHitSound(SourceId, EffectArch->SndEffect, Pos). Skipped entirely for the player's
    // ship while SURFACE_HIT_EFFECTS (option 0x38) is off. The fifth argument is never read:
    // slots 104/105 pass 0, the shield wrapper's hit slots pass the address of a zeroed local
    // effect companion, which therefore stays empty.
    void SpawnSurfaceHitEffect(unsigned sourceID, EffectArch* effectArch, Vector const* pos,
                               Vector const* normal, EffectCompanion* companionOut);
    // FUN_0053a230: the splash-hit one-shot -- EffectArch through FUN_00503070 at Pos with the
    // direction mirrored off Normal. Skipped for the player's ship while SPLASH_HIT_EFFECTS
    // (option 0x39) is off, and when the effect type fails the perf test FUN_004fd570.
    void SpawnSplashHitEffect(EffectArch* effectArch, Vector const* pos, Vector const* normal,
                              Vector const* velocity, EffectCompanion* companionOut);

    CObject* GetObject() const { return m_Object; }
    // The object as a CEqObj; null when there is no object or it is not an EqObj.
    CEqObj* GetEqObject() const;

    CClientGameobj* GetListNext() const { return m_ListNext; }
    void SetListNext(CClientGameobj* value) { m_ListNext = value; }
    CClientGameobj* GetListPrev() const { return m_ListPrev; }
    void SetListPrev(CClientGameobj* value) { m_ListPrev = value; }
    ClientGameobjKind GetManagerKind() const { return m_ManagerKind; }
    void SetExplosionArch(Archetype::Explosion* value) { m_ExplosionArch = value; }
    unsigned char GetFlags() const { return m_Flags; }
    unsigned char GetWatchListed() const { return m_WatchListed; }
    void SetWatchListed(unsigned char value) { m_WatchListed = value; }
    // Appends Action to the object's action list.
    void AddAction(IAction* action) { m_Actions.Add(action); }
    // Effect list operations: append a copy of the companion, drop the node holding it (1 when
    // found), clear the nodes of one effect type (0: all), sweep out dead companions.
    void InsertEffect(void const* payload) { m_EffectList.Insert(payload); }
    unsigned char RemoveEffect(EffectCompanion* payload) { return m_EffectList.Remove(payload); }
    void ClearEffects(int effectType) { m_EffectList.Clear(effectType); }
    void SweepEffects() { m_EffectList.Sweep(); }

    // FUN_005397f0 -- the object narrowed to a CSimple ((class & 3) == 3, else null, used with
    // no test), then CSimple::SetOwnerPlayer(PlayerId). Callers: the IClient system-switch-out
    // and land handlers.
    void SetOwnerPlayer(unsigned playerID);

    // IObjAffect -- GameObject's own table, .rdata:005de76c. Every entry is a retail error stub
    // with the same return pattern as Server.dll GameObject's; see GameObj.cpp. Simple
    // and Solar keep these entries, EquippedObj overrides six and Ship nineteen.
    int SetThrottle(float throttle) override;
    int SetAxisThrottle(Vector const& axisThrottle) override;
    int SetNudgeVec(Vector const& nudgeVec) override;
    int SetStrafeDir(StrafeDir dir) override;
    int SetFormationLeader(IObjRW* leader) override;
    int SetFormationOffset(Vector const& offset) override;
    int AddFormationFollower(IObjRW* follower) override;
    int RemoveFormationFollower(IObjRW* follower) override;
    int GetFormationFollowerCount() override;
    int SetFollowLeader(IObjRW* leader) override;
    int SetFollowOffset(Vector const& offset) override;
    int AddFollowFollower(IObjRW* follower) override;
    int RemoveFollowFollower(IObjRW* follower) override;
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;
    int JettisonCargo(unsigned short equipID, int count, int sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override;
    int ToggleCruise(bool engage, bool instant, int sourceClient) override;
    int ToggleThrusters(bool activate, int sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;
    int RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                int flag, CRequestCB* callback) override;
    int RequestCancel(int requestType, unsigned const* targetID, int arg3) override;
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     bool fastExit, float speed) override;
    int StopTradelane() override;
    int PlayShipVoice(int argA, int argB) override;
    int LaunchComplete(unsigned baseObjID) override;
    int JumpInComplete(unsigned systemID) override;

    // ---- data (IObjInspectImpl ends at +0x14) ---------------------------------------
protected:
    CClientGameobj* m_ListNext;          // +0x14  ObjDB bucket link (FUN_00542350 / 00542390)
    CClientGameobj* m_ListPrev;          // +0x18
    ClientGameobjKind m_ManagerKind;    // +0x1c  ObjDB bucket (1 ship, 2 solar, 3 beam, ...)
    ActionDB m_Actions;                  // +0x20  update(Dt) by slot 93, add by slot 108
    GameobjEffectList m_EffectList;     // +0x28
    float m_NebulaUpdateTimer;                  // +0x34  ctor 0; slot 100 sets 10.0f; Ship ctor rand()/32768
    CNebulaEffect* m_CurrentNebula;      // +0x38  the nebula at the position (FUN_005553b0)
    float m_NebulaFogFactor;             // +0x3c  its fog factor; both feed FUN_005554d0
    Archetype::Explosion* m_ExplosionArch; // +0x40 slot 92 resolves; the dtor releases
    unsigned char m_Flags;               // +0x44  bit0 slot 86/87, bit1 slot 88/89, bit2 slot 85
    FontString m_HUDLabel;            // +0x48  FUN_004144b0; FUN_0053a9e0 returns its address
    int m_HUDLabelSurfaceWidth;                    // +0x7c  surface width DAT_00610850 (FUN_0053aa10 / 0053a9f0)
    unsigned char m_SoundAllocatorByte;  // +0x80  the ctor copies the kind's low byte here
    GameobjSound* m_SoundsBegin;        // +0x84
    GameobjSound* m_SoundsEnd;          // +0x88
    GameobjSound* m_SoundsCap;          // +0x8c
    CParticleEffect* m_HitEffects[3];    // +0x90  FUN_00539f90 fills (DAT_00613e60 = 3)
    int m_CachedAttitude;                // +0x9c  FUN_0053a960
    int m_AttitudeCountdown;             // +0xa0  ctor -1
    unsigned char m_FactionDiscovered;          // +0xa4  FUN_0053a9c0 get / FUN_0053a9d0 set

    // +0xa8 -- Port layout: in retail sizeof(GameObject) is 0xa8 and +0xa8 is the first derived
    // field of Simple (bWatchListed), MedAsteroid (bInstantKill), DynamicAsteroid (Owner) and
    // Debris (DeathMethod). PostCreateInit (FUN_00539740) tests type & 0x107ffdff before reading
    // it, which excludes MedAsteroid (0x200), DynamicAsteroid (0x20000000) and Debris
    // (0x80000000), so `this` is a Simple there.
    union
    {
        // Simple and its derived classes: the object is on the client watch list. MedAsteroid
        // keeps its instant-kill flag in this byte; Debris stores the low byte of its death
        // method here (CClientDebrisGameobj::Init).
        unsigned char m_WatchListed;
        // DynamicAsteroid: the manager that owns the object (GetOwner / SetOwner).
        CliDynamicAsteroid* m_DynamicAsteroidOwner;
    };

public:
    // FUN_00533100 (on the EquippedObj) -- the equipment EquipId of the host's
    // CEqObj (narrowed by 0x103, CEquipManager::FindByID with no test of the object), then the
    // first wrapper on the +0xb8 list whose Equip is it; null when none is.
    CClientEquip* FindEquipFX(unsigned short equipID);

    // FUN_00533080 — destroy every wrapper in Host+0xb8 and free list nodes.
    void ClearEquipFX();

    // FUN_00533160 — find equip by id, dispatch on its EquipType (14 arms), insert the wrapper at
    // Host+0xb8.
    void CreateEquipFX(unsigned short equipID);

    // FUN_00533e10 — clear, a wrapper per equipment, the fuse threshold walks (through the host's
    // Ignite slot, FUN_00534240 / CClientEquippedObj::LightFuse) and the explosion arch.
    void RebuildEquipFX();

    // FUN_005484c0 (on the solar gameobj) -- a lane ring runs FUN_00516060, then, out
    // of single player, CSolar::activate.
    void TradeLaneSolarActivate(bool activate, unsigned shipID);

    // FUN_00539bc0 -- CObject::Alloc(Class) into Self->Object, Arch->create_instance,
    // DALib::g_Engine UpdateInstance(Object+4, 0, 0), CBase::advise(true). The caller opens the
    // object afterwards. Callers: GameObject create (LAB_005396f0 inlines it), the ship / solar
    // create tails, Beam FUN_0053f2f0, Debris FUN_005304b0.
    void CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch);

private:
    // DetachPart moves a live node into the new owner's list.
    friend struct GameobjEffectListStorage;

    struct LayoutCheck;
};

struct CClientGameobj::LayoutCheck
{
    static_assert(offsetof(CClientGameobj, m_ListNext) == 0x14, "Gameobj ListNext +0x14");
    static_assert(offsetof(CClientGameobj, m_ListPrev) == 0x18, "Gameobj ListPrev +0x18");
    static_assert(offsetof(CClientGameobj, m_ManagerKind) == 0x1c, "Gameobj ManagerKind +0x1c");
    static_assert(offsetof(CClientGameobj, m_Actions) == 0x20, "Gameobj ActionDB +0x20");
    static_assert(offsetof(CClientGameobj, m_EffectList) == 0x28, "Gameobj effect list +0x28");
    static_assert(offsetof(CClientGameobj, m_NebulaUpdateTimer) == 0x34, "Gameobj +0x34");
    static_assert(offsetof(CClientGameobj, m_CurrentNebula) == 0x38, "Gameobj +0x38");
    static_assert(offsetof(CClientGameobj, m_NebulaFogFactor) == 0x3c, "Gameobj +0x3c");
    static_assert(offsetof(CClientGameobj, m_ExplosionArch) == 0x40, "Gameobj explosion +0x40");
    static_assert(offsetof(CClientGameobj, m_Flags) == 0x44, "Gameobj flags +0x44");
    static_assert(offsetof(CClientGameobj, m_HUDLabel) == 0x48, "Gameobj font string +0x48");
    static_assert(offsetof(CClientGameobj, m_HUDLabelSurfaceWidth) == 0x7c, "Gameobj +0x7c");
    static_assert(offsetof(CClientGameobj, m_SoundsBegin) == 0x84, "Gameobj sounds +0x84");
    static_assert(offsetof(CClientGameobj, m_HitEffects) == 0x90, "Gameobj hit effects +0x90");
    static_assert(offsetof(CClientGameobj, m_CachedAttitude) == 0x9c, "Gameobj attitude +0x9c");
    static_assert(offsetof(CClientGameobj, m_AttitudeCountdown) == 0xa0, "Gameobj countdown +0xa0");
    static_assert(offsetof(CClientGameobj, m_FactionDiscovered) == 0xa4, "Gameobj +0xa4");
    static_assert(offsetof(CClientGameobj, m_WatchListed) == 0xa8, "Gameobj +0xa8");
    static_assert(offsetof(CClientGameobj, m_DynamicAsteroidOwner) == 0xa8, "Gameobj +0xa8 owner");
};
static_assert(sizeof(CClientGameobj) == 0xac, "CSrvGameObject sizeof 0xac");

// Simple : GameObject -- FUN_00547440. Adds no data; its ctor zeroes bWatchListed.
// Retail size 0xac.
class CClientSimpleGameobj : public CClientGameobj
{
public:
    explicit CClientSimpleGameobj(ClientGameobjKind kind);
    // FUN_00547470 is the deleting wrapper; the body is GameObject's (thunk to FUN_005394b0).
    ~CClientSimpleGameobj() override;

    // 90 +0x168: pure again in Simple.
    void Create(Archetype::CRootArchetype* arch) override = 0;
    // 102 +0x198 FUN_005474a0: multiplayer only -- the root entry's hit points go to
    // CSimple::set_hit_pts.
    void ApplyDamageList(DamageList const& damage) override;
    // 103 +0x19c FUN_00547500: CSimple::set_hit_pts(0), then GameObject's slot 103.
    void Destroy(int destroyType) override;

    // 111 +0x1bc LAB_00547530: the CSimple's m_TypeBits (+0xe0).
    virtual unsigned GetTypeBits() const;

    // FUN_00547550: bWatchListed = (bWatch == 1), then join or leave the watch list.
    // The first argument is not read.
    void SetWatchListed(int unused, int watch);
};

// FUN_00549e30 -- before the docking camera takes the view, close the HUD's rear view
// (command 0x39 when HUD_Status retail +0x5ba == 1) and turret view (command 0xbf when +0x5b9 == 1).
// Callers: the ship's land and launch paths.
void CloseRearAndTurretViewsForDocking();

// FUN_00536100 -- take a reference on everything an explosion archetype will spawn: each
// effect's EffectArch (FUN_0040e960) and each innards debris simple (Root vt+0x0c, load).
// Eleven retail callers (the Gameobj/equipment explosion preloads). Null is a no-op.
void ExplosionArchAddRef(Archetype::Explosion const* expl);
// FUN_00536170 -- the matching release: EffectArch FUN_0040e990 and Root::Release.
void ExplosionArchRelease(Archetype::Explosion const* expl);

// The Gameobj watch list: retail std::list<BaseWatcher> DAT_0066d33c (head) / DAT_0066d340
// (count), built by the static initialiser LAB_0045a7e0 and torn down by LAB_0045a820.
// A Gameobj goes in when its +0xa8 flag is set (FUN_00547550, FUN_00539740); the HUD walks
// the list and drops dead entries through FUN_0045a990(0).
//
// FUN_0045a890 -- append a watcher on Obj unless one already watches it.
void GameobjWatchListAdd(IObjRW* obj);
// FUN_0045a990 -- erase the first entry watching Obj (a null Obj matches an entry
// whose object has gone), if any.
void GameobjWatchListRemove(IObjRW* obj);
// Read access for the HUD walk: the list itself, in insertion order.
std::list<BaseWatcher> const& GameobjWatchList();
