// The pub::Player exports: the per-player calls that scripts and controller DLLs make by
// session id. Where the player is, cargo and cash, rank and kill counts, mission messages and
// objectives, camera, group, costume and the interface notifications.
//
// Retail: Server.dll, namespace pub::Player.

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

// The guard every pub::Player export opens with: id != 0, id-1 < the player capacity, and a
// non-zero client id. There is no "active" flag; occupancy is the client id.
namespace pub {

// ===========================================================================
// pub::Player exports: the PlayerDB::IsValid guard, then field access on the PlayerData
// slot.
// ===========================================================================
namespace Player {

// CSrvGameObject::MarkForPlayer records the mark, then IClient::SendServerMarkObj
// (FLPACKET_SERVER_MARKOBJ). The client interface is not null-tested. The plain lookup, as
// in the original: an object destroyed earlier in the same update is still found, so its
// unmark still reaches the client.
// Retail: 0x06d54970
SERVER_API int __cdecl MarkObj(unsigned int playerID, unsigned int objID, int markType) {
    if (!g_Players.IsValid(playerID)) return -2;
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return -3;
    obj->MarkForPlayer(playerID, markType);
    g_ClientInterface->SendServerMarkObj(playerID, objID, markType);
    return 0;
}

// IClient::SendServerCfgInterfaceNotification with a
// PayloadServerCfgInterfaceNotification; the three pad bytes stay unwritten, as in the
// original. The client interface is not null-tested.
// Retail: 0x06d54a10
SERVER_API int __cdecl CfgInterfaceNotification(unsigned int playerID, unsigned int notifType,
                                      bool enable, int param) {
    if (!g_Players.IsValid(playerID)) return -2;
    PayloadServerCfgInterfaceNotification payload;
    payload.NotifType = notifType;
    payload.Param = (unsigned int)param;
    payload.Enable = enable ? 1u : 0u;
    g_ClientInterface->SendServerCfgInterfaceNotification(playerID, payload);
    return 0;
}

// Retail: 0x06d54a80
SERVER_API int __cdecl GetSystem(const unsigned int& playerID, unsigned int& outSystemID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outSystemID = p->SystemID;
    return 0;
}

// Retail: 0x06d54ad0
SERVER_API int __cdecl GetShip(const unsigned int& playerID, unsigned int& outShipID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outShipID = p->ShipObjectID;
    return 0;
}

// Retail: 0x06d54b20
SERVER_API int __cdecl GetShipID(const unsigned int& playerID, unsigned int& outShipArch) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outShipArch = p->GetShipArchetype();
    return 0;
}

// -1 on failure.
// Retail: 0x06d54b70
SERVER_API int __cdecl GetRep(const unsigned int& playerID, int& outRep) {
    outRep = -1;
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outRep = p->RepVibe;
    return 0;
}

// Retail: 0x06d54bd0
SERVER_API int __cdecl GetBase(const unsigned int& playerID, unsigned int& outBaseID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outBaseID = p->CurrentBase;
    return 0;
}

// Retail: 0x06d54c20
SERVER_API int __cdecl GetLocation(const unsigned int& playerID, unsigned int& outLocationID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outLocationID = p->CurrentLocation;
    return 0;
}

// Retail: 0x06d54c70
SERVER_API int __cdecl GetCharacter(const unsigned int& playerID, unsigned int& outCharID) {
    if (!g_Players.IsValid(playerID)) return -2;
    outCharID = g_Players[playerID].CharID;
    return 0;
}

// -1.0 on failure.
// Retail: 0x06d54cc0
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& playerID, float& outHealth) {
    outHealth = -1.0f;
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outHealth = p->GetRelativeHealth();
    return 0;
}

// Over the slot's equipment. Mounted items are skipped. Unlike SpaceObj::EnumerateCargo,
// Arch2Good's answer is not tested.
// Retail: 0x06d54d20
SERVER_API int __cdecl EnumerateCargo(const unsigned int& playerID, CCargoEnumerator& enumerator) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    for (std::list<EquipDesc>::const_iterator it = p->GetEquipment().begin();
         it != p->GetEquipment().end(); ++it) {
        EquipDesc const& item = *it;
        if (item.Equipped)
            continue;
        unsigned int const goodID = Arch2Good(item.ArchID);
        enumerator.NotifyCargo(goodID, item.Count, item.ID);
    }
    return 0;
}

// Goes through pub::GetCargoHoldSize (an unsigned value, converted to float) rather than
// HoldSize directly, minus EquipDescList::GetCargoSpaceOccupied of the slot's equipment.
// Retail: 0x06d54db0
SERVER_API int __cdecl GetRemainingHoldSize(const unsigned int& playerID, float& outRemaining) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(p->GetShipArchetype(), holdSize);
    outRemaining = (float)holdSize - p->GetEquipment().GetCargoSpaceOccupied();
    return 0;
}

// In space: CStarSystem::AddCargo on the ship's system. Docked (no ship object):
// PlayerData::AddEquipment into the cargo bay.
// missionFlag: docked it is only AddEquipment's "do not combine with an existing stack"
// flag; in space it also becomes the EquipDesc's mission flag.
// Retail: 0x06d54e90
SERVER_API int __cdecl AddCargo(const unsigned int& playerID, const unsigned int& goodID,
                     unsigned int quantity, float health, bool missionFlag) {
    if (!g_Players.IsValid(playerID)) return -2;
    // The compares reject NaN as well, hence the negated tests.
    if (!(health >= 0.0f)) return -4;
    if (!(health <= 1.0f)) return -4;
    PlayerSlot* p = &g_Players[playerID];

    if (p->ShipObjectID != 0) {
        // A failed lookup is the only -2. The system is used untested (null for an
        // in-transit ship, as in the original).
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(p->ShipObjectID, shipObj, shipSys))
            return -2;
        // Good2Arch only after the lookup succeeded.
        shipSys->AddCargo(shipObj, Good2Arch(goodID), quantity, health,
                           missionFlag);
        return 0;
    }

    unsigned int const archID = Good2Arch(goodID);
    p->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                     (int)quantity, health, /*equipped*/false,
                     missionFlag, /*bNotify*/true);
    return 0;
}

// In space: CStarSystem::RemoveCargo on the ship's system, used untested; a failed lookup
// is the only -2. Docked: PlayerData::RemoveEquipment.
// Retail: 0x06d54fb0
SERVER_API int __cdecl RemoveCargo(const unsigned int& playerID, unsigned short cargoSlot, unsigned int quantity) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = &g_Players[playerID];

    if (p->ShipObjectID != 0) {
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(p->ShipObjectID, shipObj, shipSys))
            return -2;
        shipSys->RemoveCargo(shipObj, cargoSlot, (int)quantity);
        return 0;
    }

    p->RemoveEquipment(cargoSlot, (int)quantity, /*bNotify*/true);
    return 0;
}

// SetShipArch, then a local list copy of the vector with every id reset to SUBOBJ_ID_NONE,
// so LoadEquipment mints a fresh equip id for each item.
// Retail: 0x06d550a0
SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& playerID, unsigned int shipArch,
                                          const EquipDescVector& equipDescVector) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    p->SetShipArch(shipArch);

    EquipDescList fresh;
    for (EquipDesc const* it = equipDescVector.begin(); it != equipDescVector.End; ++it) {
        EquipDesc copy(*it);
        copy.SetID(SUBOBJ_ID_NONE);
        fresh.AddEquipmentItem(copy, false);
    }
    p->LoadEquipment(fresh);
    return 0;
}

// Retail: 0x06d55220
SERVER_API int __cdecl GetRank(const unsigned int& playerID, int& outRank) {
    outRank = 0;
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outRank = (int)p->GetRankLevel();
    return 0;
}

// Retail: 0x06d55280
SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& playerID, int& outMoney) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outMoney = p->MoneyNeededToNextRank;
    return 0;
}

// Ship value is FindByShipArch (not FindByArchetype) price * 0.8f. Each item of the slot's
// equipment: combinable -> Count * price; otherwise (int)(Health * price) * Count * 0.3f.
// Retail: 0x06d552d0
SERVER_API int __cdecl GetAssetValue(const unsigned int& playerID, float& outValue) {
    outValue = 0.0f;
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    unsigned int const shipArch = p->GetShipArchetype();
    if ((shipArch & FLIDMaker::ID_VALUE_MASK) == 0) return -2;

    GoodInfoList* goodList = GoodListGet();
    if (!goodList) return -2;

    const CGoodInfo* shipGood = goodList->FindByShipArch(shipArch);
    if (!shipGood) return -2;

    outValue = 0.8f * shipGood->Price;

    for (std::list<EquipDesc>::const_iterator it = p->GetEquipment().begin();
         it != p->GetEquipment().end(); ++it) {
        EquipDesc const& item = *it;
        if ((item.ArchID & FLIDMaker::ID_VALUE_MASK) == 0) continue;
        const CGoodInfo* itemGood = GoodList::FindByArchetype(item.ArchID);
        if (!itemGood) continue;

        if (itemGood->Combinable) {
            outValue += (float)item.Count * itemGood->Price;
        } else {
            int const unit = (int)(item.Health * itemGood->Price);
            outValue += (float)(unit * item.Count) * 0.3f;
        }
    }
    return 0;
}

// PlayerData::AdjustCash with its bool true, so the running earned total always
// accumulates (even when the member's MP gate skips the rest).
// Retail: 0x06d553c0
SERVER_API int __cdecl AdjustCash(const unsigned int& playerID, int amount) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    // The client id doubles as the "slot occupied" flag.
    if (p->ClientID == 0) return -2;

    // An MP server only adjusts the cash of a session that has picked a character; the
    // member skips the clamp, the store and both notifications then, and this still returns 0.
    p->AdjustCash(amount, true);
    return 0;
}

// Reads the cash and clamps it on the way out without writing it back. Same slot-occupied
// gate as AdjustCash; outCash is zeroed first.
// Retail: 0x06d55480
SERVER_API int __cdecl InspectCash(const unsigned int& playerID, int& outCash) {
    outCash = 0;
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    if (p->ClientID == 0) return -2;
    outCash = p->GetCash();
    return 0;
}

// Retail: 0x06d55500
SERVER_API int __cdecl SetInitialPos(const unsigned int& playerID, const Vector& pos) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->InitialPos = pos;
    return 0;
}

// Retail: 0x06d55560
SERVER_API int __cdecl SetInitialOrnt(const unsigned int& playerID, const Matrix& orient) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->InitialOrnt = orient;
    return 0;
}

// -1 on failure.
// Retail: 0x06d555c0
SERVER_API int __cdecl GetNumKills(const unsigned int& playerID, int& outKills) {
    if (!g_Players.IsValid(playerID)) { outKills = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outKills = -1; return -2; }
    outKills = p->NumKills;
    return 0;
}

// Stores NumKills, then FLPACKET_SERVER_SETNUMKILLS to the client id.
// Retail: 0x06d55620
SERVER_API int __cdecl SetNumKills(const unsigned int& playerID, int kills) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->NumKills = kills;
    g_ClientInterface->SendServerSetNumKills(p->ClientID, kills);
    return 0;
}

// -1 on failure.
// Retail: 0x06d55690
SERVER_API int __cdecl GetNumMissionSuccesses(const unsigned int& playerID, int& outCount) {
    if (!g_Players.IsValid(playerID)) { outCount = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outCount = -1; return -2; }
    outCount = p->NumMissionSuccesses;
    return 0;
}

// As SetNumKills: NumMissionSuccesses, then FLPACKET_SERVER_SETMISSIONSUCCESSES.
// Retail: 0x06d556f0
SERVER_API int __cdecl SetNumMissionSuccesses(const unsigned int& playerID, int count) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->NumMissionSuccesses = count;
    g_ClientInterface->SendServerSetMissionSuccesses(p->ClientID, count);
    return 0;
}

// -1 on failure.
// Retail: 0x06d55760
SERVER_API int __cdecl GetNumMissionFailures(const unsigned int& playerID, int& outCount) {
    if (!g_Players.IsValid(playerID)) { outCount = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outCount = -1; return -2; }
    outCount = p->NumMissionFailures;
    return 0;
}

// As SetNumKills: NumMissionFailures, then FLPACKET_SERVER_SETMISSIONFAILURES.
// Retail: 0x06d557c0
SERVER_API int __cdecl SetNumMissionFailures(const unsigned int& playerID, int count) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->NumMissionFailures = count;
    g_ClientInterface->SendServerSetMissionFailures(p->ClientID, count);
    return 0;
}

// MISSION_MSG_FAILURE sets the skip-next-autosave flag. Broadcast goes to the player's
// group when there is one; otherwise SendServerSetMissionMessage, the client interface
// untested.
// Retail: 0x06d55830
SERVER_API int __cdecl DisplayMissionMessage(const unsigned int& playerID, const FmtStr& fmtStr,
                                               MissionMessageType msgType, bool broadcast) {
    if (!g_Players.IsValid(playerID)) return -2;
    SetMissionMessageInfo record;
    record.Text = fmtStr;
    record.Type = (unsigned int)msgType;
    if (msgType == 0) {
        g_Players[playerID].SkipNextAutosave();
    }
    CPlayerGroup* const group = g_Players[playerID].Group;
    if (broadcast && group != nullptr) {
        group->SetMissionMessage(record);
    } else {
        g_ClientInterface->SendServerSetMissionMessage(playerID, record);
    }
    return 0;
}

// FLPACKET_SERVER_SET_STORY_CUE. Nothing is stored on the player slot.
// Retail: 0x06d55d90
SERVER_API int __cdecl SetStoryCue(const unsigned int& playerID, unsigned int cueID) {
    if (!g_Players.IsValid(playerID)) return -2;
    g_ClientInterface->SendServerSetStoryCue(playerID, cueID);
    return 0;
}

// No player validation; FLPACKET_COMMON_POP_UP_DIALOG; always 0.
// Retail: 0x06d55df0
SERVER_API int __cdecl PopUpDialog(unsigned int playerID, const FmtStr& title, const FmtStr& text, unsigned int param) {
    g_ClientInterface->SendCommonPopUpDialog(playerID, title, text, param);
    return 0;
}

// FLPACKET_COMMON_REQUEST_BEST_PATH. No validation, always 0.
// Retail: 0x06d55e20
SERVER_API int __cdecl ReturnBestPath(unsigned int playerID, unsigned char* data, int dataLen) {
    g_ClientInterface->SendCommonRequestBestPath(playerID, data, (unsigned int)dataLen);
    return 0;
}

// FLPACKET_COMMON_REQUEST_PLAYER_STATS. No validation, always 0.
// Retail: 0x06d55e40
SERVER_API int __cdecl ReturnPlayerStats(unsigned int playerID, unsigned char* data, int dataLen) {
    g_ClientInterface->SendCommonRequestPlayerStats(playerID, data, (unsigned int)dataLen);
    return 0;
}

// Retail: 0x06d55e60
SERVER_API int __cdecl SetCamera(unsigned int playerID, const Transform& transform, float fov, float aspect) {
    if (!g_Players.IsValid(playerID)) return -2;

    PayloadServerSetCamera block;
    block.Position = transform.translation;

    // No null test on the engine and no seed for the quaternion (the call writes all
    // four components).
    Server_MathEngine()->MatrixToQuaternion(block.Orient, transform.rotation);

    block.Fov = fov;
    block.Aspect = aspect;

    // The client interface is not null-tested.
    g_ClientInterface->SendServerSetCamera(playerID, block);
    return 0;
}

// FLPACKET_SERVER_REVERT_CAMERA.
// Retail: 0x06d55f30
SERVER_API int __cdecl RevertCamera(unsigned int playerID) {
    if (!g_Players.IsValid(playerID)) return -2;
    g_ClientInterface->SendServerRevertCamera(playerID);
    return 0;
}

// FLPACKET_SERVER_LOADHINT. No validation: neither the client interface nor the hint is
// tested; always 0.
// Retail: 0x06d55f80
SERVER_API int __cdecl LoadHint(unsigned int playerID, CBaseHint* hint) {
    g_ClientInterface->SendServerLoadHint(playerID, hint);
    return 0;
}

// No player validation; no group means a party of one. Always 0.
// Retail: 0x06d55fa0
SERVER_API int __cdecl GetGroupSize(unsigned int playerID, unsigned int& outSize) {
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* grp = p ? p->Group : nullptr;
    if (grp) {
        outSize = grp->GetMemberCount();
    } else {
        outSize = 1;
    }
    return 0;
}

// std::wstring stands in for the original's 16-bit string. Every path returns 0; an
// invalid id leaves the string untouched.
// Retail: 0x06d55fe0
SERVER_API int __cdecl GetName(unsigned int playerID, std::wstring& outName) {
    if (!g_Players.IsValid(playerID)) return 0;
    const wchar_t* name = g_Players.GetActiveCharacterName(playerID);
    if (name != nullptr) {
        outName.assign(name);
    } else {
        outName.assign(L"<bad name>");
    }
    return 0;
}

// No validation. Equal ids answer true; otherwise player1ID's group is asked, and no group
// answers false.
// Retail: 0x06d56170
SERVER_API int __cdecl IsGroupMember(unsigned int player1ID, unsigned int player2ID, bool& outResult) {
    if (player1ID == player2ID) { outResult = true; return 0; }
    PlayerSlot* p1 = PlayerDB_GetPlayer(player1ID);
    CPlayerGroup* grp = p1 ? p1->Group : nullptr;
    outResult = grp ? grp->IsMember(player2ID) : false;
    return 0;
}

// No group returns -3. CPlayerGroup::DelMember clears Group, unregisters the player and
// notifies the rest.
// Retail: 0x06d561c0
SERVER_API int __cdecl RemoveFromGroup(unsigned int playerID) {
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* grp = p ? p->Group : nullptr;
    if (!grp) return -3;
    grp->DelMember(playerID);
    return 0;
}

// The slot's group is read raw, before any bounds or occupancy test. With a group:
// RewardMembers. Solo: the usual guard, then PlayerData::AdjustCash(amount, true). Always 0.
// Retail: 0x06d563a0
SERVER_API int __cdecl RewardGroup(unsigned int playerID, int amount) {
    CPlayerGroup* const group = g_Players[playerID].Group;
    if (group != nullptr) {
        group->RewardMembers(amount);
        return 0;
    }
    if (g_Players.IsValid(playerID)) {
        g_Players[playerID].AdjustCash(amount, true);
    }
    return 0;
}

// Every path returns 0. Stores GroupMissionID / GroupMissionSetBy; flag ->
// SendServerMissionSaveA with the client id; then SendServerMiscObjUpdateMission
// unconditionally. The client interface is not null-tested.
// Retail: 0x06d56460
SERVER_API int __cdecl SetMsnID(unsigned int playerID, unsigned int msnID, unsigned int subID,
                                  bool flag, unsigned int param) {
    if (!g_Players.IsValid(playerID)) return 0;
    PlayerData& slot = g_Players[playerID];
    slot.SetGroupMission(msnID, subID);
    if (flag) {
        g_ClientInterface->SendServerMissionSaveA(slot.ClientID, param);
    }
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, msnID, subID);
    return 0;
}

// outMsnID is untouched for an invalid id; always 0.
// Retail: 0x06d56500
SERVER_API int __cdecl GetMsnID(unsigned int playerID, unsigned int& outMsnID) {
    if (g_Players.IsValid(playerID)) {
        outMsnID = g_Players[playerID].GroupMissionID;
    }
    return 0;
}

// Stores RankLevel, then SendServerMiscObjUpdateRank with (id, id, rank): the same id
// twice, as in the original.
// Retail: 0x06d56550
SERVER_API int __cdecl SetRank(unsigned int playerID, int rank) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->RankLevel = (unsigned int)rank;
    g_ClientInterface->SendServerMiscObjUpdateRank(playerID, playerID, rank);
    return 0;
}

SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int playerID, int money) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->MoneyNeededToNextRank = money;
    return 0;
}

// SetMonkey / SetRobot / SetTrent write the session costume (BaseCostume) and send
// nothing. The literals are nickname ids (CreateID hashes); SetMonkey touching only
// PartIDs[0] is as in the original.
// Retail: 0x06d56600
SERVER_API int __cdecl SetMonkey(unsigned int playerID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->BaseCostume.PartIDs[0] = 0x88db0044;
    return 0;
}

// Retail: 0x06d56650
SERVER_API int __cdecl SetRobot(unsigned int playerID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->BaseCostume.PartIDs[0] = 0;
    p->BaseCostume.PartIDs[1] = 0x8dffc147;
    p->BaseCostume.PartIDs[2] = 0x9dc4c883;
    p->BaseCostume.PartIDs[3] = 0x93582d4f;
    return 0;
}

// Retail: 0x06d566c0
SERVER_API int __cdecl SetTrent(unsigned int playerID) {
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    CostumeDescriptions const* costumes = GetCostumeDescriptions();
    if (costumes != nullptr) {
        costumes->GetCostume((int)0xb8249f07, p->BaseCostume);
    }
    return 0;
}

// Every failure, an invalid player included, returns -4.
// Retail: 0x06d56720
SERVER_API int __cdecl SendNNMessage(unsigned int playerID, unsigned int msgID) {
    if (msgID == 0) return -4;
    if (!g_Players.IsValid(playerID)) return -4;
    g_ClientInterface->SendServerSendNNMessage(playerID, msgID);
    return 0;
}

// IServerImpl::Dock(base, player). No player validation here; it lives inside Dock. The
// server object is static, so there is nothing to null-test.
// Retail: 0x06d56780
SERVER_API int __cdecl ForceLand(unsigned int playerID, unsigned int baseID) {
    GetServerInterface()->Dock(baseID, playerID);
    return 0;
}

// A no-op in the original too, not an unfinished port. Do not "finish" it.
// Retail: 0x06d567c0
SERVER_API int __cdecl SetCostume(const unsigned int& playerID, int costumeID) {
    (void)playerID; (void)costumeID;
    return 0;
}

// Always 1, no validation.
// Retail: 0x06d567a0
SERVER_API int __cdecl GetGender(const unsigned int& playerID, int& outGender) {
    outGender = 1;
    return 0;
}

// Always 0, no validation.
// Retail: 0x06d567b0
SERVER_API int __cdecl GetBody(const unsigned int& playerID, unsigned int& outBody) {
    outBody = 0;
    return 0;
}

// CPlayerGroup::StoreMemberList when grouped.
// Retail: 0x06d561f0
SERVER_API int __cdecl GetGroupMembers(unsigned int playerID, std::vector<unsigned int>& outMembers) {
    outMembers.clear();
    if (!g_Players.IsValid(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (p && p->Group) {
        CPlayerGroup* grp = p->Group;
        grp->StoreMemberList(outMembers);
    } else {
        outMembers.push_back(playerID);
    }
    return 0;
}

// Touches no server-side mission log: one ServerSetMissionObjectivesInfo to the client,
// the client interface untested. The entry array is an array-new block (count cookie +
// entries); it is filled without testing the pointer after a failed new, as in the
// original.
// Retail: 0x06d55960
SERVER_API int __cdecl SetMissionObjectives(const unsigned int& playerID, const unsigned int& missionID, const MissionObjective* objs, unsigned int count, const FmtStr& title, unsigned char type, const FmtStr& desc) {
    if (!g_Players.IsValid(playerID)) return -2;

    ServerSetMissionObjectivesInfo payload;
    payload.MissionID = missionID;
    payload.Count = count;
    payload.Title = title;
    payload.MissionType = type;
    payload.Description = desc;

    ServerMissionObjectiveEntry* entries = nullptr;
    if (count != 0) {
        unsigned char* const block = static_cast<unsigned char*>(
            operator new(count * sizeof(ServerMissionObjectiveEntry) + 4));
        if (block != nullptr) {
            *reinterpret_cast<unsigned int*>(block) = count;
            entries = reinterpret_cast<ServerMissionObjectiveEntry*>(block + 4);
            for (unsigned int i = 0; i < count; ++i)
                new (&entries[i]) ServerMissionObjectiveEntry;
        }
        for (unsigned int i = 0; i < count; ++i) {
            entries[i].Text = objs[i].Description;
            entries[i].State = objs[i].Type;
        }
    }
    payload.Entries = entries;

    g_ClientInterface->SendServerSetMissionObjectives(playerID, payload);

    if (entries == nullptr)
        return 0;
    unsigned char* const block = reinterpret_cast<unsigned char*>(entries) - 4;
    unsigned int const cookie = *reinterpret_cast<unsigned int*>(block);
    for (unsigned int i = cookie; i != 0; --i)
        entries[i - 1].~ServerMissionObjectiveEntry();
    operator delete(block);
    return 0;
}

// One record to the client, the client interface untested. Nothing is written to the
// player slot (the mission log is not touched).
// Retail: 0x06d55c10
SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& playerID, const unsigned int& missionID, unsigned int index, const MissionObjective& obj) {
    if (!g_Players.IsValid(playerID)) return -2;
    ServerReplaceMissionObjectiveInfo record;
    record.MissionID = missionID;
    record.ObjectiveIndex = (unsigned char)index;
    record.Text = obj.Description;
    record.ObjectiveType = obj.Type;
    g_ClientInterface->SendServerReplaceMissionObjective(playerID, record);
    return 0;
}

// One record to the client, the client interface untested.
// Retail: 0x06d55d20
SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& playerID, const unsigned int& missionID, int index, unsigned int state) {
    if (!g_Players.IsValid(playerID)) return -2;
    ServerMissionObjectiveStateInfo record;
    record.MissionID = missionID;
    record.ObjectiveIndex = (unsigned char)index;
    record.State = state;
    g_ClientInterface->SendServerSetMissionObjectiveState(playerID, record);
    return 0;
}

} // namespace Player

} // namespace pub
