// Declarations of the equipped game object (CClientEquippedObj: the equipment-effect and fuse
// lists, the gun sub-targets, the fire and equipment messages) and the list types it embeds.
// The base classes are in GameObj.h.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#pragma once

#include "GameObj.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"

#include <map>

struct SetTargetInfo;  // Server/IServerTypes.h

// The list of equipment-effect wrappers (a list of CClientEquip pointers). Its destructor frees
// the nodes but does not delete the wrappers (the owner's destructor deletes them first,
// through ClearEquipFX).
struct EquipFXList
{
    explicit EquipFXList(unsigned char inAllocatorByte);
    ~EquipFXList();
    EquipFXList(EquipFXList const&) = delete;
    EquipFXList& operator=(EquipFXList const&) = delete;

    unsigned char AllocatorByte; // the kind's low byte
    EquipFXListNode* Head;      // sentinel; next and prev point at itself
    int Count;
};

// The list of burning fuses (FuseBurnNode {next, prev, fuse}).
struct EquippedFuseList
{
    explicit EquippedFuseList(unsigned char inAllocatorByte);
    ~EquippedFuseList();
    EquippedFuseList(EquippedFuseList const&) = delete;
    EquippedFuseList& operator=(EquippedFuseList const&) = delete;

    unsigned char AllocatorByte; // the kind's low byte
    FuseBurnNode* Head;         // sentinel; only its links are written
    int Count;
};

// The value of CClientEquippedObj::m_SubTargets: the target object id and its sub-object. A
// new entry is {0, SUBOBJ_ID_NONE}.
struct EquipSubTarget
{
    EquipSubTarget() : TargetID(0), TargetSubObj(SUBOBJ_ID_NONE) {}

    unsigned TargetID;
    unsigned short TargetSubObj;
};

// The game object of an equipped object (a CEqObj): equipment effects, fuses, gun sub-targets
// and the IObjAffect weapon and equipment calls.
class CClientEquippedObj : public CClientSimpleGameobj, public INotify
{
public:
    explicit CClientEquippedObj(ClientGameobjKind kind);
    ~CClientEquippedObj() override;

    // INotify.
    void Notify(Event code, void* param) override;

    // Shared by CClientEquippedObj, CClientShipGameobj and CClientSolarGameobj: a call to
    // IsDeathFuseBurning.
    bool IsDying() const override;
    // Shared by the same three classes: Common's ScanCargo, then -- for the player's ship --
    // IServer::SPScanCargo(this id, the scanned object's id, the player's connection).
    int ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const override;

    // Pure.
    void Create(Archetype::CRootArchetype* arch) override = 0;
    void PostCreateInit() override;
    void Update(float dt) override;
    unsigned* PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD) override;
    void PreSubmitDraw() override;
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    void ApplyDamageList(DamageList const& damage) override;
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // m_SubTargets[subObj] = {targetID, targetSubObj}.
    void SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj) override;

    // Re-aim the gun at subObj on the target m_SubTargets holds for it (inserting the
    // {0, SUBOBJ_ID_NONE} default when there is none), through IObjAffect::SetGunTarget when the
    // gun's -- or, for SUBOBJ_ID_NONE, this object's -- target differs. Caller: the multiplayer
    // arm of FireWeapons.
    void ApplySubTarget(unsigned short subObj);
    void Explode(Vector const* pos) override;

    // Ignite the fuse fuseID on this object -- the first burning fuse of that name on the
    // Fuses list gets IgniteAt(sourceID, subObjID, atT); otherwise a copy of the ClientFuseDB
    // prototype is appended, bound to this object, randomised, given lifetime unless it is -1,
    // and ignited. False only when the fuse is not in the database (FDUMP). Callers:
    // RebuildEquipFX, the BURNFUSE handler, the ship's override. Defined in ClientEquipFX.cpp.
    virtual bool LightFuse(unsigned sourceID, IDString const* fuseID, unsigned short subObjID,
                         float atT, float lifetime);
    // The first fuse named fuseID on the Fuses list gets UnBurn(subObjID, atT); true when one
    // did.
    virtual bool UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT);
    // True when a death fuse on the Fuses list is not yet spent (IsSpent).
    virtual bool IsDeathFuseBurning();
    // The equipment message: USER_USE_ITEM fires, USER_ACTIVATE_ITEM activates.
    virtual unsigned char HandleEquipMsg(SpaceCommand const* command);

    // A part that came off becomes a debris game object (its [Debris] record by debrisType,
    // the default with a warning when there is none), the part's effects move to it, and a
    // named explosion (null = none) starts on it at this game object's position. Callers:
    // Notify for EQUIP_SEPARATED and ARCH_GROUP_SEPARATED.
    void SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                         IDString const* explosion);

    // IObjAffect overrides.
    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                int sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                int sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                int sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, int sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, int sourceClient) override;


private:
    // ---- data -------------------------------------------------------------------------
    unsigned char m_EquipFlags;          // the constructor clears bit 0 only
public:
    // Equipment-effect wrappers (ClientEquipFX.cpp owns them).
    EquipFXList EquipFX;
    // Burning fuses (FuseBurnNode, ClientFuse.h).
    EquippedFuseList Fuses;
private:
    // The target each gun hardpoint was last told to track, written by SetSubTarget and
    // applied by ApplySubTarget.
    std::map<unsigned short, EquipSubTarget> m_SubTargets;
    unsigned char m_CloakOverrideActive;

public:
    // USER_NEXT_ITEM / USER_PREV_ITEM become USER_ACTIVATE_ITEM with the next / previous active
    // launcher (ACTIVATE_SUB_OP_EXCLUSIVE).
    void ShipPreprocessEquipUpdate(SpaceCommand* command);

    // Lead-aim, then FireWeapons.
    void ShipLeadAimFire();

    // The ship's equipment message: gate, copy, ShipPreprocessEquipUpdate,
    // CClientEquippedObj::HandleEquipMsg. USER_SET_TARGET -> SetTarget and every gun's
    // SetGunTarget; USER_FIRE_FORWARD -> ShipLeadAimFire.
    unsigned char ShipHandleEquipUpdate(SpaceCommand const* command);

protected:
    // The set-target helpers SetGunTarget and CClientShipGameobj::SetTarget share: host's
    // IObjInspect GetID, target's id (0 for none), and IServer::SetTarget for the player's
    // connection.
    static unsigned HostObjectID(CClientEquippedObj* host);
    static unsigned TargetObjectID(IObjRW* target);
    static void InvokeServerSetTarget(SetTargetInfo const& info);
};
