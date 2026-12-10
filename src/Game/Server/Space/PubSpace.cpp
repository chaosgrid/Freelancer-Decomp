// The pub::SpaceObj exports: creating ships, solars and loot, destroying objects, invincibility,
// location, motion, mass and radius queries, impulses, comms, cargo and equipment, docking and
// jump targets. Also the COwnerList<CargoDesc> export instantiation.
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
#include "X86Math/X86Math.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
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

// Dock / InstantDock / Launch / FormationResponse / LaneResponse follow the lookup with a
// dynamic cast to the ship class.

// Variables local to this file.
namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const PUB_SPACE_SOURCE = "E:\\FL\\Scratch\\Source\\Server\\space\\pubSpace.cpp";

    // The two file-static trees, written by pub::SpaceObj::Create, erased by
    // pub::SpaceObj::Destroy, and referenced nowhere else:
    //   g_SpaceObjCreatedShips -- the ship ids Create made.
    //   g_SpaceObjShipControllers -- ship id -> the ShipInfo's ControllerID; Create inserts
    //     {id, 0} and then stores the controller id into the mapped dword.
    std::set<unsigned int> g_SpaceObjCreatedShips;

    std::map<unsigned int, unsigned int> g_SpaceObjShipControllers;
} // namespace

namespace pub {
namespace SpaceObj {

// Builds a CShipCreateRequest from the ShipInfo and hands it to CStarSystem::CreateShip
// (return value unused). A ship archetype that does not exist gives -1 and no ship; an
// unknown loadout is left out. The id is FLIDMaker::AllocateObjectID; a zero id leaves the
// result at -1.
// Retail: 0x06cf7c90
SERVER_API int __cdecl Create(unsigned int& outID, const SpaceObj::ShipInfo& info) {
    FLIDMaker* const idMaker = FLIDMaker::GetInstance();
    if (idMaker == nullptr) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              PUB_SPACE_SOURCE, 0x3f,
              "Failed to grab instance of global ID maker.\n");
        return -1;
    }
    int result = -1;
    CStarSystem* const system = SysDB_LookupSystem(info.SystemID);
    if (system == nullptr) return result;

    CShipCreateRequest request;
    request.EquipStateData = nullptr;
    request.MarkPlayerID = 0;
    request.CostumeBody = info.CostumeBody;
    request.CostumeHead = info.CostumeHead;
    request.CostumeRightHand = info.CostumeRightHand;
    request.CostumeLeftHand = info.CostumeLeftHand;
    request.CostumeAccessoryCount = info.CostumeAccessoryCount;
    for (int index = 0; index < request.CostumeAccessoryCount; ++index)
        request.CostumeAccessory[index] = info.CostumeAccessory[index];
    request.ReputationRank = info.ReputationRank;
    request.VoiceID = info.VoiceID;
    request.VibeGroupID = info.VibeGroupID;
    request.GroupNameID = info.GroupNameID;
    request.ArchetypeNickname = info.ShipArchID;
    request.Position = info.Position;
    Quaternion shipOrient;
    Server_MatrixToQuat(shipOrient, info.Orientation);
    request.Orientation = shipOrient;
    request.Velocity = info.Velocity;
    request.AngularVelocity = info.AngularVelocity;
    request.DockingBaseID = info.DockingBaseID;
    request.LoadoutID = info.LoadoutID;
    request.Throttle = 0.0f;
    request.OwnerPlayer = 0;
    request.HitPts = info.HitPts;
    request.MarkPlayerID = info.MarkPlayerID;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(info.ShipArchID);
    if (shipArch == nullptr) {
        // A ship whose archetype does not exist is not created.
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship archetype 0x%08x does not exist; the ship is not created\n",
              PUB_SPACE_SOURCE, __LINE__, info.ShipArchID);
        return result;
    }
    shipArch->GetUndamagedCollisionGroupList(request.CollisionGroups);

    SubObjectID::EquipIDMaker equipIDs;
    if (info.LoadoutID != 0) {
        Loadout::Map const* const loadoutMap = Loadout::Get(info.LoadoutID);
        if (loadoutMap == nullptr) {
            // An unknown loadout is left out: the ship is created as one with no loadout.
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Loadout 0x%08x of a ship of archetype 0x%08x does not "
                  "exist; the ship is created without it\n",
                  PUB_SPACE_SOURCE, __LINE__, info.LoadoutID,
                  info.ShipArchID);
            request.LoadoutID = 0;
        } else {
            equipIDs = loadoutMap->IDMaker;
        }
    }
    SpaceObj_BuildTransportLoadout(shipArch, &equipIDs, &info.Cargo, &request.Equipment);
    request.EquipIDs = equipIDs;

    if (!Server_ControllerExists(info.ControllerID)) {
        result = -4;
    } else {
        request.ObjID = idMaker->AllocateObjectID();
        system->CreateShip(request);
        unsigned int const id = request.ObjID;
        if ((id & FLIDMaker::ID_VALUE_MASK) != 0) {
            outID = id;
            g_SpaceObjCreatedShips.insert(outID);
            result = 0;
            std::pair<std::map<unsigned int, unsigned int>::iterator, bool> const inserted =
                g_SpaceObjShipControllers.insert(
                    std::pair<unsigned int const, unsigned int>(id, 0u));
            inserted.first->second = info.ControllerID;
        }
    }
    return result;
}

// The system lookup fails before the request exists. The id is CreateID(nickname), written
// to outID before the archetype is touched. A solar archetype that does not exist and a null
// result of CStarSystem::CreateSolar give -1.
// Retail: 0x06cf80d0
SERVER_API int __cdecl CreateSolar(unsigned int& outID, const SpaceObj::SolarInfo& solarInfo) {
    CStarSystem* const system = SysDB_LookupSystem(solarInfo.SystemID);
    if (system == nullptr) return -4;

    CSolarCreateInfo request;
    request.NicknameSrc.Clear();
    request.MarkPlayerID = 0;
    int result;
    if (solarInfo.Nickname[0] == '\0') {
        result = -4;
    } else {
        unsigned int const id = CreateID(solarInfo.Nickname);
        outID = id;
        request.NicknameSrc.ID = id;
        request.ObjID = id;
        request.HitPts = solarInfo.HitPts;
        request.DockingBaseID = solarInfo.DockingBaseID;
        request.ArchetypeNickname = solarInfo.SolarArchID;
        request.CostumeBody = solarInfo.CostumeBody;
        request.CostumeHead = solarInfo.CostumeHead;
        request.CostumeRightHand = solarInfo.CostumeRightHand;
        request.CostumeLeftHand = solarInfo.CostumeLeftHand;
        request.CostumeAccessoryCount = solarInfo.CostumeAccessoryCount;
        for (int index = 0; index < request.CostumeAccessoryCount; ++index)
            request.CostumeAccessory[index] = solarInfo.CostumeAccessory[index];
        request.VoiceID = solarInfo.VoiceID;
        request.VibeGroupID = solarInfo.VibeGroupID;
        request.Position = solarInfo.Position;
        Quaternion solarOrient;
        Server_MatrixToQuat(solarOrient, solarInfo.Orientation);
        request.Orientation = solarOrient;
        request.LoadoutID = solarInfo.LoadoutID;
        Archetype::CSolarArchetype* const solarArch = Archetype::GetSolar(solarInfo.SolarArchID);
        if (solarArch == nullptr) {
            // A solar whose archetype does not exist is not created.
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Solar %s names archetype 0x%08x, which does not exist; "
                  "the solar is not created\n",
                  PUB_SPACE_SOURCE, __LINE__, solarInfo.Nickname, solarInfo.SolarArchID);
            return -1;
        }
        solarArch->GetUndamagedCollisionGroupList(request.CollisionGroups);
        request.MarkPlayerID = solarInfo.MarkPlayerID;
        request.VisitValue = solarInfo.VisitValue;
        request.Dynamic = 1;
        request.Destructible = 1;
        ::CSrvSolar* const created = system->CreateSolar(request);
        result = (created != nullptr) ? 0 : -1;
    }
    return result;
}

// One FLootRecord, handed to CStarSystem::CreateLoot in mode 4 with the LootInfo's
// OwnerObjID as the source object. Contents that are no equipment give -1, no id and no loot.
// Retail: 0x06cf84a0
SERVER_API int __cdecl CreateLoot(unsigned int& outID, const SpaceObj::LootInfo& lootInfo) {
    CStarSystem* const sys = SysDB_LookupSystem(lootInfo.SystemID);
    if (sys == nullptr) return -4;

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(lootInfo.EquipArchID);
    if (contents == nullptr) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Loot contents 0x%08x are no equipment; the loot is not created\n",
              PUB_SPACE_SOURCE, __LINE__, lootInfo.EquipArchID);
        return -1;
    }

    FLootRecord record = {};
    record.CanAITractor = 1;
    record.Mission = 0;

    // outID is written before the record is filled. No null test on the id maker.
    unsigned int const lootID = FLIDMaker::GetInstance()->AllocateObjectID();
    outID = lootID;
    record.ID = lootID;

    record.ContentsArch = contents;
    record.ContentsHitPts = contents->HitPts;
    record.Count = (int)lootInfo.Units;

    // The crate is the contents' loot appearance.
    Archetype::CEquipmentArchetype* const appearance = contents->GetLootAppearance();
    record.Arch = appearance;
    record.HitPts = (float)((double)appearance->HitPts *
                                       (double)lootInfo.HitPtsScale);

    record.NameID = lootInfo.NameID;
    record.Velocity = lootInfo.Velocity;
    record.Position = lootInfo.Position;
    record.Orientation = lootInfo.Orientation;
    record.AngularVelocity = lootInfo.AngularVelocity;
    record.CanAITractor = lootInfo.CanAITractor;
    record.Mission = lootInfo.Mission;
    record.MarkForPlayer = lootInfo.MarkForPlayer;

    sys->CreateLoot(lootInfo.OwnerObjID, 4, &record, 1);
    return 0;
}

// An in-transit object (no system) goes to Server_DestroyInTransit and still returns -2.
// Both tree erases run on both paths.
// Retail: 0x06cf85f0
SERVER_API int __cdecl Destroy(unsigned int objID, DestroyType destroyType) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    int result = -2;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system))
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

// objID is tested against 0 as a whole dword, not masked. An in-transit object (null
// system) returns -2. The original leaves the record's two pad bytes unset; here they are
// zero.
// Retail: 0x06cf8700
SERVER_API int __cdecl SetInvincible(unsigned int objID, bool invincible, bool playerCanDamage, float duration) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;

    Invincibility cmd;
    cmd.Type = INVINCIBILITY_SCRIPT;
    if (invincible) {
        cmd.Protect = true;
        cmd.FromPlayers = !playerCanDamage;
        cmd.MaxHPLoss = duration;
    } else {
        cmd.Protect = false;
        cmd.FromPlayers = false;
        cmd.MaxHPLoss = 1.0f;
    }
    obj->SetInvincible(cmd);
    return 0;
}

// As SetInvincible but with no branch and fromPlayers not inverted. Pad bytes zero, as in
// SetInvincible.
// Retail: 0x06cf87f0
SERVER_API int __cdecl SetInvincible2(unsigned int objID, unsigned char invincible, unsigned char fromPlayers, float duration) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;

    Invincibility cmd;
    cmd.Type = INVINCIBILITY_SCRIPT;
    cmd.Protect = invincible;
    cmd.FromPlayers = fromPlayers;
    cmd.MaxHPLoss = duration;
    obj->SetInvincible(cmd);
    return 0;
}

// The liveness half of Server_LookupLiveObject is the point; a plain lookup hit is not
// enough.
// Retail: 0x06cf8870
SERVER_API int __cdecl ExistsAndAlive(unsigned int objID) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -2;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    return 0;
}

// Live lookup; the id test is unmasked.
// Retail: 0x06cf88a0
SERVER_API int __cdecl GetInvincible(unsigned int objID, unsigned char& outFromPlayers,
                                     unsigned char& outProtect, float& outMaxHPLoss) {
    if (objID == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) return -2;
    outFromPlayers = obj->GetInvincibleFlag();
    outProtect = obj->IsInvincible();
    outMaxHPLoss = obj->GetMaxHPLoss();
    return 0;
}

// A DamageList with DamageCause::DRAIN_SHIELDS, filled by CSrvEqObj::DrainShields (a -1.0f
// entry per shield) and applied by ApplyDamageList on the object the lookup returned,
// without re-narrowing after the class test.
// Retail: 0x06cf8930
SERVER_API int __cdecl DrainShields(unsigned int objID) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return -1;
    DamageList damage;
    damage.Cause = DamageCause::DRAIN_SHIELDS;
    static_cast< ::CSrvEqObj*>(obj)->DrainShields(damage);
    obj->ApplyDamageList(damage);
    return 0;
}

// Live lookup. The orientation is the rotation of GetTransform.
// Retail: 0x06cf8a80
SERVER_API int __cdecl GetLocation(unsigned int objID, Vector& outPos, Matrix& outOrient) {
    outPos.x = 0.0f; outPos.y = 0.0f; outPos.z = 0.0f;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    outPos = obj->GetPosition();
    outOrient = obj->GetTransform().rotation;
    return 0;
}

// Live lookup.
// Retail: 0x06cf8b20
SERVER_API int __cdecl GetMotion(unsigned int objID, Vector& outLinear, Vector& outAngular) {

    outLinear.x = 0; outLinear.y = 0; outLinear.z = 0;
    outAngular.x = 0; outAngular.y = 0; outAngular.z = 0;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    outLinear = obj->GetVelocity();
    outAngular = obj->GetAngularVelocity();
    return 0;
}

// Live lookup. CEqObj only. outRep is written only on success; Content callers preset it
// (often -1) and rely on that.
// Retail: 0x06cf8ba0
SERVER_API int __cdecl GetRep(unsigned int objID, int& outRep) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outRep = (int)static_cast<CEqObj*>(raw)->GetVibe();
    return 0;
}

// Echoes the vibe back when Vibe::Verify passes.
// Retail: 0x06cf8c00
SERVER_API int __cdecl GetSolarRep(unsigned int vibeID, int& outRep) {
    bool valid = GlobalReputation::Vibe::Verify(vibeID);
    if (valid) {
        outRep = (int)vibeID;
        return 0;
    }
    return -2;
}

// Live lookup. CEqObj only; the id is the archetype's nickname id; the archetype is not
// null-tested.
// Retail: 0x06cf8c30
SERVER_API int __cdecl GetSolarArchetypeID(unsigned int objID, unsigned int& outArchID) {
    outArchID = 0;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -1;
    outArchID = raw->GetArchetype()->GetID();
    return 0;
}

// Archetype::GetSolar, the nickname string, a bounded copy as SafeStrcpy does.
// Retail: 0x06cf8ca0
SERVER_API int __cdecl GetSolarArchetypeNickname(char* outName, int maxLen, unsigned int archID) {
    if (!outName || maxLen <= 0) return -4;
    Archetype::CSolarArchetype* solar = Archetype::GetSolar(archID);
    if (!solar) return -2;
    const char* nick = solar->Nickname.GetString();
    if (!nick) return -2;
    int len = 0;
    while (nick[len] != '\0') len++;
    if (len < maxLen) {
        for (int i = 0; i <= len; i++) outName[i] = nick[i];
        return 0;
    }
    return -1;
}

// Live lookup. Solars only (through Cobject()); the id test is unmasked. The parent
// nickname id is the object id, so a second live lookup doubles as the existence check.
// Retail: 0x06cf8d00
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
    CSrvGameObject* const parentObj = Server_LookupLiveObject(parent.ID);
    if (parentObj == nullptr) return -3;
    outParentID = parentObj->GetID();
    return 0;
}

// outType is zeroed before the id test, so every failure path returns it zeroed.
// Retail: 0x06cf8da0
SERVER_API int __cdecl GetType(unsigned int objID, unsigned int& outType) {
    outType = 0;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return -2;
    // Csimple() is the CSimple class guard.
    CSimple* cs = obj->Csimple();
    if (cs == nullptr) return 0;
    outType = cs->GetType();
    return 0;
}

// The id is the system's nickname id; an in-transit object reports 0 and returns 0.
// Retail: 0x06cf8e00
SERVER_API int __cdecl GetSystem(unsigned int objID, unsigned int& outSystemID) {
    outSystemID = 0;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindLiveObject(objID, obj, system)) return -2;
    if (system == nullptr) {
        outSystemID = 0;
        return 0;
    }
    outSystemID = system->GetSystemInfo()->NicknameID;
    return 0;
}

// Live lookup. GetIndex is the engine instance handle passed to HardpointPosition.
// Retail: 0x06cf8e70
SERVER_API int __cdecl GetHardpoint(const unsigned int& objIDRef, const char* hpName,
                                     Vector* outPos, Matrix* outOrient) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    bool ok = HardpointPosition(obj->GetIndex(), hpName, outPos, outOrient);
    return ok ? 0 : -3;
}

// Live lookup. One GetPhysicalRadius call fills radius and centre.
// Retail: 0x06cf8ed0
SERVER_API int __cdecl GetRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter) {
    outRadius = 0.0f;
    outCenter.x = 0; outCenter.y = 0; outCenter.z = 0;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetPhysicalRadius(outRadius, outCenter);
    return 0;
}

// Live lookup. "Burn radius" is GetAtmosphereRange.
// Retail: 0x06cf8f60
SERVER_API int __cdecl GetBurnRadius(const unsigned int& objIDRef, float& outRadius, Vector& outCenter) {
    outRadius = 0.0f;
    outCenter.x = 0; outCenter.y = 0; outCenter.z = 0;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    outCenter = obj->GetPosition();
    obj->GetAtmosphereRange(outRadius);
    return 0;
}

// Live lookup.
// Retail: 0x06cf9000
SERVER_API int __cdecl GetMass(const unsigned int& objIDRef, float& outMass) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    outMass = obj->GetMass();
    return 0;
}

// Live lookup. The centre of mass is CObject::GetCenterOfMass, not the IObjInspect one.
// outCenter is written only on success; the -4 and -2 returns leave the caller's value as
// it is, as in the original.
// Retail: 0x06cf9040
SERVER_API int __cdecl GetCenterOfMass(const unsigned int& objIDRef, Vector& outCenter) {

    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    // The original calls through the CObject even when the class check zeroed it (a null
    // dereference); here -2 is returned instead, without writing outCenter
    // (retail_bugs_fixed.md).
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return -2;
    outCenter = cobj->GetCenterOfMass();
    return 0;
}

// The PhySys call is gated on the physics body (BodyPtr); returns 0 either way.
// Retail: 0x06cf90b0
SERVER_API int __cdecl AddImpulse(const unsigned int& objIDRef, const Vector& impulse, const Vector& point) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    CObject* cobj = obj->Cobj();
    if (cobj == nullptr) return 0;
    if (cobj->BodyPtr != nullptr) {
        PhySys::AddImpulseAtPoint(cobj, impulse, point);
    }
    return 0;
}

// Live lookup. Ships only; CShip::GetTarget, then the target's GetID. The original calls
// CShip::GetTarget on the zeroed narrowing for a non-ship (a null dereference); here -1 is
// returned instead.
// Retail: 0x06cf9120
SERVER_API int __cdecl GetTarget(const unsigned int& objIDRef, unsigned int& outTargetID) {
    outTargetID = 0;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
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

// The id test is unmasked. A plain lookup (Server_FindObject) miss is -2; then
// Server_LookupLiveObject, whose reject of a destroyed object is -3; a non-CEqObj keeps
// the initial -4.
// Retail: 0x06cf91a0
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
    outVoiceID = static_cast<CEqObj*>(raw)->VoiceID;
    return 0;
}

// The system comes from the target, else from the sender (it is the system that is kept
// and tested, not the object). A CEqObj sender supplies the default voice and costume,
// and whenever that branch is taken captionIDs is zeroed.
// Retail: 0x06cf9230
SERVER_API int __cdecl SendComm(unsigned int senderID, unsigned int targetID,
                                 unsigned int voiceID, const Costume* costume,
                                 unsigned int captionIDs, unsigned int* textIDs,
                                 int textCount, unsigned int permutationIDs,
                                 float duration, bool interrupt) {
    if (textIDs == nullptr) return -4;
    if (textCount <= 0) return -4;                                       // signed

    CSrvGameObject* lookupObj = nullptr;
    CStarSystem* system = nullptr;
    if ((targetID & FLIDMaker::ID_VALUE_MASK) != 0) {
        if (!Server_FindObject(targetID, lookupObj, system))
            system = nullptr;
    }
    if (system == nullptr) {
        if ((senderID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
        if (!Server_FindObject(senderID, lookupObj, system))
            system = nullptr;
        if (system == nullptr) return -4;
    }

    unsigned int voice = voiceID;
    const Costume* cost = costume;
    unsigned int captionIDsCopy = captionIDs;
    if ((senderID & FLIDMaker::ID_VALUE_MASK) != 0) {
        CBase* const senderBase = Server_LookupLiveObject(senderID);
        if (senderBase != nullptr) {
            CObject* const cobj = senderBase->Cobject();
            if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) {
                CEqObj* const eq = static_cast<CEqObj*>(cobj);
                if (voice == 0)
                    voice = eq->VoiceID;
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

// No id guard: a failed lookup returns -2. JettisonCargo; 0 on success, -3 when it reports
// -2. The plain lookup, as in the original: an object destroyed earlier in the same update
// is still found.
// Retail: 0x06cf9390
SERVER_API int __cdecl JettisonEquipment(const unsigned int& objID,
                                          const unsigned short& equipID, const int& quantity) {
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return -2;
    int const result = obj->JettisonCargo(equipID, quantity, 0);
    return (result != -2) ? 0 : -3;
}

// SpaceObj::Dock calls SpaceObj::ActivateEquipment, which is defined further down this
// file; forward-declare it so the call order matches the original.
SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo);

// EQINFO_TYPE_CRUISE = ToggleCruise, EQINFO_TYPE_SCAN_CARGO = ScanCargo,
// EQINFO_TYPE_CLOAK = the first cloak, EQINFO_TYPE_DOCKING_LIGHTS = every docking light.
// The EquipmentRtype names are this code's own; the values (-5/-2/-1/0) are the
// original's.
// Retail: 0x06cf93f0
SERVER_API EquipmentRtype __cdecl ActivateEquipment(const unsigned int& objIDRef, EQInfo* eqInfo) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return EQUIPMENT_RTYPE_BAD_TYPE;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(objIDRef, obj, system))                     // system out unused
        return EQUIPMENT_RTYPE_INVALID;
    if (obj == nullptr) return EQUIPMENT_RTYPE_INVALID;

    switch (eqInfo->Type) {                                             // unsigned > 3 -> -1
    case EQINFO_TYPE_CRUISE:
        if (eqInfo->Count != 1) return EQUIPMENT_RTYPE_INVALID;
        return obj->ToggleCruise(true, true, 0) != 0 ? EQUIPMENT_RTYPE_BAD_TYPE
                                                 : EQUIPMENT_RTYPE_OK;
    case EQINFO_TYPE_SCAN_CARGO: {
        if (eqInfo->TargetObjID == 0) return EQUIPMENT_RTYPE_INVALID;
        CSrvGameObject* const other = Server_LookupLiveObject(eqInfo->TargetObjID);
        if (other == nullptr) return EQUIPMENT_RTYPE_BAD_TYPE;
        EquipDescVector& cargo = *reinterpret_cast<EquipDescVector*>(eqInfo->CargoOut);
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
        obj->ToggleItem(&subObjID, (unsigned char)eqInfo->EquipID != 0, 0);
        return EQUIPMENT_RTYPE_OK;
    }
    case EQINFO_TYPE_DOCKING_LIGHTS: {
        CObject* const raw = obj->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
            return EQUIPMENT_RTYPE_INVALID;
        CEqObj* const ceq = static_cast<CEqObj*>(raw);
        EquipTraverser walk(EQUIP_TYPE_LIGHT);
        CEquip* light = ceq->GetEquipManager().Traverse(walk);
        while (light != nullptr) {
            if (static_cast<CELightEquip*>(light)->LightArch()->DockingLight) {
                unsigned short const subObjID = light->GetID();
                obj->ToggleItem(&subObjID, (unsigned char)eqInfo->EquipID != 0, 0);
            }
            light = ceq->GetEquipManager().Traverse(walk);
        }
        return EQUIPMENT_RTYPE_OK;
    }
    default:
        return EQUIPMENT_RTYPE_INVALID;
    }
}

// A lookup miss and a non-CEqObj both return -2.
// Retail: 0x06cf95f0
SERVER_API int __cdecl EnumerateCargo(const unsigned int& objID, CCargoEnumerator& enumerator) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return -2;
    CEqObj* const ceq = static_cast<CEqObj*>(raw);

    // NotifyCargo is fed straight from the CECargo: its good id, count and id. An item
    // whose Arch2Good is 0 is skipped, and the walk never stops early (NotifyCargo returns
    // void).
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* item = ceq->GetEquipManager().Traverse(walk);
    while (item != nullptr) {
        unsigned int const goodID = Arch2Good(item->EquipArch()->GetID());
        if (goodID != 0) {
            enumerator.NotifyCargo(goodID, static_cast<CECargo*>(item)->GetCount(), item->GetID());
        }
        item = ceq->GetEquipManager().Traverse(walk);
    }
    return 0;
}

// HoldSize minus GetCargoHoldRemaining, unrounded, then truncated. The CShip narrowing is
// not null-tested before its archetype is read, as in the original.
// Retail: 0x06cf96d0
SERVER_API int __cdecl GetCargoSpaceOccupied(const unsigned int& objIDRef, unsigned int& outOccupied) {
    outOccupied = 0;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->Cobj();
    CShip* const shipObj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const arch = (Archetype::CShipArchetype const*)shipObj->GetArchetype();
    double const remaining = shipObj->GetCargoHoldRemaining();
    outOccupied = (unsigned int)(long long)(arch->HoldSize - remaining);
    return 0;
}

// Ships only. No scanner returns -2 like a failed lookup; a destroyed scanner returns -3;
// outs untouched on both.
SERVER_API int __cdecl GetScannerRange(unsigned int objID, int& radarRange, int& cargoScanRange) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SHIP))
        return -1;
    CShip* const cs = static_cast<CShip*>(raw);
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(cs->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr) return -2;
    // CEquip::IsDestroyed, not IsFunctioning.
    if (scanner->IsDestroyed()) return -3;
    radarRange = (int)(long)scanner->GetRadarRange();
    cargoScanRange = (int)(long)scanner->GetCargoScanRange();
    return 0;
}

// Planets and suns only (CSolar).
// Retail: 0x06cf9800
SERVER_API int __cdecl GetAtmosphereRange(const unsigned int& objID, float& outRange) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR)) {
        outRange = 0.0f;
        return 0;
    }
    CSolar* const cs = static_cast<CSolar*>(raw);
    float atmo = cs->GetAtmosphereRange();
    outRange = atmo;
    // A positive range is reported minus the object's radius.
    if (atmo > 0.0f) {
        outRange = atmo - cs->GetRadius();
    }
    return 0;
}

// Live lookup. CEqObj only; prefers GetDockTarget and falls back to GetBase.
// Retail: 0x06cf9880
SERVER_API int __cdecl GetDockingTarget(const unsigned int& objIDRef, unsigned int& outTarget) {
    outTarget = 0;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) {
        outTarget = 0;
        return 0;
    }
    CEqObj* const ceq = static_cast<CEqObj*>(raw);
    unsigned int secondary = ceq->GetDockTarget();
    if ((secondary & FLIDMaker::ID_VALUE_MASK) != 0) {
        outTarget = secondary;
    } else {
        outTarget = ceq->GetBase();
    }
    return 0;
}

// A zero id returns -2, not -4. The archetype is not null-tested. One size test covers the
// original's null-begin and index tests on the docking-sphere vector. Name is the sphere's
// hardpoint string, Type its type.
// Retail: 0x06cf9900
SERVER_API int __cdecl GetTerminalInfo(const unsigned int& objIDRef, int index, TerminalInfo& outInfo) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const cobj = obj->GetCObject();
    if (cobj == nullptr || !IsObjectClass(cobj, CObject::CLASS_EQ_OBJ)) return -2;
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(cobj->GetArchetype());
    if ((unsigned int)index >= arch->DockingSpheres.size()) return -3;
    Archetype::CEqObjArchetype::DockingSphere const& sphere = arch->DockingSpheres[index];
    SafeStrcpy(outInfo.Name, 0x20, sphere.HardpointName.c_str());
    outInfo.Type = sphere.Type;
    return 0;
}

// Loot only; the good comes from CLoot::ContentsArch, not null-tested. A zero id returns
// -2.
// Retail: 0x06cf99a0
SERVER_API int __cdecl GetGoodID(const unsigned int& objIDRef, unsigned int& outGoodID) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_LOOT))
        return -1;
    CLoot* const cl = static_cast<CLoot*>(raw);
    outGoodID = Arch2Good(cl->ContentsArch()->GetID());
    return 0;
}

// Good2Arch with no entry guard; the out-param is written on failure too.
SERVER_API int __cdecl GetArchetypeID(const unsigned int& goodID, unsigned int& outArchID) {
    unsigned int arch = Good2Arch(goodID);
    outArchID = arch;
    return (arch != 0) ? 0 : -2;
}

// Solars only, whose type bits lie within the jump gate, airlock gate and jump hole bits.
// Retail: 0x06cf9a40
SERVER_API int __cdecl GetJumpTarget(const unsigned int& objIDRef, unsigned int& outTarget1, unsigned int& outTarget2) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    unsigned int otype = cs->GetType();
    if ((otype & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != otype) return -1;
    outTarget1 = cs->GetDestSystem();
    outTarget2 = cs->GetDestGate().ID;
    return 0;
}

// Deactivating an object whose type has OBJ_AIRLOCK_GATE set is a no-op returning 0. The
// owner system is used without a null test.
// Retail: 0x06cf9ac0
SERVER_API int __cdecl Activate(const unsigned int& objID, bool activate, int param) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* owner = nullptr;
    if (!Server_FindLiveObject(objID, obj, owner)) return -2;
    unsigned int flags;
    obj->GetType(flags);
    if (!activate && (flags & OBJ_AIRLOCK_GATE) != 0) return 0;
    return owner->ActivateObject(obj, activate, (unsigned int)param) ? 0 : -3;
}

// One ServerRequestSpaceScriptInfo (IClientArgs.h) handed to
// IClient::SendServerRequestSpaceScript for clientID (Content's Act_CallThorn passes the
// mission's player id). Neither the client interface nor the name is tested.
// Retail: 0x06cf9b40
SERVER_API int __cdecl RequestSpaceScript(const unsigned int& objIDRef, const Vector& pos,
                                          const int& cameraMode, unsigned int clientID, const char* scriptName) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    ServerRequestSpaceScriptInfo payload;
    payload.ObjectID = objIDRef;
    memcpy(&payload.PosXBits, &pos.x, sizeof(float));
    memcpy(&payload.PosYBits, &pos.y, sizeof(float));
    memcpy(&payload.PosZBits, &pos.z, sizeof(float));
    payload.CameraMode = (unsigned int)cameraMode;
    SafeStrcpy(payload.Name, (int)REQUEST_SPACE_SCRIPT_NAME_SIZE, scriptName);
    g_ClientInterface->SendServerRequestSpaceScript(clientID, payload);
    return 0;
}

// Negative or NaN radius/clearance -> -4. Each outer pass scans up to 0x400 objects within
// R (falling back to a scan with radius -1.0f over the planets when nothing is found),
// then tries up to 10 random offsets of radius R placed by selectionType; an offset
// collides when (distance - object radius) - clearance <= 0. After 10 collisions R doubles
// and the outer pass repeats. An invalid selectionType returns the current result (-4 on
// the first pass). x87 arithmetic is reproduced in double (53-bit precision control).
// Retail: 0x06cf9bd0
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
            float const noRadius = -1.0f;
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
            double const step = 3.0517578125e-05;                        // 2^-15
            double const twoPi = 6.2831854820251465;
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
                if ((id & FLIDMaker::ID_VALUE_MASK) != 0) {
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
                if ((id & FLIDMaker::ID_VALUE_MASK) != 0) {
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
                double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx); // the original's sum order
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

// Any hit in the radius scan means not empty. Otherwise a second scan (radius -1.0f, the
// planets) tests each live object's atmosphere range against the distance. An unknown
// system returns -1 with outEmpty true. x87 arithmetic is reproduced in double (53-bit
// precision control).
// Retail: 0x06cfa060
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
        system->ScanObjects(ids, 0x400, &pos, searchRadius, 0xffffffff);
    if (count1 == 0) {
        searchRadius = -1.0f;
        system = SysDB_LookupSystem(systemIDRef);                      // looked up again
        if (system != nullptr) {
            count2 = system->ScanObjects(ids, 0x400, &pos, searchRadius, OBJ_PLANET);
            for (unsigned int index = 0; index < count2; ++index) {
                Vector other;
                other = {0.0f, 0.0f, 0.0f};
                float otherRadius = 0.0f;
                unsigned int const id = ids[index];
                if ((id & FLIDMaker::ID_VALUE_MASK) != 0) {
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

// The arrival location comes from CSrvSolar::ChooseSystemArrivalLocation, called on
// whatever the gate object is. An in-transit ship goes through Server_TakeInTransit.
// Retail: 0x06cfa220
SERVER_API int __cdecl JumpIn(const unsigned int& shipID, const unsigned int& gateID) {
    if ((shipID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    if (!Server_FindLiveObject(shipID, shipObj, shipSystem))
        return -2;
    CSrvGameObject* gateObj = nullptr;
    CStarSystem* gateSystem = nullptr;
    if (!Server_FindLiveObject(gateID, gateObj, gateSystem))
        return -3;

    PhySys::CreateParms parms;
    if (shipSystem == nullptr)
        Server_TakeInTransit(shipObj, parms);
    else if (gateSystem != shipSystem)
        shipSystem->RemoveShip(shipObj, &parms);

    Vector pos;
    Matrix orient;
    static_cast<CSrvSolar*>(gateObj)->ChooseSystemArrivalLocation(shipObj, pos, orient);
    if (gateSystem != shipSystem)
        gateSystem->AddShip(shipObj, &parms, pos, orient);
    gateSystem->ArriveShip(shipObj, gateObj, pos, orient);
    return 0;
}

// A zero system id parks the object in transit (Server_PushInTransit). Within the same
// system the raw CObject (under the CLASS_OBJECT test, not null-tested after) is moved
// with BeamObject. Otherwise it is added to the target system and a CShip gets
// SetControlExclusion(0). Always returns 0 past the lookup.
// Retail: 0x06cfa370
SERVER_API int __cdecl Relocate(const unsigned int& objID, const unsigned int& systemID,
                                 const Vector& pos, const Matrix& orient) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = nullptr;
    CStarSystem* ownSystem = nullptr;
    if (!Server_FindLiveObject(objID, obj, ownSystem))
        return -2;

    CStarSystem* targetSystem = nullptr;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) != 0)
        targetSystem = SysDB_LookupSystem(systemID);

    PhySys::CreateParms parms;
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

// Neither cast is tested. Across systems the ship is moved to the dock's system at the
// origin with an identity orientation before CStarSystem::Launch.
// Retail: 0x06cfa520
SERVER_API int __cdecl Launch(const unsigned int& launchObjID, const unsigned int& dockObjID,
                               int launchType) {
    if ((launchObjID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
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
        launchSystem->RemoveShip(shipRw, &parms);
        Vector pos;
        pos = {0.0f, 0.0f, 0.0f};
        Matrix const orient(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
        dockSystem->AddShip(shipRw, &parms, pos, orient);
    }
    dockSystem->Launch(shipRw, dockEq, launchType);
    return 0;
}

// No mask check, and a failed lookup returns 0 (not -4/-2); otherwise the result of
// IObjAffect::RequestEvent.
// Retail: 0x06cfa6b0
SERVER_API int __cdecl DockRequest(const unsigned int& objID, const unsigned int& targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(objID);
    if (!obj) return 0;
    // The third argument is the address of four zero bytes.
    static unsigned const zeroSecondID = 0;
    return obj->RequestEvent(REQUEST_EVENT_DOCK, &targetID, &zeroSecondID, 1, nullptr);
}

// A failed ship lookup still falls through to the host part; an object that is no ship
// skips the request answer. For a CShip, every follower watcher with a behaviour manager
// gets EVENT_DOCK_REQUEST while the target resolves. A host that is no CSrvEqObj (loot,
// a munition, an asteroid) has no dock queue: the request is refused with -3.
// DequeueDockRequest's bool is ignored. The original writes only EQInfo's Type and the
// EquipID byte; here the rest is zero.
// Retail: 0x06cfa6e0
SERVER_API int __cdecl Dock(const unsigned int& shipID, const unsigned int& targetID,
                             int dockPort, DockHostResponse dockHostResponse) {
    if ((shipID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    int result = -2;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj != nullptr) {
        ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
        if (shipRw != nullptr && shipRw->GetDockInUse() != 0) {
            shipRw->RequestReturned(REQUEST_EVENT_DOCK, (int)dockHostResponse, dockPort);
            result = 0;
        }

        EQInfo dockEquip;
        memset(&dockEquip, 0, sizeof(dockEquip));
        dockEquip.Type = EQINFO_TYPE_DOCKING_LIGHTS;
        // A byte in the original.
        dockEquip.EquipID = (dockHostResponse == DOCK_HOST_RESPONSE_PROCEED || dockHostResponse == DOCK_HOST_RESPONSE_BUSY) ? 1 : 0;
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

                // The behaviour manager reads the ship id, the target id, the target's type
                // bits & 0x120 and the port flag.
                BehaviorDockRequestEvent block;
                memset(&block, 0, sizeof(block));
                block.ShipID = shipID;
                block.TargetID = targetID;
                target->GetType(block.TargetType);
                block.HasPort = (dockPort != -1) ? 1 : 0;
                BehaviorManagerEvent event;
                event.EventType = BehaviorManagerEvent::EVENT_DOCK_REQUEST;
                event.Data = &block;
                manager->OnEvent(&event);
            }
        }
    }
    if (dockHostResponse == DOCK_HOST_RESPONSE_BUSY) return result;

    CSrvGameObject* const host = Server_LookupLiveObject(targetID);
    if (host == nullptr) return -3;
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (hostEq == nullptr) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship 0x%08x asks to dock with object 0x%08x, which is not a "
              "ship or solar; the request is refused\n",
              PUB_SPACE_SOURCE, __LINE__, shipID, targetID);
        return -3;
    }
    if (dockPort >= 0)
        hostEq->QueueDockRequest(dockPort, shipID);
    else
        hostEq->DequeueDockRequest(dockPort, shipID);
    return 0;
}

// Past the mask checks it always returns -2. Server_FindLiveObject's result is ignored. An
// object that is no ship, a host in transit (no owning system) and a dock port that is no
// docking sphere of the host refuse the request. TERM_MOOR_SMALL/MEDIUM/LARGE are moors,
// everything else lands.
// Retail: 0x06cfa8d0
SERVER_API int __cdecl InstantDock(const unsigned int& shipID, const unsigned int& targetID,
                                    int dockPort) {
    if ((shipID & FLIDMaker::ID_VALUE_MASK) == 0 || (targetID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return -2;

    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    if (shipRw == nullptr) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object 0x%08x asked to dock instantly with 0x%08x is not a ship; "
              "the request is refused\n",
              PUB_SPACE_SOURCE, __LINE__, shipID, targetID);
        return -2;
    }
    CSrvGameObject* host = nullptr;
    CStarSystem* owner = nullptr;
    Server_FindLiveObject(targetID, host, owner);
    ::CSrvEqObj* const hostEq = dynamic_cast< ::CSrvEqObj*>(host);
    if (hostEq == nullptr) return -2;
    if (owner == nullptr) return -2;

    unsigned int const flags = hostEq->GetTypeBits();
    if (flags == (flags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE))) {
        owner->CompleteDock(shipRw, hostEq);
        return -2;
    }

    CEqObj* const hostCeq = hostEq->Ceqobj();
    Archetype::CEqObjArchetype const* const arch =
        static_cast<Archetype::CEqObjArchetype const*>(hostCeq->GetArchetype());
    if (dockPort < 0 || (unsigned int)dockPort >= (unsigned int)arch->DockingSpheres.size()) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Ship 0x%08x asks to dock instantly at port %d of object 0x%08x, "
              "which has %u docking spheres; the request is refused\n",
              PUB_SPACE_SOURCE, __LINE__, shipID, dockPort, targetID,
              (unsigned int)arch->DockingSpheres.size());
        return -2;
    }
    unsigned int const kind = arch->DockingSpheres[dockPort].Type;
    bool const land = !(kind == TERM_MOOR_SMALL || kind == TERM_MOOR_MEDIUM || kind == TERM_MOOR_LARGE);
    owner->QueueDock(shipRw, hostEq, &hostCeq->GetDockTarget(), &land);
    return -2;
}

// The CSrvShip cast is not tested.
// Retail: 0x06cfa9f0
SERVER_API int __cdecl FormationResponse(const unsigned int& objID, FormationRtype responseType) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_FORMATION, (int)responseType, 0);
    return 0;
}

// FormationResponse with REQUEST_EVENT_TRADELANE; the response is a DockHostResponse.
// Retail: 0x06cfaa50
SERVER_API int __cdecl LaneResponse(const unsigned int& objID, int laneParam) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    ::CSrvShip* const shipRw = dynamic_cast< ::CSrvShip*>(obj);
    shipRw->RequestReturned(REQUEST_EVENT_TRADELANE, laneParam, 0);
    return 0;
}

// Live lookup. The id is tested against 0 unmasked.
// Retail: 0x06cfaab0
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& objIDRef, float& outRatio) {
    outRatio = 0.0f;
    if (objIDRef == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetStatus(outRatio);
    return 0;
}

// The range tests reject NaN as well (unordered compares). The id test is unmasked.
// Retail: 0x06cfaaf0
SERVER_API int __cdecl SetRelativeHealth(const unsigned int& objIDRef, float ratio) {
    if (!(ratio >= 0.0f)) return -4;
    if (!(ratio <= 1.0f)) return -4;
    if (objIDRef == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    obj->SetRelativeHealth(ratio);
    return 0;
}

// Live lookup. One GetStatus call fills both outs.
// Retail: 0x06cfab50
SERVER_API int __cdecl GetHealth(const unsigned int& objIDRef, float& outCurrent, float& outMax) {
    outCurrent = 0.0f; outMax = 0.0f;
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetStatus(outCurrent, outMax);
    return 0;
}

// Live lookup. One GetShieldStatus call fills all three outs.
// Retail: 0x06cfabb0
SERVER_API int __cdecl GetShieldHealth(const unsigned int& objIDRef, float& outCurrent,
                                        float& outMax, bool& outActive) {
    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* obj = Server_LookupLiveObject(objIDRef);
    if (!obj) return -2;
    obj->GetShieldStatus(outCurrent, outMax, outActive);
    return 0;
}

// Live lookup. Solars only.
// Retail: 0x06cfac00
SERVER_API int __cdecl GetTradelaneNextAndPrev(const unsigned int& objIDRef,
                                                unsigned int& outNext, unsigned int& outPrev) {

    if ((objIDRef & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SOLAR))
        return -1;
    CSolar* const cs = static_cast<CSolar*>(raw);
    outNext = cs->GetNextTradeRing();
    outPrev = cs->GetPrevTradeRing();
    return 0;
}

// The id test is unmasked. CSrvEqObj::LightFuse is called on the looked-up wrapper
// without re-narrowing.
// Retail: 0x06cfac70
SERVER_API int __cdecl LightFuse(const unsigned int& objIDRef, const char* fuseName, float delay) {
    if (objIDRef == 0) return -4;
    CSrvGameObject* const obj = Server_LookupLiveObject(objIDRef);
    if (obj == nullptr) return -2;
    IDString fuseID;
    fuseID.ID = CreateID(fuseName);
    bool const lit = static_cast< ::CSrvEqObj*>(obj)->LightFuse(0, fuseID, SUBOBJ_ID_NONE,
                                                              delay, -1.0f);
    return lit ? 0 : -4;
}

} // namespace SpaceObj
} // namespace pub

// CDeadReckonedVector -- declared once, in DeadReckonedVector.h. Its members (copy
// constructor, operator=, CalcError, GetSample, NormalizeProjectedPosition,
// NormalizeTrackedPosition) are the header's inline bodies; this module defines nothing
// for it.

// CRemotePhysicsSimulation -- declared once in Pub.h; the class is Common.dll's.
// The eight members every module gets (copy constructor, operator=, CalcPositionError,
// GetLatestUpdate, GetSample, GetSampleCount, GetSimulationTime, SetLogging) are inline in
// that header (SHARED_INLINE_API). The seven Common-only members resolve through
// Common.lib, as Server.dll imports them; their only bodies are in
// src/Game/Common/Physics/RemotePhysics.cpp. Do not add a body for any of them to this file.

// COwnerList<pub::SpaceObj::CargoDesc> -- the template's members are defined in Pub.h.
// This explicit instantiation makes Server.dll export the members the original exports:
// the constructor, copy constructor, destructor, operator= and free. The vtable is the one
// original export this cannot emit.
OWNERLIST_CARGODESC_EXPORTS

// CMD5Hash, IClient, IServerImpl, CDeadReckonedVector, pub::AI::CContentCallback: their
// Server.dll exports come from the declarations themselves (MD5HASH_API, RPC_ICLIENT_API,
// SERVER_API, SHARED_INLINE_API), the way the original's headers produced them. No linker
// /EXPORT aliases.
