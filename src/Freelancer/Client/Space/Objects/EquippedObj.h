// Declarations of the equipped game object (CClientEquippedObj: the equipment-effect and fuse
// lists, the gun sub-targets, the fire and equipment messages) and the list types it embeds.
// The base classes are in GameObj.h.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#pragma once

#include "GameObj.h" // CClientSimpleGameobj, ClientCollisionRecord
#include "Common/CmnMisc.h"       // SUBOBJ_ID_NONE
#include "Common/Equip.h"         // INotify

#include <map>

struct SetTargetInfo;  // Server/IServerTypes.h

// EquippedObj+0xb4 -- the list of equipment-effect wrappers (VC6 std::list<ClientEquip*>, node
// 0xc {next, prev, wrapper}). Ctor inlined in FUN_00532bc0; dtor is the shared list destructor
// FUN_004a2d30 (EH unwind action of the EquippedObj ctor and dtor; FUN_00532d40 inlines it).
// It does not delete the wrappers (the owner's destructor deletes them first, FUN_00533080).
struct EquipFXList
{
    explicit EquipFXList(unsigned char inAllocatorByte);
    ~EquipFXList();
    EquipFXList(EquipFXList const&) = delete;
    EquipFXList& operator=(EquipFXList const&) = delete;

    unsigned char allocatorByte; // +0x00  the kind's low byte
    EquipFXListNode* head;      // +0x04  sentinel, operator_new(0xc), next = prev = itself
    int count;                   // +0x08
};
static_assert(sizeof(EquipFXList) == 0x0c, "EquippedObj equip-FX list 0xc");

// EquippedObj+0xc0 -- the list of burning fuses (VC6 std::list<ClientFuse>, node 0x40 =
// FuseBurnNode {next, prev, ClientFuse}). Ctor inlined in FUN_00532bc0; dtor FUN_005359c0
// (EH unwind action of the EquippedObj ctor and dtor; FUN_00532d40 inlines it).
struct EquippedFuseList
{
    explicit EquippedFuseList(unsigned char inAllocatorByte);
    ~EquippedFuseList();
    EquippedFuseList(EquippedFuseList const&) = delete;
    EquippedFuseList& operator=(EquippedFuseList const&) = delete;

    unsigned char allocatorByte; // +0x00  the kind's low byte
    FuseBurnNode* head;         // +0x04  sentinel, operator_new(0x40), only the links written
    int count;                   // +0x08
};
static_assert(sizeof(EquippedFuseList) == 0x0c, "EquippedObj fuse list 0xc");

// EquippedObj+0xcc map value (retail node +0x10 / +0x14): the target object id and its
// sub-object. A new entry is {0, SUBOBJ_ID_NONE}.
struct EquipSubTarget
{
    EquipSubTarget() : targetID(0), targetSubObj(SUBOBJ_ID_NONE) {}

    unsigned targetID;            // +0x00 (node +0x10)
    unsigned short targetSubObj;  // +0x04 (node +0x14)
};

// EquippedObj : Simple, INotify -- FUN_00532bc0. INotify's vptr lands at +0xac (right after
// Simple), as in retail.
class CClientEquippedObj : public CClientSimpleGameobj, public INotify
{
public:
    explicit CClientEquippedObj(ClientGameobjKind kind);
    // FUN_00532d40; deleting wrapper FUN_00532d00.
    ~CClientEquippedObj() override;

    // INotify -- FUN_00534730.
    void Notify(Event code, void* param) override;

    // IObjInspect slot 14 (+0x38) LAB_00534860 (shared by EquippedObj, Ship and Solar): a tail
    // call to IsDeathFuseBurning (slot 114).
    bool IsDying() const override;
    // IObjInspect slot 72 (+0x120) LAB_00535650 (same three vtables): Common's scan_cargo,
    // then -- for the player's ship -- IServer::SPScanCargo(this id, the scanned object's id,
    // the player's connection).
    int ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const override;

    // 90 +0x168: pure.
    void Create(Archetype::CRootArchetype* arch) override = 0;
    // 92 +0x170 FUN_00533e10.
    void PostCreateInit() override;
    // 93 +0x174 FUN_00534010.
    void Update(float dt) override;
    // 95 +0x17c FUN_00533710.
    unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD) override;
    // 96 +0x180 LAB_0051b480.
    void PreSubmitDraw() override;
    // 98 +0x188 FUN_00533780.
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    // 102 +0x198 FUN_005339e0.
    void ApplyDamageList(DamageList const& damage) override;
    // 104 +0x1a0 FUN_005340b0.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // 105 +0x1a4 FUN_00534190.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 106 +0x1a8 FUN_005356c0: m_SubTargets[SubObj] = {TargetId, TargetSubObj}.
    void SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj) override;

    // FUN_005357f0: re-aim the gun at SubObj on the target m_SubTargets holds for it (inserting
    // the {0, SUBOBJ_ID_NONE} default when there is none), through IObjAffect slot 17 when the
    // gun's -- or, for SUBOBJ_ID_NONE, this object's -- target differs. Caller: the multiplayer
    // arm of slot_34.
    void ApplySubTarget(unsigned short subObj);
    // 108 +0x1b0 FUN_00533be0.
    void Explode(Vector const* pos) override;

    // 112 +0x1c0 FUN_00534240: ignite the fuse FuseId on this object -- the first burning fuse
    // of that name on the +0xc4 list gets Fuse::IgniteAt(SourceId, SubObjId, AtT); otherwise a
    // copy of the ClientFuseDB prototype is appended, bound to this object, randomised, given
    // Lifetime unless it is -1, and ignited. False only when the fuse is not in the database
    // (FDUMP). Callers: the equip-FX rebuild FUN_00533e10, BURNFUSE FUN_0053e090, the ship
    // override FUN_00545a90. Defined in ClientEquipFX.cpp.
    virtual bool LightFuse(unsigned sourceID, IDString const* fuseID, unsigned short subObjID,
                         float atT, float lifetime);
    // 113 +0x1c4 FUN_005343d0: the first fuse named FuseId on the +0xc4 list gets
    // Fuse::UnBurn(SubObjId, AtT); true when one did.
    virtual bool UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT);
    // 114 +0x1c8 FUN_00534420: true when a death fuse (Fuse +0xc) on the +0xc4 list is not yet
    // spent (Fuse::IsSpent).
    virtual bool IsDeathFuseBurning();
    // 115 +0x1cc FUN_00534460: the equipment message -- 0x18 fire, 0x19 activate.
    virtual unsigned char HandleEquipMsg(SpaceCommand const* command);

    // FUN_00533d10: a part that came off becomes a Debris gameobj (its [Debris] record by
    // DebrisType, the default with a warning when there is none), the part's effects move to it
    // (FUN_004fd230), and a named Explosion (null = none) starts on it at this Gameobj's
    // position. Callers: notify 5 and 7.
    void SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                         IDString const* explosion);

    // IObjAffect overrides (.rdata:005de1bc): slots 13, 15, 16, 17, 19, 22.
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;                                     // 00534870
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;                                     // 00535010
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override; // 00534e60
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;                                     // 005351d0
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override; // 00535330
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override; // 00535470

    // ---- data -------------------------------------------------------------------------
    // (+0xac is INotify's vptr.)
    unsigned char m_EquipFlags;          // +0xb0  the ctor clears bit 0 only
    // Equipment-effect wrappers (ClientEquipFX.cpp owns them).
    EquipFXList m_EquipFX;              // +0xb4 (allocator byte), +0xb8 head, +0xbc count
    // Burning fuses (FuseBurnNode, ClientFuse.h).
    EquippedFuseList m_Fuses;           // +0xc0 (allocator byte), +0xc4 head, +0xc8 count
    // +0xcc .. +0xdf: retail's VC6 std::map<unsigned short, EquipSubTarget> (nodes 0x1c, key
    // at +0x0c, value at +0x10) -- the target each gun hardpoint was last told to track,
    // written by slot 106 and applied by FUN_005357f0. The port keeps a std::map of its own in
    // the same 0x14 bytes (no retail ABI).
    std::map<unsigned short, EquipSubTarget> m_SubTargets; // +0xcc
    unsigned char m_PadSubTargets[0x14 - sizeof(std::map<unsigned short, EquipSubTarget>)];
    unsigned char m_CloakOverrideActive;          // +0xe0

    // FUN_00544e70 — preprocess: op 0x1a/0x1b → 0x19 + next launcher hardpoint (subop 3).
    void ShipPreprocessEquipUpdate(SpaceCommand* command);

    // FUN_00544880 — lead-aim → Host+4 vt+0x34 (FireWeapons).
    void ShipLeadAimFire();

    // FUN_00544d70 — CShip equip-update: gate + copy + preprocess + CClientEquippedObj::HandleEquipMsg.
    // 0x1c → FindByID + Host+4 vt+0x48 (LAB_005468e0) + FUN_005351d0 walk; 0xbb → LeadAimFire.
    unsigned char ShipHandleEquipUpdate(SpaceCommand const* command);

protected:
    // The set-target helpers SetGunTarget and CClientShipGameobj::SetTarget share: Host's object
    // as a CEqObj (null for none), Host's IObjInspect get_id, Target's id (0 for none), and
    // IServer::SetTarget (DAT_0067ecd0 vt+0x10) for the player's connection.
    static CEqObj* ResolveEqObjFromHost(CClientEquippedObj* host);
    static unsigned HostObjectID(CClientEquippedObj* host);
    static unsigned TargetObjectID(IObjRW* target);
    static void InvokeServerSetTarget(SetTargetInfo const& info);
};
static_assert(offsetof(CClientEquippedObj, m_EquipFlags) == 0xb0, "EquippedObj +0xb0");
static_assert(offsetof(CClientEquippedObj, m_EquipFX) == 0xb4, "EquippedObj equip-FX list +0xb4");
static_assert(offsetof(CClientEquippedObj, m_Fuses) == 0xc0, "EquippedObj fuse list +0xc0");
static_assert(offsetof(CClientEquippedObj, m_SubTargets) == 0xcc, "EquippedObj sub-target map +0xcc");
static_assert(offsetof(CClientEquippedObj, m_CloakOverrideActive) == 0xe0, "EquippedObj +0xe0");
static_assert(sizeof(CClientEquippedObj) == 0xe4, "EquippedObj sizeof 0xe4");
