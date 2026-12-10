// Declarations of the client game object base (CClientGameobj and CClientSimpleGameobj), its
// effect list, the explosion archetype references and the watch list. The derived classes are
// in Objects/EquippedObj.h, ClientSolarGameobj.h, ClientShipGameobj.h and Munition.h.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/Explosion.h"
#include "Common/Archetype.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Csys.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"
#include "Common/Fonts/FontString.h"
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
struct CStarSphere;         // StarSphere.h
struct CNebulaEffect;       // NebulaEffect.h
struct CSpaceCamera;        // Cameras/SpaceCamera.h
struct ISoundSource;
struct CliDynamicAsteroid;  // Environment/CliAsteroid.h
namespace Archetype { struct ISound; }

// The asteroid game objects are in CliAsteroidMed.h and CliDynamicAsteroidGameobj.h, the debris
// in Debris.h.

enum class ClientGameobjKind : int
{
    NONE = 0,
    SHIP = 1,
    SOLAR = 2,
    BEAM = 3,
    GUIDED = 4,
    MINE = 5,
    COUNTER_MEASURE = 6,
    LOOT = 7,
    MED_ASTEROID = 8, // CliAsteroidMed.h
    DYNAMIC_ASTEROID = 9, // CliDynamicAsteroidGameobj.h
    DEBRIS = 10,
};

// CClientShipGameobj::m_JumpState, set by SetJumpState. The ship's Update moves it from
// JUMP_STATE_JUMP_OUT to JUMP_STATE_ARRIVED as the jump effect's clock passes JumpOutTime,
// JumpOutTunnelTime, JumpInTunnelTime (with m_JumpInReady) and JumpInTime, and from
// JUMP_STATE_ARRIVED to JUMP_STATE_NONE once the clock passes 1.0.
enum JumpState : int
{
    JUMP_STATE_NONE = 0,
    JUMP_STATE_JUMP_OUT = 1,        // BeginJumpOut: the effect's StartJumpOut
    JUMP_STATE_JUMP_OUT_TUNNEL = 2,  // the effect enters the tunnel; other ships are removed
    JUMP_STATE_JUMP_IN_TUNNEL = 3,   // the destination system becomes the pending one
    JUMP_STATE_JUMP_IN = 4,         // BeginJumpIn: placed at the exit frame
    JUMP_STATE_ARRIVED = 5,        // the arrival caption
};

// The game object's effect list: a list of effect companions {arch, sound, particle or beam,
// light}. The bodies are in Effects/EffectCompanion.cpp.
//
// Two layers: GameobjEffectListStorage is the bare list; GameobjEffectList is the member whose
// destructor clears the list and then runs the storage's destructor. A half-built
// CClientGameobj unwinds through that destructor, so the list is a real sub-object.
struct GameobjEffectListStorage
{
    explicit GameobjEffectListStorage(unsigned char inAllocatorByte);
    ~GameobjEffectListStorage();
    GameobjEffectListStorage(GameobjEffectListStorage const&) = delete;
    GameobjEffectListStorage& operator=(GameobjEffectListStorage const&) = delete;

    // Unlink where, release its companion, free the node; returns the next node.
    EffectListNode* Erase(EffectListNode* where);

    // A new node at the end with a copy of payload, ++count.
    // payload: [0] arch, [1] sound, [2] particle or beam, [3] light.
    void Insert(void const* payload);
    // The node holding payload's effect, sound and light: its references dropped, payload
    // stopped and cleared; 1 when found. The node is not unlinked.
    unsigned char Remove(EffectCompanion* payload);
    // Stop and release every node's companion (or, with a non-zero effectType, only the nodes
    // whose arch is non-null and has that EFT_* type), then erase every node. Callers: the
    // CClientGameobj destructor, the GameobjEffectList destructor and CClientGameobj::Explode.
    void Clear(int effectType);
    // Every node whose engine instance is partIndex or a descendant leaves the list: with
    // newOwner, a still-alive one is moved to the end of newOwner's list; the rest are stopped
    // and released. Callers: the part events of CClientEquippedObj::Notify and
    // CClientEquippedObj::SpawnPartDebris.
    void DetachPart(long partIndex, CClientGameobj* newOwner);

private:
    unsigned char m_AllocatorByte; // the constructor copies the kind's low byte here

protected:
    EffectListNode* m_Head;       // sentinel node; next and prev point at itself
    int m_Count;

private:
    // A new node before where with a copy of payload, ++count.
    EffectListNode* InsertBefore(EffectListNode* where, EffectCompanion const* payload);
};

struct GameobjEffectList : public GameobjEffectListStorage
{
    explicit GameobjEffectList(unsigned char inAllocatorByte)
        : GameobjEffectListStorage(inAllocatorByte)
    {
    }
    ~GameobjEffectList();

    // Sweep the effect list: dead companions are cleared and their nodes freed, live particles
    // re-armed. Callers: CClientGameobj::SubmitDraw and the dynamic asteroid draw.
    void Sweep();
};

// One entry of CClientGameobj's hit-sound voice pool: the destructor stops and releases the
// Source of every entry.
struct GameobjSound
{
    unsigned SourceID;    // the id PlayHitSound keys the voice by
    ISoundSource* Source;
};

struct CClientEquip;

// The record ClientObjDB_ProcessCollisions builds for OnCollision's first argument (the vectors
// negated for side A).
struct ClientCollisionRecord
{
    Vector Point;
    Vector SurfaceNormal;
    Vector RelativeVelocity;
};

class CClientGameobj : public IObjInspectImpl
{
public:
    // kind goes into m_ManagerKind and its low byte into the two allocator bytes (the effect
    // list's and m_SoundAllocatorByte).
    explicit CClientGameobj(ClientGameobjKind kind);
    ~CClientGameobj() override;

    // Shared by every client game object: the object narrowed to a CSimple ((class & 3) == 3)
    // gives its id; no object or another class gives 0. Common's IObjInspectImpl::GetID has no
    // such test.
    unsigned int const GetID() const override;

    // Bit 2 of m_Flags (set by Destroy(DESTROY_FUSE)).
    virtual bool IsExploding() const;
    // Bit 0 of m_Flags. ClientObjDB_Reap removes and deletes every game object that answers
    // true.
    virtual bool IsDead() const;
    // Bit 0 of m_Flags = value; then, when there is an object,
    // CObject::EnableCollisionsR(false), whatever value was.
    virtual void MarkForRemoval(bool value);
    // Bit 1 of m_Flags.
    virtual bool Slot160() const;
    // Bit 1 of m_Flags = value.
    virtual void Slot164(bool value);
    // CreateOfClass(CLASS_OBJECT, arch). CClientSimpleGameobj, CClientEquippedObj and the
    // projectile classes make it pure again. No caller reads a result.
    virtual void Create(Archetype::CRootArchetype* arch);
    // Pure here: attach to the CObject with this id (the ship and solar classes:
    // CObject::Find(id, class), Advise(true), Connect).
    virtual bool Find(unsigned const& id) = 0;
    // Resolve the archetype's explosion into m_ExplosionArch (and take references on what it
    // spawns), FDUMP a warning when the archetype names one that does not exist, then join the
    // watch list when the object type has a bit of OBJ_LOOT, OBJ_SHIP_MASK or
    // OBJ_SOLAR_NO_WAYPOINT_MASK and m_WatchListed is set.
    virtual void PostCreateInit();
    // m_Actions.Update(dt), then UpdateNebula(dt).
    virtual void Update(float dt);
    // The object's physical radius about center.
    virtual float GetPhysicalRadiusAndCenter(Vector& center);
    // The LOD pick; returns outLOD. A non-zero low word in *cachedLOD is copied straight to
    // *outLOD, otherwise the pick runs.
    virtual unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD);
    // Empty (CClientEquippedObj overrides).
    virtual void PreSubmitDraw();
    // Per-object lighting. Defined in SceneObjDraw.cpp.
    virtual void UpdateDrawLighting(CSpaceCamera* camera);
    // Draw submit: PreSubmitDraw, PickLOD, the LOD gate (a failed gate writes the LOD to
    // *outLOD and returns), the effect-list sweep, UpdateDrawLighting, the player flags,
    // GetIndex, the envmap arm, then the renderer's RenderInstance(camera, instance, 1.0f,
    // flags, xform, extra). A non-null xform ors 0x120 into the flags; extra is the appearance
    // override material's out-param when it was null. The scene draw pass calls it.
    virtual unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                              void* extra);
    // *outB = m_NebulaFogFactor; returns m_CurrentNebula.
    virtual CNebulaEffect* GetNebula(float* outB);
    // m_CurrentNebula = m_NebulaFogFactor = 0, m_NebulaUpdateTimer = 10.0f.
    virtual void ResetNebula();
    // The collision pair: other->OnSurfaceCollisionHit(a, d, this, b), then
    // this->ReportCollisionToServer(a, b, other, d).
    virtual void OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d);
    // Empty. CClientSimpleGameobj applies the root entry.
    virtual void ApplyDamageList(DamageList const& damage);
    // DESTROY_VANISH -> MarkForRemoval(true); DESTROY_FUSE -> m_Flags |= 4 and
    // Explode(nullptr); anything else FDUMPs "Invalid DestroyType!".
    virtual void Destroy(int destroyType);
    // Surface-hit effect (the archetype's distance record for the collision damage, then
    // SpawnSurfaceHitEffect). contact holds the hit point and the surface normal; b and d are
    // not read.
    virtual void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                         void const* d);
    // Munition-hit effect (the distance record for the munition's hull damage, then a random
    // live effect of the munition through SpawnSplashHitEffect). The munition game object is the
    // third argument (the munition's OnCollision passes `this` last).
    virtual void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition);
    // Empty. The arguments are CClientEquippedObj's: a gun hardpoint's sub-object id, the
    // target object id and its sub-object.
    virtual void SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj);
    // Multiplayer collision report through IServer::SPObjCollision.
    virtual void ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d);
    // Explode at pos (null = GetPosition()) through CAction_Explode and m_Actions.Add, or
    // MarkForRemoval(true) when there is no explosion.
    virtual void Explode(Vector const* pos);
    // The hit sound. sourceID keys the per-source voice pool (m_SoundsBegin); soundArch is an
    // EffectArch's SndEffect (its linked archetype tested first). Caller: SpawnSurfaceHitEffect.
    virtual void PlayHitSound(unsigned sourceID, Archetype::ISound* soundArch, Vector const* pos);
    // Empty.
    virtual void UpdateNebula(float dt);

    // ---- non-virtual members --------------------------------------------------------
    // The cached attitude towards the player, refreshed through GetAttitudeClass every eighth
    // call (m_AttitudeCountdown).
    int GetCachedAttitude();
    // Read / write m_FactionDiscovered.
    unsigned char GetFieldA4() const { return m_FactionDiscovered; }
    void SetFieldA4(unsigned char value) { m_FactionDiscovered = value; }
    // The address of m_HUDLabel.
    FontString* GetFontString48() { return &m_HUDLabel; }
    // Bit 3 of m_Flags, but only while m_HUDLabelSurfaceWidth still equals the render surface
    // width; false otherwise.
    bool GetFlag3IfSurfaceWidthUnchanged() const;
    // Bit 3 of m_Flags = value; when it ends up set, m_HUDLabelSurfaceWidth takes the current
    // render surface width.
    void SetFlag3(bool value);

    // The surface-hit particle -- a new CParticleEffect for effectArch->VisEffect in one of the
    // three m_HitEffects slots, attached at pos / normal in object space -- then
    // PlayHitSound(sourceID, effectArch->SndEffect, pos). Skipped entirely for the player's
    // ship while GAME_OPT_SURFACE_HIT_EFFECTS is off. companionOut is never read:
    // OnSurfaceCollisionHit and OnMunitionHit pass 0, the shield wrapper's hit functions pass
    // the address of a zeroed local effect companion, which therefore stays empty.
    void SpawnSurfaceHitEffect(unsigned sourceID, EffectArch* effectArch, Vector const* pos,
                               Vector const* normal, EffectCompanion* companionOut);
    // The splash-hit one-shot: effectArch through CliCreateEffectOneShot at pos with the
    // direction mirrored off normal. Skipped for the player's ship while
    // GAME_OPT_SPLASH_HIT_EFFECTS is off, and when the effect type fails EffectTypeWithinPerf.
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

    // The object narrowed to a CSimple ((class & 3) == 3, else null, used with
    // no test), then CSimple::SetOwnerPlayer(playerID). Callers: the IClient system-switch-out
    // and land handlers.
    void SetOwnerPlayer(unsigned playerID);

    // IObjAffect: CClientGameobj's own entries. Every one is an error stub with the same return
    // values as CSrvGameObject's; see GameObj.cpp. CClientSimpleGameobj and CClientSolarGameobj
    // keep these entries, CClientEquippedObj overrides six and CClientShipGameobj nineteen.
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
    CClientGameobj* m_ListNext;          // +0x14  ObjDB bucket link
    CClientGameobj* m_ListPrev;          // +0x18
    ClientGameobjKind m_ManagerKind;    // +0x1c  ObjDB bucket
    ActionDB m_Actions;                  // +0x20  Update runs it, Explode adds to it
    GameobjEffectList m_EffectList;     // +0x28
    // +0x34  constructor 0; ResetNebula sets 10.0f; the ship constructor rand()/32768
    float m_NebulaUpdateTimer;
    CNebulaEffect* m_CurrentNebula;      // +0x38  the nebula at the position
    float m_NebulaFogFactor;             // +0x3c  its fog factor; both feed the object lighting
    // +0x40  PostCreateInit resolves it; the destructor releases it
    Archetype::Explosion* m_ExplosionArch;
    // +0x44  bit 0 IsDead / MarkForRemoval, bit 1 Slot160 / Slot164, bit 2 IsExploding,
    // bit 3 SetFlag3
    unsigned char m_Flags;
    FontString m_HUDLabel;            // +0x48  GetFontString48 returns its address
    int m_HUDLabelSurfaceWidth;                    // +0x7c  the surface width SetFlag3 stored
    unsigned char m_SoundAllocatorByte;  // +0x80  the constructor copies the kind's low byte here
    GameobjSound* m_SoundsBegin;        // +0x84
    GameobjSound* m_SoundsEnd;          // +0x88
    GameobjSound* m_SoundsCap;          // +0x8c
    CParticleEffect* m_HitEffects[3];    // +0x90  SpawnSurfaceHitEffect fills them
    int m_CachedAttitude;                // +0x9c  GetCachedAttitude
    int m_AttitudeCountdown;             // +0xa0  constructor -1
    unsigned char m_FactionDiscovered;          // +0xa4  GetFieldA4 / SetFieldA4

    // +0xa8 -- in the original the base class ends here and this is the first field of each
    // derived class: CClientSimpleGameobj's watch-list flag, the medium asteroid's instant-kill
    // flag, the dynamic asteroid's owner and the debris death method. PostCreateInit tests the
    // object type before reading it, which excludes the asteroids and the debris, so `this` is
    // a CClientSimpleGameobj there.
    union
    {
        // CClientSimpleGameobj and its derived classes: the object is on the client watch
        // list. The medium asteroid keeps its instant-kill flag in this byte; the debris stores the low byte of its death
        // method here (CClientDebrisGameobj::Init).
        unsigned char m_WatchListed;
        // DynamicAsteroid: the manager that owns the object (GetOwner / SetOwner).
        CliDynamicAsteroid* m_DynamicAsteroidOwner;
    };

public:
    // Called on a CClientEquippedObj: the equipment equipID of the host's CEqObj (narrowed by
    // 0x103, EquipManager::FindByID with no test of the object), then the first wrapper on the
    // host's EquipFX list whose Equip is it; null when none is.
    CClientEquip* FindEquipFX(unsigned short equipID);

    // Destroy every wrapper in the host's EquipFX list and free the list nodes.
    void ClearEquipFX();

    // Find equip by id, dispatch on its EquipType (14 arms), insert the wrapper into the
    // host's EquipFX list.
    void CreateEquipFX(unsigned short equipID);

    // Clear, a wrapper per equipment, the fuse threshold walks (through the host's
    // CClientEquippedObj::LightFuse) and the explosion arch.
    void RebuildEquipFX();

    // Called on the solar game object: a lane ring runs its activation, then, out of single
    // player, CSolar::activate.
    void TradeLaneSolarActivate(bool activate, unsigned shipID);

    // CObject::Alloc(objectClass) into m_Object, arch->CreateInstance, DALib::g_Engine
    // UpdateInstance(the instance, 0, 0), CBase::Advise(true). The caller opens the object
    // afterwards. Callers: Create, the ship and solar create tails, the beam and the debris
    // create.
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

// The game object of a CSimple. Adds no data; its constructor zeroes m_WatchListed.
class CClientSimpleGameobj : public CClientGameobj
{
public:
    explicit CClientSimpleGameobj(ClientGameobjKind kind);
    ~CClientSimpleGameobj() override;

    // Pure again here.
    void Create(Archetype::CRootArchetype* arch) override = 0;
    // Multiplayer only: the root entry's hit points go to CSimple::SetHitPts.
    void ApplyDamageList(DamageList const& damage) override;
    // CSimple::SetHitPts(0), then CClientGameobj::Destroy.
    void Destroy(int destroyType) override;

    // The CSimple's m_TypeBits.
    virtual unsigned GetTypeBits() const;

    // m_WatchListed = (watch == 1), then join or leave the watch list.
    // The first argument is not read.
    void SetWatchListed(int unused, int watch);
};

// Before the docking camera takes the view, close the HUD's rear view (command 0x39 when it is
// open) and turret view (command 0xbf when it is open). Callers: the ship's land and launch
// paths.
void CloseRearAndTurretViewsForDocking();

// Take a reference on everything an explosion archetype will spawn: each effect's EffectArch
// and each innards debris simple (load). Null is a no-op.
void ExplosionArchAddRef(Archetype::Explosion const* expl);
// The matching release: EffectArch::Release and Root::Release.
void ExplosionArchRelease(Archetype::Explosion const* expl);

// The game object watch list, a std::list<BaseWatcher> built and torn down with the program's
// statics. A game object goes in when m_WatchListed is set (SetWatchListed, PostCreateInit);
// the HUD walks the list and drops dead entries through GameobjWatchListRemove(nullptr).
//
// Append a watcher on obj unless one already watches it.
void GameobjWatchListAdd(IObjRW* obj);
// Erase the first entry watching obj (a null obj matches an entry whose object has gone), if
// any.
void GameobjWatchListRemove(IObjRW* obj);
// Read access for the HUD walk: the list itself, in insertion order.
std::list<BaseWatcher> const& GameobjWatchList();
