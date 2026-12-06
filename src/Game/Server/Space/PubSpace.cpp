// The pub::SpaceObj exports: creating ships, solars and loot, destroying objects, invincibility,
// location, motion, mass and radius queries, impulses, comms, cargo and equipment, docking and
// jump targets. Also the OwnerList<CargoDesc> export instantiation.
//
// Retail: Server.dll, Server\space\pubSpace.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"      // CI3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "Server/CreateInfo.h" // Server_MathEngine (FUN_06d5ff70)
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // PayloadServerSetDirective (pub::AI::SubmitDirective)
#include "Common/AsteroidSystem.h"
#include "../ServerInternal.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include <windows.h>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include <cstdlib>     // rand, wcstombs

namespace GlobalReputation = ::Reputation;

// Retail's Dock / InstantDock / Launch / FormationResponse / LaneResponse follow the
// lookup with __RTDynamicCast to Ship; here that is `dynamic_cast< ::Ship*>`.

// Variables local to this file.
namespace
{
    // The two file-static trees of SpaceObj.cpp, written by pub::SpaceObj::Create, erased by
    // pub::SpaceObj::Destroy, and referenced nowhere else in Server.dll:
    //   DAT_06d8d834 -- the ship ids Create made.
    //   DAT_06d8d820 -- ship id -> the ShipInfo's ControllerId; Create inserts {id, 0} and
    //     then stores the id into the mapped dword.
    // Retail uses VC6 _Tree (0x18-byte nodes); the port uses std containers (no retail ABI).
    std::set<unsigned int> g_SpaceObjCreatedShips;                    // .data:DAT_06d8d834

    std::map<unsigned int, unsigned int> g_SpaceObjShipControllers;   // .data:DAT_06d8d820
} // namespace

namespace pub {
namespace SpaceObj {

// SpaceObj::Create -- retail .text:06cf7c90 (ordinal 0x17c90, cdecl). Builds an
// CShipCreateRequest from the ShipInfo and hands it to StarSystem::CreateShip
// (FUN_06d0a880, return value unused). No null test on the ship archetype or the loadout.
// The id is CFLIDMaker::AllocateObjectID inlined; a zero id leaves the result at -1.
SERVER_API int __cdecl Create(unsigned int& outID, const SpaceObj::ShipInfo& info) {
    FLIDMaker* const idMaker = FLIDMaker::GetInstance();
    if (idMaker == nullptr) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\pubSpace.cpp", 0x3f,
              "Failed to grab instance of global ID maker.\n");
        return -1;
    }
    int result = -1;
    CStarSystem* const system = SysDB_LookupSystem(info.systemID);
    if (system == nullptr) return result;

    CShipCreateRequest request;
    request.m_EquipStateData = nullptr;
    request.m_MarkPlayerID = 0;
    request.m_CostumeBody = info.costumeBody;
    request.m_CostumeHead = info.costumeHead;
    request.m_CostumeRightHand = info.costumeRightHand;
    request.m_CostumeLeftHand = info.costumeLeftHand;
    request.m_CostumeAccessoryCount = info.costumeAccessoryCount;
    for (int index = 0; index < request.m_CostumeAccessoryCount; ++index)
        request.m_CostumeAccessory[index] = info.costumeAccessory[index];
    request.m_ReputationRank = info.reputationRank;
    request.m_VoiceID = info.voiceID;
    request.m_VibeGroupID = info.vibeGroupID;
    request.m_GroupNameID = info.groupNameID;
    request.m_ArchetypeNickname = info.shipArchID;
    request.m_Position = info.position;
    Quaternion shipOrient;
    Server_MatrixToQuat(shipOrient, info.orientation);
    request.m_Orientation = shipOrient;
    request.m_Velocity = info.velocity;
    request.m_AngularVelocity = info.angularVelocity;
    request.m_DockingBaseID = info.dockingBaseID;
    request.m_LoadoutID = info.loadoutID;
    request.m_Throttle = 0.0f;
    request.m_OwnerPlayer = 0;
    request.m_HitPts = info.hitPts;
    request.m_MarkPlayerID = info.markPlayerID;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(info.shipArchID);
    shipArch->GetUndamagedCollisionGroupList(request.m_CollisionGroups);

    SubObjectID::EquipIDMaker equipIDs;
    if (info.loadoutID != 0) {
        Loadout::Map const* const loadoutMap = Loadout::Get(info.loadoutID);
        equipIDs = loadoutMap->idMaker;                                  // word store
    }
    SpaceObj_BuildTransportLoadout(shipArch, &equipIDs, &info.cargo, &request.m_Equipment);
    request.m_EquipIDs = equipIDs;

    if (!Server_ControllerExists(info.controllerID)) {
        result = -4;
    } else {
        request.m_ObjID = idMaker->AllocateObjectID();
        system->CreateShip(request);
        unsigned int const id = request.m_ObjID;
        if ((id & 0x3fffffff) != 0) {
            outID = id;
            g_SpaceObjCreatedShips.insert(outID);
            result = 0;
            std::pair<std::map<unsigned int, unsigned int>::iterator, bool> const inserted =
                g_SpaceObjShipControllers.insert(
                    std::pair<unsigned int const, unsigned int>(id, 0u));
            inserted.first->second = info.controllerID;
        }
    }
    return result;
}

// SpaceObj::CreateSolar -- retail .text:06cf80d0 (ordinal 0x180d0, cdecl). The system
// lookup fails before the request exists. The id is CreateID(nickname), written to out_id
// before the archetype is touched; no null test on the solar archetype.
// StarSystem::CreateSolar is FUN_06d0a200; a null Solar gives -1.
SERVER_API int __cdecl CreateSolar(unsigned int& outID, const SpaceObj::SolarInfo& solarInfo) {
    CStarSystem* const system = SysDB_LookupSystem(solarInfo.systemID);
    if (system == nullptr) return -4;

    CSolarCreateInfo request;
    request.m_NicknameSrc.Clear();
    request.m_MarkPlayerID = 0;
    int result;
    if (solarInfo.nickname[0] == '\0') {
        result = -4;
    } else {
        unsigned int const id = CreateID(solarInfo.nickname);
        outID = id;
        request.m_NicknameSrc.m_ID = id;
        request.m_ObjID = id;
        request.m_HitPts = solarInfo.hitPts;
        request.m_DockingBaseID = solarInfo.dockingBaseID;
        request.m_ArchetypeNickname = solarInfo.solarArchID;
        request.m_CostumeBody = solarInfo.costumeBody;
        request.m_CostumeHead = solarInfo.costumeHead;
        request.m_CostumeRightHand = solarInfo.costumeRightHand;
        request.m_CostumeLeftHand = solarInfo.costumeLeftHand;
        request.m_CostumeAccessoryCount = solarInfo.costumeAccessoryCount;
        for (int index = 0; index < request.m_CostumeAccessoryCount; ++index)
            request.m_CostumeAccessory[index] = solarInfo.costumeAccessory[index];
        request.m_VoiceID = solarInfo.voiceID;
        request.m_VibeGroupID = solarInfo.vibeGroupID;
        request.m_Position = solarInfo.position;
        Quaternion solarOrient;
        Server_MatrixToQuat(solarOrient, solarInfo.orientation);
        request.m_Orientation = solarOrient;
        request.m_LoadoutID = solarInfo.loadoutID;
        Archetype::CSolarArchetype* const solarArch = Archetype::GetSolar(solarInfo.solarArchID);
        solarArch->GetUndamagedCollisionGroupList(request.m_CollisionGroups);
        request.m_MarkPlayerID = solarInfo.markPlayerID;
        request.m_VisitValue = solarInfo.visitValue;
        request.m_Dynamic = 1;
        request.m_Destructible = 1;
        ::CSrvSolar* const created = system->CreateSolar(request);
        result = (created != nullptr) ? 0 : -1;
    }
    return result;
}

// SpaceObj::CreateLoot -- retail .text:06cf84a0 (cdecl). One 0x6c-byte FLootRecord built
// on the stack, handed to StarSystem::CreateLoot (FUN_06d08a40) in mode 4 with
// LootInfo+0x0c as the source object.
SERVER_API int __cdecl CreateLoot(unsigned int& outID, const SpaceObj::LootInfo& lootInfo) {
    CStarSystem* const sys = SysDB_LookupSystem(lootInfo.systemID);
    if (sys == nullptr) return -4;

    FLootRecord record = {};
    record.canAITractor = 1;
    record.mission = 0;

    // out_id is written before anything else is read. No null test on the id maker.
    unsigned int const lootID = FLIDMaker::GetInstance()->AllocateObjectID();
    outID = lootID;
    record.id = lootID;

    // No null test on the contents archetype.
    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(lootInfo.equipArchID);
    record.contentsArch = contents;
    record.contentsHitPts = contents->m_HitPts;
    record.count = (int)lootInfo.units;

    // The crate is the contents' loot appearance (Equipment vt+0x1c).
    Archetype::CEquipmentArchetype* const appearance = contents->GetLootAppearance();
    record.arch = appearance;
    record.hitPts = (float)((double)appearance->m_HitPts *
                                       (double)lootInfo.hitPtsScale);

    record.nameID = lootInfo.nameID;                   // record +0x1c
    record.velocity = lootInfo.velocity;               // record +0x20
    record.position = lootInfo.position;               // record +0x2c
    record.orientation = lootInfo.orientation;         // record +0x38
    record.angularVelocity = lootInfo.angularVelocity; // record +0x5c
    record.canAITractor = lootInfo.canAITractor;     // record +0x68
    record.mission = lootInfo.mission;               // record +0x69
    record.markForPlayer = lootInfo.markForPlayer;     // record +0x18

    sys->CreateLoot(lootInfo.ownerObjID, 4, &record, 1);
    return 0;
}

// SpaceObj::Destroy -- retail .text:06cf85f0 (ordinal 0x185f0, cdecl). An in-transit
// object (no system) goes to Server_DestroyInTransit (FUN_06d00410) and still returns -2.
// Both tree erases run on both paths.
SERVER_API int __cdecl Destroy(unsigned int objID, DestroyType destroyType) {
    if ((objID & 0x3fffffff) == 0) return -4;
    int result = -2;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system))                     // FUN_06d00630
        return result;

    if (system != nullptr) {
        obj->Destroy((int)destroyType, 0);
        result = 0;
    } else {
        Server_DestroyInTransit(obj);
    }

    g_SpaceObjCreatedShips.erase(objID);
    g_SpaceObjShipControllers.erase(objID);
    return result;
}

// SpaceObj::SetInvincible -- retail .text:06cf8700 (ordinal 419, cdecl). obj_id is tested
// against 0 as a whole dword, not masked. An in-transit object (null system) returns -2.
// Deviation: retail never writes the two pad bytes (+6/+7); the port zeroes them.
SERVER_API int __cdecl SetInvincible(unsigned int objID, bool invincible, bool param3, float duration) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;

    Invincibility cmd;
    cmd.type = INVINCIBILITY_SCRIPT;
    if (invincible) {
        cmd.protect = true;
        cmd.fromPlayers = !param3;
        cmd.maxHPLoss = duration;
    } else {
        cmd.protect = false;
        cmd.fromPlayers = false;
        cmd.maxHPLoss = 1.0f;
    }
    obj->SetInvincible(cmd);                                            // vtable +0x194
    return 0;
}

// SpaceObj::SetInvincible2 -- retail .text:06cf87f0 (ordinal 418, cdecl). As SetInvincible
// but with no branch and param3 not inverted. Pad bytes zeroed by the port (never written
// in retail).
SERVER_API int __cdecl SetInvincible2(unsigned int objID, unsigned char invincible, unsigned char param3, float duration) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;

    Invincibility cmd;
    cmd.type = INVINCIBILITY_SCRIPT;
    cmd.protect = invincible;
    cmd.fromPlayers = param3;
    cmd.maxHPLoss = duration;
    obj->SetInvincible(cmd);
    return 0;
}

// SpaceObj::ExistsAndAlive -- retail .text:06cf8870. The liveness half of FUN_06d00670 is the
// point; a plain lookup hit is not enough.
SERVER_API int __cdecl ExistsAndAlive(unsigned int objID) {
    if ((objID & 0x3fffffff) == 0) return -2;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    return 0;
}

// SpaceObj::GetInvincible -- retail .text:06cf88a0. Live lookup; the id test is unmasked.
SERVER_API int __cdecl GetInvincible(unsigned int objID, unsigned char& outFromPlayers,
                                     unsigned char& outProtect, float& outMaxHPLoss) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;
    outFromPlayers = obj->GetInvincibleFlag();  // +0x198 -> raw byte +0x39
    outProtect = obj->IsInvincible();            // +0x19c -> raw byte +0x38
    outMaxHPLoss = obj->GetMaxHPLoss();   // +0x1a0 -> float +0x3c
    return 0;
}

// SpaceObj::DrainShields -- retail .text:06cf8930 (0x18930). A stack DamageList with
// Cause 0x17 (DamageCause::DrainShields), filled by EqObj::DrainShields
// (vtable +0x1d8: a -1.0f entry per shield) and applied by ApplyDamageList (+0x188) on
// the object the lookup returned, without re-narrowing after the class test.
SERVER_API int __cdecl DrainShields(unsigned int objID) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return -1;
    DamageList damage;
    damage.m_Cause = DamageCause::DRAIN_SHIELDS;
    static_cast< ::CSrvEqObj*>(obj)->DrainShields(damage);
    obj->ApplyDamageList(damage);
    return 0;
}

// SpaceObj::GetLocation -- retail .text:06cf8a80 (FUN_06d00670 lookup). The orientation
// is the Rotation of get_transform (IObjInspect slot 3; slots 3 and 4 are ICF-folded in
// retail).
SERVER_API int __cdecl GetLocation(unsigned int objID, Vector& outPos, Matrix& outOrient) {
    outPos.x = 0.0f; outPos.y = 0.0f; outPos.z = 0.0f;
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    outPos = obj->GetPosition();
    outOrient = obj->GetTransform().rotation;
    return 0;
}

// SpaceObj::GetMotion -- retail 0x18b20 (FUN_06d00670 lookup), IObjInspect slots 1 and 2.
SERVER_API int __cdecl GetMotion(unsigned int objID, Vector& outLinear, Vector& outAngular) {

    outLinear.x = 0; outLinear.y = 0; outLinear.z = 0;
    outAngular.x = 0; outAngular.y = 0; outAngular.z = 0;
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    outLinear = obj->GetVelocity();
    outAngular = obj->GetAngularVelocity();
    return 0;
}

// SpaceObj::GetRep -- retail 0x18ba0 (FUN_06d00670 lookup). CEqObj only
// ((m_ObjectClass & 0x103) == 0x103), vibe at +0x104. out_rep is written only on success;
// Content callers preset it (often -1) and rely on that.
SERVER_API int __cdecl GetRep(unsigned int objID, int& outRep) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outRep = (int)static_cast<CEqObj*>(raw)->GetVibe();
    return 0;
}

// SpaceObj::GetSolarRep -- retail 0x18c00. Echoes the vibe back when Vibe::Verify passes.
SERVER_API int __cdecl GetSolarRep(unsigned int vibeID, int& outRep) {
    bool valid = GlobalReputation::Vibe::Verify(vibeID);
    if (valid) {
        outRep = (int)vibeID;
        return 0;
    }
    return -2;
}

// SpaceObj::GetSolarArchetypeID -- retail 0x18c30 (FUN_06d00670 lookup). CEqObj only; the
// id is the archetype's (CObject+0x88) Root::Nickname.Id; the archetype is not null-tested.
SERVER_API int __cdecl GetSolarArchetypeID(unsigned int objID, unsigned int& outArchID) {
    outArchID = 0;
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outArchID = raw->GetArchetype()->GetID();
    return 0;
}

// SpaceObj::GetSolarArchetypeNickname -- retail 0x18ca0: Archetype::GetSolar, the
// Root::Nickname (+8) string, safe_strcpy.
SERVER_API int __cdecl GetSolarArchetypeNickname(char* outName, int maxLen, unsigned int archID) {
    if (!outName || maxLen <= 0) return -4;
    Archetype::CSolarArchetype* solar = Archetype::GetSolar(archID);
    if (!solar) return -2;
    const char* nick = solar->m_Nickname.GetString();
    if (!nick) return -2;
    int len = 0;
    while (nick[len] != '\0') len++;
    if (len < maxLen) {
        for (int i = 0; i <= len; i++) outName[i] = nick[i];
        return 0;
    }
    return -1;
}

// SpaceObj::GetSolarParent -- retail 0x18d00 (FUN_06d00670 lookup). Solars only
// ((m_ObjectClass & 0x303) == 0x303 on IObjInspect::cobject, +0x150); the id test is
// unmasked. The parent nickname id is the object id, so a second live lookup doubles as
// the existence check.
SERVER_API int __cdecl GetSolarParent(const unsigned int& objIDRef, unsigned int& outParentID) {
    outParentID = 0;
    if (objIDRef == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject const* const raw = obj->Cobject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar const* const cs = static_cast<CSolar const*>(raw);
    IDString const& parent = cs->GetParentNickname();
    if (parent.IsEmpty()) return -3;
    CSrvGameObject* const parentObj = Server_LookupLiveObject(parent.m_ID);
    if (parentObj == nullptr) return -3;
    outParentID = parentObj->GetID();
    return 0;
}

// SpaceObj::GetType -- retail 0x18da0. out_type is zeroed before the id test, so every
// failure path returns it zeroed.
SERVER_API int __cdecl GetType(unsigned int objID, unsigned int& outType) {
    outType = 0;
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    // csimple() is retail's (m_ObjectClass & 3) == 3 guard; m_TypeBits is CSimple+0xe0.
    CSimple* cs = obj->Csimple();
    if (cs == nullptr) return 0;
    outType = cs->GetType();
    return 0;
}

// SpaceObj::GetSystem -- retail .text:06cf8e00 (cdecl). The id is the system's
// (FUN_06d06cd0, m_SystemInfo vtable slot 0); an in-transit object reports 0 and returns 0.
SERVER_API int __cdecl GetSystem(unsigned int objID, unsigned int& outSystemID) {
    outSystemID = 0;
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) {
        outSystemID = 0;
        return 0;
    }
    outSystemID = system->GetSystemInfo()->m_NicknameID;
    return 0;
}

// SpaceObj::GetHardpoint -- retail 0x18e70 (FUN_06d00670 lookup). get_index (IObjInspect
// slot 7) is the engine instance handle passed to HardpointPosition.
SERVER_API int __cdecl GetHardpoint(const unsigned int& objIDRef, const char* hpName,
                                     Vector* outPos, Matrix* outOrient) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    bool ok = HardpointPosition(obj->GetIndex(), hpName, outPos, outOrient);
    return ok ? 0 : -3;
}

// SpaceObj::GetRadius -- retail 0x18ed0 (FUN_06d00670 lookup). One IObjInspect slot 11
// (+0x2c) call fills radius and centre.
SERVER_API int __cdecl GetRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter) {
    outRadius = 0.0f;
    outCenter.x = 0; outCenter.y = 0; outCenter.z = 0;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetPhysicalRadius(outRadius, outCenter);
    return 0;
}

// SpaceObj::GetBurnRadius -- retail 0x18f60 (FUN_06d00670 lookup). "Burn radius" is
// IObjInspect slot 80 (+0x140), get_atmosphere_range.
SERVER_API int __cdecl GetBurnRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter) {
    outRadius = 0.0f;
    outCenter.x = 0; outCenter.y = 0; outCenter.z = 0;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    outCenter = obj->GetPosition();
    obj->GetAtmosphereRange(outRadius);
    return 0;
}

// SpaceObj::GetMass -- retail 0x19000 (FUN_06d00670 lookup), IObjInspect slot 12.
SERVER_API int __cdecl GetMass(const unsigned int& objIDRef, float& outMass) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    outMass = obj->GetMass();
    return 0;
}

// SpaceObj::GetCenterOfMass -- retail 0x19040 (FUN_06d00670 lookup). The +0x68 slot is on
// the CObject's own vtable (CObject::get_center_of_mass), not IObjInspect's.
// out_center is written only on success; the -4 and -2 returns leave the caller's value as it
// is, as in retail (06cf9055, 06cf90a9).
SERVER_API int __cdecl GetCenterOfMass(const unsigned int& objIDRef, Vector& outCenter) {

    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    // Retail calls through the CObject even when the (& 3) check zeroed it (06cf9082, null
    // deref); the port returns -2 instead, without writing out_center (retail_bugs_fixed.md).
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return -2;
    outCenter = cobj->GetCenterOfMass();
    return 0;
}

// SpaceObj::AddImpulse -- retail 0x190b0. The PhySys call is gated on the physics body
// (CObject+0x54); returns 0 either way.
SERVER_API int __cdecl AddImpulse(const unsigned int& objIDRef, const Vector& impulse, const Vector& point) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return 0;
    if (cobj->GetBodyPtr() != nullptr) {
        PhySys::AddImpulseAtPoint(cobj, impulse, point);
    }
    return 0;
}

// SpaceObj::GetTarget -- retail .text:06cf9120 (FUN_06d00670 lookup). Ships only
// ((m_ObjectClass & 0x503) == 0x503); CShip::get_target, then the target's get_id (+0x20).
// Deviation: retail calls CShip::get_target on the zeroed narrowing for a non-ship (null
// deref at [0x220]); the port returns -1 instead.
SERVER_API int __cdecl GetTarget(const unsigned int& objIDRef, unsigned int& outTargetID) {
    outTargetID = 0;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SHIP))
        return -1;
    IObjRW* const target = static_cast<CShip*>(raw)->GetTarget();
    if (target == nullptr) {
        outTargetID = 0;
        return 0;
    }
    outTargetID = target->GetID();
    return 0;
}

// SpaceObj::GetVoiceID -- retail .text:06cf91a0. The id test is unmasked. A plain lookup
// (FUN_06d006c0) miss is -2; then FUN_06d00670, whose reject of a destroyed object is -3;
// a non-CEqObj is -4 (EDI keeps its initial 0xfffffffc, .text:06cf91bf). Voice at +0x13c.
SERVER_API int __cdecl GetVoiceID(const unsigned int& objIDRef, unsigned int& outVoiceID) {
    if (objIDRef == 0) return -4;
    CSrvGameObject* found = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objIDRef, found, system) || found == nullptr) return -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -3;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -4;
    outVoiceID = static_cast<CEqObj*>(raw)->GetVoiceID();    // CEqObj+0x13c
    return 0;
}

// SpaceObj::SendComm -- retail .text:06cf9230 (ordinal 401, cdecl). The system comes from
// the target, else from the sender (it is the system that is kept and tested, not the
// object). A CEqObj sender supplies the default voice (+0x13c) and costume (+0x108), and
// whenever that branch is taken caption_ids is zeroed. SendComm is FUN_06d0db30.
SERVER_API int __cdecl SendComm(unsigned int senderID, unsigned int targetID,
                                 unsigned int voiceID, const Costume* costume,
                                 unsigned int captionIDs, unsigned int* textIDs,
                                 int textCount, unsigned int permutationIDs,
                                 float duration, bool interrupt) {
    if (textIDs == nullptr) return -4;
    if (textCount <= 0) return -4;                                       // signed

    CSrvGameObject* lookupObj = nullptr;
    CStarSystem* system = nullptr;
    if ((targetID & 0x3fffffff) != 0) {
        if (!Server_FindObject(targetID, lookupObj, system))
            system = nullptr;
    }
    if (system == nullptr) {
        if ((senderID & 0x3fffffff) == 0) return -4;
        if (!Server_FindObject(senderID, lookupObj, system))
            system = nullptr;
        if (system == nullptr) return -4;
    }

    unsigned int voice = voiceID;
    const Costume* cost = costume;
    unsigned int captionIDsCopy = captionIDs;
    if ((senderID & 0x3fffffff) != 0) {
        CBase* const senderBase = Server_LookupLiveObject(senderID);
        if (senderBase != nullptr) {
            CObject* const cobj = senderBase->Cobject();
            if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) {
                CEqObj* const eq = static_cast<CEqObj*>(cobj);
                if (voice == 0)
                    voice = eq->GetVoiceID();
                if (costume == nullptr)
                    cost = &eq->GetSpaceCostume();
                captionIDsCopy = 0;
            }
        }
    }
    if (cost == nullptr) return -2;

    system->SendComm(senderID, targetID, voice, *cost, captionIDsCopy, textIDs, textCount,
                      permutationIDs, duration, interrupt);
    return 0;
}

// SpaceObj::JettisonEquipment -- retail 0x19390. No id guard: a failed lookup returns -2.
// IObjAffect slot 14 (JettisonCargo); 0 on success, -3 when it reports -2.
// The plain lookup, as retail: an object destroyed earlier in the same update is still found.
SERVER_API int __cdecl JettisonEquipment(const unsigned int& objID,
                                          const unsigned short& equipID, const int& quantity) {
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return -2;
    int const result = obj->JettisonCargo(equipID, quantity, 0);
    return (result != -2) ? 0 : -3;
}

// Retail SpaceObj::Dock calls SpaceObj::ActivateEquipment, which is defined further
// down this file; forward-declare it so the call order matches retail.
SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo);

// SpaceObj::ActivateEquipment -- retail .text:06cf93f0 (ordinal 0x193f0, cdecl); switch
// table at .text:06cf95d8. Type 0 = cruise (IObjAffect +0x50), 1 = scan cargo
// (IObjInspect +0x120), 2 = the first cloak (FindFirst(0x1000)), 3 = every docking light
// (CELightEquip arch +0x71). The EQUIPMENT_RTYPE names are the port's; the values
// (-5/-2/-1/0) are retail's.
SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo) {
    if ((objIDRef & 0x3fffffff) == 0) return EQUIPMENT_RTYPE_BAD_TYPE;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objIDRef, obj, system))                     // system out unused
        return EQUIPMENT_RTYPE_INVALID;
    if (obj == nullptr) return EQUIPMENT_RTYPE_INVALID;

    switch (eqInfo->type) {                                             // unsigned > 3 -> -1
    case EQINFO_TYPE_CRUISE:
        if (eqInfo->count != 1) return EQUIPMENT_RTYPE_INVALID;
        return obj->ToggleCruise(true, true, 0) != 0 ? EQUIPMENT_RTYPE_BAD_TYPE
                                                 : EQUIPMENT_RTYPE_OK;
    case EQINFO_TYPE_SCAN_CARGO: {
        if (eqInfo->targetObjID == 0) return EQUIPMENT_RTYPE_INVALID;
        CSrvGameObject* const other = Server_LookupLiveObject(eqInfo->targetObjID);
        if (other == nullptr) return EQUIPMENT_RTYPE_BAD_TYPE;
        EquipDescVector& cargo = *reinterpret_cast<EquipDescVector*>(eqInfo->cargoOut);
        return obj->ScanCargo(other, cargo) != 0 ? EQUIPMENT_RTYPE_BAD_TYPE
                                                   : EQUIPMENT_RTYPE_OK;
    }
    case EQINFO_TYPE_CLOAK: {
        CObject* const raw = obj->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
            return EQUIPMENT_RTYPE_INVALID;
        CEqObj* const ceq = static_cast<CEqObj*>(raw);
        CEquip const* const cloak = ceq->GetEquipManager().FindFirst(EQUIP_TYPE_CLOAK);
        if (cloak == nullptr) return EQUIPMENT_RTYPE_NOT_FOUND;
        unsigned short const subObjID = cloak->GetID();
        obj->ToggleItem(&subObjID, (unsigned char)eqInfo->equipID != 0, 0);
        return EQUIPMENT_RTYPE_OK;
    }
    case EQINFO_TYPE_DOCKING_LIGHTS: {
        CObject* const raw = obj->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
            return EQUIPMENT_RTYPE_INVALID;
        CEqObj* const ceq = static_cast<CEqObj*>(raw);
        EquipTraverser walk(EQUIP_TYPE_LIGHT);
        CEquip* light = ceq->GetMutableEquipManager().Traverse(walk);
        while (light != nullptr) {
            if (static_cast<CELightEquip*>(light)->LightArch()->m_DockingLight) {
                unsigned short const subObjID = light->GetID();
                obj->ToggleItem(&subObjID, (unsigned char)eqInfo->equipID != 0, 0);
            }
            light = ceq->GetMutableEquipManager().Traverse(walk);
        }
        return EQUIPMENT_RTYPE_OK;
    }
    default:
        return EQUIPMENT_RTYPE_INVALID;
    }
}

// SpaceObj::EnumerateCargo -- retail .text:06cf95f0. A lookup miss and a non-CEqObj both
// return -2.
SERVER_API int __cdecl EnumerateCargo(const unsigned int& objID, CCargoEnumerator& enumerator) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -2;
    CEqObj* const ceq = static_cast<CEqObj*>(raw);

    // NotifyCargo is the enumerator's own vtable slot 0, fed straight from the CECargo:
    // its archetype id (+0x0c -> +0x08), Count (+0x28) and Id (+0x08). An item whose
    // Arch2Good is 0 is skipped, and the walk never stops early (the slot returns void).
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* item = ceq->GetMutableEquipManager().Traverse(walk);
    while (item != nullptr) {
        unsigned int const goodID = Arch2Good(item->EquipArch()->GetID());
        if (goodID != 0) {
            enumerator.NotifyCargo(goodID, static_cast<CECargo*>(item)->GetCount(), item->GetID());
        }
        item = ceq->GetMutableEquipManager().Traverse(walk);
    }
    return 0;
}

// SpaceObj::GetCargoSpaceOccupied -- retail .text:06cf96d0 (0x196d0). m_HoldSize (+0x100)
// minus get_cargo_hold_remaining (one FSUBR), unrounded, then ftol.
// Retail does not null-test the CShip narrowing before reading its archetype; nor does
// the port.
SERVER_API int __cdecl GetCargoSpaceOccupied(const unsigned int& objIDRef, unsigned int& outOccupied) {
    outOccupied = 0;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->Cobj();
    CShip* const shipObj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const arch = (Archetype::CShipArchetype const*)shipObj->GetArchetype();
    double const remaining = shipObj->GetCargoHoldRemaining();
    outOccupied = (unsigned int)(long long)(arch->m_HoldSize - remaining);
    return 0;
}

// SpaceObj::GetScannerRange -- ships only ((m_ObjectClass & 0x503) == 0x503). No scanner
// returns -2 like a failed lookup; a destroyed scanner returns -3; outs untouched on both.
SERVER_API int __cdecl GetScannerRange(unsigned int objID, int& radarRange, int& cargoScanRange) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SHIP))
        return -1;
    CShip* const cs = static_cast<CShip*>(raw);
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(cs->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr) return -2;
    // Scanner vtable +0x08 is CEquip::IsDestroyed (Common 0x06286d10), not IsFunctioning.
    if (scanner->IsDestroyed()) return -3;
    radarRange = (int)(long)scanner->GetRadarRange();
    cargoScanRange = (int)(long)scanner->GetCargoScanRange();
    return 0;
}

// SpaceObj::GetAtmosphereRange -- retail 0x19800. Planets and suns only
// ((m_ObjectClass & 0x303) == 0x303).
SERVER_API int __cdecl GetAtmosphereRange(const unsigned int& objID, float& outRange) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR)) {
        outRange = 0.0f;
        return 0;
    }
    CSolar* const cs = static_cast<CSolar*>(raw);
    float atmo = cs->GetAtmosphereRange();   // CSolar+0x1ac
    outRange = atmo;
    // A positive range is reported minus the object's radius (EngineObject+0x38).
    if (atmo > 0.0f) {
        outRange = atmo - cs->GetRadius();
    }
    return 0;
}

// SpaceObj::GetDockingTarget -- retail 0x19880 (FUN_06d00670 lookup). CEqObj only; prefers
// m_DockingPointBaseID (+0x164) and falls back to DockingBaseId (+0x160).
SERVER_API int __cdecl GetDockingTarget(const unsigned int& objIDRef, unsigned int& outTarget) {
    outTarget = 0;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) {
        outTarget = 0;
        return 0;
    }
    CEqObj* const ceq = static_cast<CEqObj*>(raw);
    unsigned int secondary = ceq->GetDockTarget();
    if ((secondary & 0x3fffffff) != 0) {
        outTarget = secondary;
    } else {
        outTarget = ceq->GetBase();
    }
    return 0;
}

// SpaceObj::GetTerminalInfo -- retail .text:06cf9900 (cdecl). A zero id returns -2, not
// -4. The archetype (+0x88) is not null-tested. Retail's null-begin and index tests on the
// docking-sphere vector collapse to one size test. Name is the sphere's hardpoint string
// (+0x04), Value its type (+0x0c).
SERVER_API int __cdecl GetTerminalInfo(const unsigned int& objIDRef, int index, TerminalInfo& outInfo) {
    if ((objIDRef & 0x3fffffff) == 0) return -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return -2;
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(cobj->GetArchetype());
    if ((unsigned int)index >= arch->m_DockingSpheres.size()) return -3;
    Archetype::CEqObjArchetype::DockingSphere const& sphere = arch->m_DockingSpheres[index];
    SafeStrcpy(outInfo.name, 0x20, sphere.hardpointName.c_str());
    outInfo.value = sphere.type;
    return 0;
}

// SpaceObj::GetGoodID -- retail 0x199a0. Loot only ((m_ObjectClass & 0x803) == 0x803); the
// good comes from CLoot::ContentsArch (CObject+0xec), not null-tested. A zero id returns -2.
SERVER_API int __cdecl GetGoodID(const unsigned int& objIDRef, unsigned int& outGoodID) {
    if ((objIDRef & 0x3fffffff) == 0) return -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_LOOT))
        return -1;
    CLoot* const cl = static_cast<CLoot*>(raw);
    outGoodID = Arch2Good(cl->ContentsArch()->GetID());
    return 0;
}

// SpaceObj::GetArchetypeID -- Good2Arch with no entry guard; the out-param is written on
// failure too.
SERVER_API int __cdecl GetArchetypeID(const unsigned int& goodID, unsigned int& outArchID) {
    unsigned int arch = Good2Arch(goodID);
    outArchID = arch;
    return (arch != 0) ? 0 : -2;
}

// SpaceObj::GetJumpTarget -- retail 0x19a40. Solars only ((m_ObjectClass & 0x303) == 0x303)
// whose m_TypeBits (+0xe0) lie within 0xc40 (jump gate/hole).
SERVER_API int __cdecl GetJumpTarget(const unsigned int& objIDRef, unsigned int& outTarget1, unsigned int& outTarget2) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    unsigned int otype = cs->GetType();
    if ((otype & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != otype) return -1;
    outTarget1 = cs->GetDestSystem();    // CSolar+0x1b4
    outTarget2 = cs->GetDestGate().m_ID;   // CSolar+0x1b8 (ID_String)
    return 0;
}

// SpaceObj::Activate -- retail .text:06cf9ac0 (cdecl). Deactivating an object whose type
// has 0x400 set is a no-op returning 0. The owner system is used without a null test.
SERVER_API int __cdecl Activate(const unsigned int& objID, bool activate, int param) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* owner = nullptr;
    if (!Server_FindLiveObject(objID, obj, owner)) return -2;
    unsigned int flags;
    obj->GetType(flags);
    if (!activate && (flags & OBJ_AIRLOCK_GATE) != 0) return 0;
    return owner->ActivateObject(obj, activate, (unsigned int)param) ? 0 : -3; // FUN_06d0d8a0
}

// SpaceObj::RequestSpaceScript -- retail 0x19b40. One 0x118-byte
// ServerRequestSpaceScriptInfo (IClientArgs.h) handed to
// IClient::SendServerRequestSpaceScript (+0xf8) for client_id (Content's Act_CallThorn
// passes the mission's player id). Neither the client interface nor the name is tested.
SERVER_API int __cdecl RequestSpaceScript(const unsigned int& objIDRef, const Vector& pos,
                                          const int& cameraMode, unsigned int clientID, const char* scriptName) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    ServerRequestSpaceScriptInfo payload;
    payload.objectID = objIDRef;
    memcpy(&payload.posXBits, &pos.x, sizeof(float));
    memcpy(&payload.posYBits, &pos.y, sizeof(float));
    memcpy(&payload.posZBits, &pos.z, sizeof(float));
    payload.cameraMode = (unsigned int)cameraMode;
    SafeStrcpy(payload.name, (int)REQUEST_SPACE_SCRIPT_NAME_SIZE, scriptName);
    g_ClientInterface->SendServerRequestSpaceScript(clientID, payload);
    return 0;
}

// SpaceObj::GetEmptyPos -- retail .text:06cf9bd0 (ordinal 0x19bd0, cdecl). Negative or
// NaN radius/clearance -> -4. Each outer pass scans up to 0x400 objects within R (falling
// back to a scan with radius -1.0f and type mask 2, the planets, when nothing is found), then tries up to 10
// random offsets of radius R placed by selection_type; an offset collides when
// (distance - object radius) - clearance <= 0. After 10 collisions R doubles and the
// outer pass repeats. An invalid selection_type returns the current result (-4 on the
// first pass). x87 arithmetic is reproduced in double (53-bit precision control).
SERVER_API int __cdecl GetEmptyPos(const unsigned int& systemIDRef, const Transform& baseTransform,
                                   const float& startRadius, const float& clearance,
                                   const PosSelectionType& selectionType, Vector& outPos) {
    int result = -4;
    if (!(startRadius >= 0.0f)) return result;
    if (!(clearance >= 0.0f)) return result;
    float radius = startRadius;
    unsigned int ids[0x400];
    bool empty = false;
    do {
        unsigned int count = 0;
        CStarSystem* system = SysDB_LookupSystem(systemIDRef);
        if (system != nullptr)
            count = system->ScanObjects(ids, 0x400, &baseTransform.translation, radius,
                                         0xffffffff);
        if (count == 0) {
            float const noRadius = -1.0f;                                // .rdata:06d66b14
            count = 0;
            system = SysDB_LookupSystem(systemIDRef);
            if (system != nullptr)
                count = system->ScanObjects(ids, 0x400, &baseTransform.translation,
                                             noRadius, OBJ_PLANET);
        }
        int attempts = 0;
        for (;;) {
            unsigned int const selection = (unsigned int)selectionType;
            if (selection > POS_SEL_3D_VOLUME) return result;
            Vector offset;
            double const step = 3.0517578125e-05;                        // .rdata:06d656b8 (float 2^-15)
            double const twoPi = 6.2831854820251465;                     // .rdata:06d66b80
            if (selection == POS_SEL_3D_VOLUME) {
                double const u1 = (double)rand() * step;
                double const u2 = (double)rand() * step;
                offset.x = (float)((double)rand() * step *
                                              (double)radius);
                offset.y = (float)((double)radius * u2);
                offset.z = (float)((double)radius * u1);
            } else {
                double const angle = (double)rand() * step * twoPi;
                float const c = (float)(std::cos(angle) * (double)radius);
                float const s = (float)(std::sin(angle) * (double)radius);
                if (selection == POS_SEL_XY_PLANE) {
                    offset = {c, s, 0.0f};
                } else if (selection == POS_SEL_YZ_PLANE) {
                    offset = {0.0f, c, s};
                } else {
                    offset = {c, 0.0f, s};
                }
            }

            Vector candidate;
            Server_MathEngine()->TransformXform(candidate, baseTransform, offset);
            outPos = candidate;

            empty = true;
            result = 0;
            bool collided = false;
            for (unsigned int index = 0; index < count; ++index) {
                unsigned int const id = ids[index];
                unsigned int bits = 0;
                if ((id & 0x3fffffff) != 0) {
                    CSrvGameObject* const probe = Server_LookupLiveObject(id);
                    if (probe != nullptr) {
                        CObject* const raw = probe->GetCObject();
                        if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SIMPLE))
                            bits = static_cast<CSimple*>(raw)->GetType();
                    }
                }
                float otherRadius = 0.0f;
                Vector other;
                other = {0.0f, 0.0f, 0.0f};
                if ((id & 0x3fffffff) != 0) {
                    CSrvGameObject* const obj = Server_LookupLiveObject(id);
                    if (obj != nullptr) {
                        if ((bits & OBJ_PLANET) != 0) {
                            other = obj->GetPosition();
                            obj->GetAtmosphereRange(otherRadius);
                        } else {
                            obj->GetPhysicalRadius(otherRadius, other);
                        }
                    }
                }
                double const dx = (double)outPos.x - other.x;
                double const dy = (double)outPos.y - other.y;
                double const dz = (double)outPos.z - other.z;
                double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx); // retail's sum order
                double const gap = (dist - (double)otherRadius)
                                   - (double)clearance;
                if (gap <= 0.0) {
                    collided = true;
                    break;
                }
            }
            if (!collided)
                break;
            ++attempts;
            empty = false;
            result = -1;
            if (attempts >= 10)
                break;
        }
        radius = (float)((double)radius + (double)radius);
    } while (!empty);
    return result;
}

// SpaceObj::IsPosEmpty -- retail .text:06cfa060 (ordinal 0x1a060, cdecl). Any hit in the
// radius scan means not empty. Otherwise a second scan (radius -1.0f, mode 2) tests each
// live object's atmosphere range against the distance. An unknown system returns -1 with
// out_empty true. x87 arithmetic is reproduced in double (53-bit precision control).
SERVER_API int __cdecl IsPosEmpty(const unsigned int& systemIDRef, const Vector& pos,
                                  const float& radius, bool& outEmpty) {
    outEmpty = true;
    float searchRadius = radius;
    int result = -1;
    bool hit = false;
    unsigned int count2 = 0;
    CStarSystem* system = SysDB_LookupSystem(systemIDRef);
    if (system == nullptr) {
        outEmpty = true;
        return result;
    }
    unsigned int ids[0x400];
    unsigned int const count1 =
        system->ScanObjects(ids, 0x400, &pos, searchRadius, 0xffffffff); // FUN_06d0bcd0
    if (count1 == 0) {
        searchRadius = -1.0f;                                            // .rdata:06d66b14
        system = SysDB_LookupSystem(systemIDRef);                      // looked up again
        if (system != nullptr) {
            count2 = system->ScanObjects(ids, 0x400, &pos, searchRadius, OBJ_PLANET);
            for (unsigned int index = 0; index < count2; ++index) {
                Vector other;
                other = {0.0f, 0.0f, 0.0f};
                float otherRadius = 0.0f;
                unsigned int const id = ids[index];
                if ((id & 0x3fffffff) != 0) {
                    CSrvGameObject* const obj = Server_LookupLiveObject(id);
                    if (obj != nullptr) {
                        other = obj->GetPosition();
                        obj->GetAtmosphereRange(otherRadius);          // return ignored
                    }
                }
                double const dx = (double)pos.x - other.x;
                double const dy = (double)pos.y - other.y;
                double const dz = (double)pos.z - other.z;
                double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
                double const gap = dist - (double)otherRadius;
                if (gap <= 0.0) {
                    hit = true;
                    break;
                }
            }
        }
    }
    result = 0;
    if (count1 != 0 || (count2 != 0 && hit)) {
        outEmpty = false;
        return result;
    }
    outEmpty = true;
    return result;
}

// The PhySys::CreateParms that JumpIn, Relocate and Launch each build inline before a
// system transfer. Deviation: retail leaves Name[1..7] unwritten; the port
// zeroes the whole block first.
static void SpaceObj_InitTransferParms(PhySys::CreateParms& parms)
{
    memset(&parms, 0, sizeof(parms));
    parms.mass = 1.0f;
    parms.linearDamping = PhySys::g_DefaultLinearDamping;
    parms.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
    parms.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
    parms.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
    parms.systemID = 0;
    parms.type = 2;
    parms.physicalUnmoveable = 0;
    parms.enableCollisions = 1;
    parms.name[0] = 0;
    parms.hasInertia = 0;
    parms.inertia = {0.0f, 0.0f, 0.0f};
}

// SpaceObj::JumpIn -- retail .text:06cfa220 (ordinal 0x1a220, cdecl). The arrival location
// comes from gate vtable +0x250 (Solar::ChooseSystemArrivalLocation), called on whatever
// the gate object is. An in-transit ship goes through Server_TakeInTransit (FUN_06d00380).
SERVER_API int __cdecl JumpIn(const unsigned int& shipID, const unsigned int& gateID) {
    if ((shipID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    if (!Server_FindLiveObject(shipID, shipObj, shipSystem))
        return -2;
    CSrvGameObject* gateObj = nullptr;
    CStarSystem* gateSystem = nullptr;
    if (!Server_FindLiveObject(gateID, gateObj, gateSystem))
        return -3;

    PhySys::CreateParms parms;
    SpaceObj_InitTransferParms(parms);
    if (shipSystem == nullptr)
        Server_TakeInTransit(shipObj, parms);
    else if (gateSystem != shipSystem)
        shipSystem->RemoveShip(shipObj, &parms);

    Vector pos;
    Matrix orient;
    static_cast<CSrvSolar*>(gateObj)->ChooseSystemArrivalLocation(shipObj, pos, orient);
    if (gateSystem != shipSystem)
        gateSystem->AddShip(shipObj, &parms, pos, orient);
    gateSystem->ArriveShip(shipObj, gateObj, pos, orient);             // FUN_06d0cc00
    return 0;
}

// SpaceObj::Relocate -- retail .text:06cfa370 (ordinal 0x1a370, cdecl). A zero system id
// parks the object in transit (Server_PushInTransit, FUN_06d00560). Within the same
// system the raw CObject (CBase::Object under the (& 1) test, not null-tested after) is
// beamed via vtable +0x7c. Otherwise it is added to the target system and a CShip gets
// set_control_exclusion(0). Always returns 0 past the lookup.
SERVER_API int __cdecl Relocate(const unsigned int& objID, const unsigned int& systemID,
                                 const Vector& pos, const Matrix& orient) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* ownSystem = nullptr;
    if (!Server_FindLiveObject(objID, obj, ownSystem))
        return -2;

    CStarSystem* targetSystem = nullptr;
    if ((systemID & 0x3fffffff) != 0)
        targetSystem = SysDB_LookupSystem(systemID);

    PhySys::CreateParms parms;
    SpaceObj_InitTransferParms(parms);
    if (ownSystem == nullptr)
        Server_TakeInTransit(obj, parms);
    else if (targetSystem != ownSystem)
        ownSystem->RemoveShip(obj, &parms);

    if (targetSystem == nullptr) {
        Server_PushInTransit(obj, parms);
        return 0;
    }
    if (targetSystem == ownSystem) {
        CObject* raw = obj->GetCObject();
        if (raw != nullptr && !IsObjectClass(raw, CObject::CLASS_OBJECT))
            raw = nullptr;
        raw->BeamObject(pos, orient, false);
        return 0;
    }
    targetSystem->AddShip(obj, &parms, pos, orient);
    CObject* const shipRaw = obj->GetCObject();
    if (shipRaw != nullptr && IsObjectClass(shipRaw, CObject::CLASS_SHIP))
        static_cast<CShip*>(shipRaw)->SetControlExclusion(0);
    return 0;
}

// SpaceObj::Launch -- retail .text:06cfa520 (ordinal 0x1a520, cdecl). Neither cast is
// tested. Across systems the ship is moved to the dock's system at the origin with an
// identity orientation before StarSystem::launch (FUN_06d0cee0).
SERVER_API int __cdecl Launch(const unsigned int& launchObjID, const unsigned int& dockObjID,
                               int launchType) {
    if ((launchObjID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* launchObj = nullptr;
    CStarSystem* launchSystem = nullptr;
    if (!Server_FindLiveObject(launchObjID, launchObj, launchSystem))
        return -2;
    CSrvGameObject* dockObj = nullptr;
    CStarSystem* dockSystem = nullptr;
    if (!Server_FindLiveObject(dockObjID, dockObj, dockSystem))
        return -3;

    ::CSrvEqObj* const dockEq = dynamic_cast< ::CSrvEqObj*>(dockObj);
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(launchObj);

    if (dockSystem != launchSystem) {
        PhySys::CreateParms parms;
        SpaceObj_InitTransferParms(parms);
        launchSystem->RemoveShip(shipRw, &parms);                       // FUN_06d0d000
        Vector pos;
        pos = {0.0f, 0.0f, 0.0f};
        Matrix const orient(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
        dockSystem->AddShip(shipRw, &parms, pos, orient);               // FUN_06d0d100
    }
    dockSystem->Launch(shipRw, dockEq, launchType);
    return 0;
}

// SpaceObj::DockRequest -- retail 0x1a6b0. No mask check, and a failed lookup returns 0
// (not -4/-2); otherwise a tail call into IObjAffect slot 23 (+0x5c of the second vtable).
SERVER_API int __cdecl DockRequest(const unsigned int& objID, const unsigned int& targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return 0;
    // The third argument is the address of four zero bytes.
    static unsigned const zeroSecondID = 0;   // .rdata:06d66b04
    return obj->RequestEvent(REQUEST_EVENT_DOCK, &targetID, &zeroSecondID, 1, nullptr);
}

// SpaceObj::Dock -- retail .text:06cfa6e0 (ordinal 0x1a6e0, cdecl). Neither the Ship nor
// the EqObj cast is tested; a failed ship lookup still falls through to the host part.
// For a CShip, every follower watcher (CShip retail +0x1f8 vector) with a behaviour manager gets
// event 5 (handled by LAB_062d3f90) while the target resolves. dequeue's bool is ignored.
// Deviation: retail writes only EQInfo's dword at +0 and byte at +4; the port zeroes the
// rest.
SERVER_API int __cdecl Dock(const unsigned int& shipID, const unsigned int& targetID,
                             int dockPort, DockHostResponse dockHostResponse) {
    if ((shipID & 0x3fffffff) == 0) return -4;
    int result = -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj != nullptr) {
        ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
        if (shipRw->GetDockInUse() != 0) {                                   // Ship byte +0x98
            shipRw->RequestReturned(REQUEST_EVENT_DOCK, (int)dockHostResponse, dockPort);
            result = 0;
        }

        EQInfo dockEquip;
        memset(&dockEquip, 0, sizeof(dockEquip));
        dockEquip.type = EQINFO_TYPE_DOCKING_LIGHTS;
        dockEquip.equipID = (dockHostResponse == DOCK_HOST_RESPONSE_PROCEED || dockHostResponse == DOCK_HOST_RESPONSE_BUSY) ? 1 : 0; // a byte in retail
        ActivateEquipment(shipID, &dockEquip);                          // result ignored

        if (dockHostResponse == DOCK_HOST_RESPONSE_BUSY) return result;

        CObject* const raw = obj->GetCObject();
        if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP)) {
            CShip* const cship = static_cast<CShip*>(raw);
            for (std::vector<ObjRWWatcher>::const_iterator entry = cship->GetFollowFollowerSlots().begin();
                 entry != cship->GetFollowFollowerSlots().end(); ++entry) {
                IObjRW* const follower = entry->Get();
                if (follower == nullptr) continue;
                IBehaviorManager* const manager = GetBehaviorManager(follower);
                if (manager == nullptr) continue;
                CSrvGameObject* const target = Server_LookupLiveObject(targetID);
                if (target == nullptr) continue;

                // LAB_062d3f90's case 5 reads [+0] / [+4] & 0x120 / [+8] / byte [+0xc].
                BehaviorDockRequestEvent block;
                memset(&block, 0, sizeof(block));
                block.shipID = shipID;
                block.targetID = targetID;
                target->GetType(block.targetType);
                block.hasPort = (dockPort != -1) ? 1 : 0;
                BehaviorManagerEvent event;
                event.type = BehaviorManagerEvent::EVENT_DOCK_REQUEST;
                event.data = &block;
                manager->OnEvent(&event);
            }
        }
    }
    if (dockHostResponse == DOCK_HOST_RESPONSE_BUSY) return result;

    CSrvGameObject* const host = Server_LookupLiveObject(targetID);
    if (host == nullptr) return -3;
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (dockPort >= 0)
        hostEq->QueueDockRequest(dockPort, shipID);                  // FUN_06ce7880
    else
        hostEq->DequeueDockRequest(dockPort, shipID);                // FUN_06ce78d0
    return 0;
}

// SpaceObj::InstantDock -- retail .text:06cfa8d0 (ordinal 0x1a8d0, cdecl). Past the mask
// checks it always returns -2. The Ship cast is not tested and Server_FindLiveObject's
// result is ignored. The owning system is not null-tested on either call (null for an
// in-transit host; retail dereferences it the same way). The docking-sphere index is
// unchecked; types 3/4/5 (moor_small/medium/large) are moors, everything else lands.
SERVER_API int __cdecl InstantDock(const unsigned int& shipID, const unsigned int& targetID,
                                    int dockPort) {
    if ((shipID & 0x3fffffff) == 0 || (targetID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return -2;

    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    CSrvGameObject* host = nullptr;
    CStarSystem* owner = nullptr;
    Server_FindLiveObject(targetID, host, owner);
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (hostEq == nullptr) return -2;

    unsigned int const flags = hostEq->GetTypeBits();
    if (flags == (flags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE))) {
        owner->CompleteDock(shipRw, hostEq);                            // FUN_06d0c970
        return -2;
    }

    CEqObj* const hostCeq = hostEq->Ceqobj();
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(hostCeq->GetArchetype());
    unsigned int const kind = arch->m_DockingSpheres[dockPort].type;
    bool const land = !(kind == TERM_MOOR_SMALL || kind == TERM_MOOR_MEDIUM || kind == TERM_MOOR_LARGE);
    owner->QueueDock(shipRw, hostEq, &hostCeq->GetDockTarget(), &land); // FUN_06d0d370
    return -2;
}

// SpaceObj::FormationResponse -- retail .text:06cfa9f0 (cdecl). The Ship cast is not
// tested. RequestReturned is FUN_06d01e80.
SERVER_API int __cdecl FormationResponse(const unsigned int& objID, FormationRtype responseType) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_FORMATION, (int)responseType, 0);
    return 0;
}

// SpaceObj::LaneResponse -- retail .text:06cfaa50 (cdecl). FormationResponse with
// REQUEST_EVENT_TRADELANE; the response is a DockHostResponse.
SERVER_API int __cdecl LaneResponse(const unsigned int& objID, int laneParam) {
    if ((objID & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_TRADELANE, laneParam, 0);
    return 0;
}

// SpaceObj::GetRelativeHealth -- retail .text:06cfaab0 (FUN_06d00670 lookup), IObjInspect slot 16
// (+0x40). Retail tests the id against 0 unmasked.
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& objIDRef, float& outRatio) {
    outRatio = 0.0f;
    if (objIDRef == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetStatus(outRatio);
    return 0;
}

// SpaceObj::SetRelativeHealth -- retail .text:06cfaaf0 (cdecl). The range tests reject
// NaN as well (unordered compares). The id test is unmasked. vtable +0x1ac.
SERVER_API int __cdecl SetRelativeHealth(const unsigned int& objIDRef, float ratio) {
    if (!(ratio >= 0.0f)) return -4;
    if (!(ratio <= 1.0f)) return -4;
    if (objIDRef == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    obj->SetRelativeHealth(ratio);
    return 0;
}

// SpaceObj::GetHealth -- retail .text:06cfab50 (FUN_06d00670 lookup). One IObjInspect slot 15
// (+0x3c) call fills both outs.
SERVER_API int __cdecl GetHealth(const unsigned int& objIDRef, float& outCurrent, float& outMax) {
    outCurrent = 0.0f; outMax = 0.0f;
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetStatus(outCurrent, outMax);
    return 0;
}

// SpaceObj::GetShieldHealth -- retail 0x1abb0 (FUN_06d00670 lookup). One IObjInspect
// slot 17 (+0x44) call fills all three outs.
SERVER_API int __cdecl GetShieldHealth(const unsigned int& objIDRef, float& outCurrent,
                                        float& outMax, bool& outActive) {
    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetShieldStatus(outCurrent, outMax, outActive);
    return 0;
}

// SpaceObj::GetTradelaneNextAndPrev -- retail 0x1ac00 (FUN_06d00670 lookup). Solars only
// ((m_ObjectClass & 0x303) == 0x303).
SERVER_API int __cdecl GetTradelaneNextAndPrev(const unsigned int& objIDRef,
                                                unsigned int& outNext, unsigned int& outPrev) {

    if ((objIDRef & 0x3fffffff) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    outNext = cs->GetNextTradeRing();   // CSolar+0x1dc
    outPrev = cs->GetPrevTradeRing();   // CSolar+0x1d8
    return 0;
}

// SpaceObj::LightFuse -- retail .text:06cfac70 (cdecl). The id test is unmasked.
// LightFuse is EqObj's vtable +0x1e4, called on the looked-up wrapper without
// re-narrowing.
SERVER_API int __cdecl LightFuse(const unsigned int& objIDRef, const char* fuseName, float delay) {
    if (objIDRef == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    IDString fuseID;
    fuseID.m_ID = CreateID(fuseName);
    bool const lit = static_cast< ::CSrvEqObj*>(obj)->LightFuse(0, fuseID, SUBOBJ_ID_NONE,
                                                              delay, -1.0f);
    return lit ? 0 : -4;
}

} // namespace SpaceObj
} // namespace pub

// CDeadReckonedVector -- declared once, in DeadReckonedVector.h. Server.dll's own copies of its
// members (copy ctor .text:06ce2020, operator= 06ce2180, CalcError 06ce1f40, GetSample
// 06ce1f70, NormalizeProjectedPosition 06ce1f80, NormalizeTrackedPosition 06ce1fd0, ??_7
// .rdata:06d64f10) are the header's inline bodies; this module defines nothing for it.

// CRemotePhysicsSimulation -- declared once in Pub.h; the class is Common.dll's.
// The eight members retail emits into every module (copy ctor ord 8, operator= ord 27,
// CalcPositionError 70, GetLatestUpdate 200, GetSample 258, GetSampleCount 259,
// GetSimulationTime 273, SetLogging 420, Server's own ??_7 ord 38) are inline in that header
// (SHARED_INLINE_API; Server's copies .text:06ce2380 .. 06ce29b0). The seven Common-only
// members resolve through Common.lib, as retail Server.dll imports them; their only bodies
// are in src/Game/Common/Physics/RemotePhysics.cpp. Do not add a body for any of them to this file.

// OwnerList<pub::SpaceObj::CargoDesc> -- the template's members are defined in
// Pub.h. This explicit instantiation makes Server.dll export the members retail's
// Server.dll exports: ??0 (ord 2), copy ??0 (ord 1), ??1 (ord 18), ??4 (ord 23), ??_7 (ord
// 34, .rdata:06d64f24) and free (ord 483). ??_7 is the one retail export this cannot emit.
OWNERLIST_CARGODESC_EXPORTS

// CMD5Hash, IClient, IServerImpl, CDeadReckonedVector, pub::AI::ContentCallback: their
// Server.dll exports come from the declarations themselves (MD5HASH_API, RPC_ICLIENT_API,
// SERVER_API, SHARED_INLINE_API), the way retail's headers produced them. No linker
// /EXPORT aliases.
