// The pub::Player exports: the per-player calls that scripts and controller DLLs make by
// session id. Where the player is, cargo and cash, rank and kill counts, mission messages and
// objectives, camera, group, costume and the interface notifications.
//
// Retail: Server.dll, namespace pub::Player.

#include "../include/server_pub.h"
#include "../include/common_pathfind.h" // PathfindManager (pub::AI::SubmitState)
#include "../include/common_id.h"
#include "../include/common_goods.h"
#include "../include/common_universe.h"
#include "../include/common_archetype.h"
#include "../include/common_reputation.h"
#include "../include/common_iface.h"
#include "../include/common_cobjdb.h"
#include "../include/common_csys.h"
#include "../include/common_cobject.h"
#include "../include/server_playerdata.h"
#include "../include/server_exports.h"
#include "../include/server_basedb.h"
#include "../include/server_cobject.h"
#include "../include/common_physys.h"
#include "../include/server_gameobject.h"
#include "../include/server_sysdb.h"
#include "../include/common_misc.h"
#include "../include/common_net.h"      // IsMPServer (AdjustCash's gate)
#include "../include/common_newchar.h"   // RtcSlider::get_slider (pub::GF::GetRtcPerformanceSlider)
#include "../include/x86math.h"      // CI3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // PayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

// The guard every pub::Player export opens with (e.g. SetMsnID .text:06d56461):
// id != 0, id-1 < Players.maxPlayers (DAT_06d90264), and a non-zero client id at
// PlayerData+0x348 (stride 0x418). Retail has no "active" flag; occupancy is the client id.
static bool IsValidPlayer(unsigned int playerID) {
    if (playerID == 0 || (playerID - 1) >= PlayerDB_GetMaxPlayers()) return false;
    return g_Players[playerID].m_ClientID != 0;
}

namespace pub {

// ===========================================================================
// pub::Player exports. Retail pattern: the IsValidPlayer guard, then field access on
// the PlayerData slot (stride 0x418).
// ===========================================================================
namespace Player {

// Player::MarkObj -- retail 0x74970. GameObject::MarkForPlayer (FUN_06cef3b0) records the
// mark, then IClient::SendServerMarkObj (+0x12c, FLPACKET_SERVER_MARKOBJ). The client
// interface (DAT_06d8fb14) is not null-tested. The plain lookup, as retail: an object destroyed
// earlier in the same update is still found, so its unmark still reaches the client.
SERVER_API int __cdecl MarkObj(unsigned int playerID, unsigned int objID, int markType) {
    if (!IsValidPlayer(playerID)) return -2;
    CSrvGameObject* obj = Server_LookupGameObject(objID);
    if (!obj) return -3;
    obj->MarkForPlayer(playerID, markType);
    g_ClientInterface->SendServerMarkObj(playerID, objID, markType);
    return 0;
}

// Player::CfgInterfaceNotification -- retail 0x74a10. IClient::
// SendServerCfgInterfaceNotification (+0x130) with a 12-byte
// PayloadServerCfgInterfaceNotification; retail leaves the three pad bytes unwritten,
// and so does this. The client interface is not null-tested.
SERVER_API int __cdecl CfgInterfaceNotification(unsigned int playerID, unsigned int notifType,
                                      bool enable, int param) {
    if (!IsValidPlayer(playerID)) return -2;
    PayloadServerCfgInterfaceNotification payload;
    payload.notifType = notifType;
    payload.param = (unsigned int)param;
    payload.enable = enable ? 1u : 0u;
    g_ClientInterface->SendServerCfgInterfaceNotification(playerID, payload);
    return 0;
}

// Player::GetSystem -- retail 0x74a80 (slot +0x3e0).
SERVER_API int __cdecl GetSystem(const unsigned int& playerID, unsigned int& outSystemID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outSystemID = p->m_SystemID;
    return 0;
}

// Player::GetShip -- retail 0x74ad0 (slot +0x3e4).
SERVER_API int __cdecl GetShip(const unsigned int& playerID, unsigned int& outShipID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outShipID = p->m_ShipObjectID;
    return 0;
}

// Player::GetShipID -- retail 0x74b20 (slot +0x264).
SERVER_API int __cdecl GetShipID(const unsigned int& playerID, unsigned int& outShipArch) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outShipArch = p->m_ShipArchetype;
    return 0;
}

// Player::GetRep -- retail 0x74b70 (slot +0x318); -1 on failure.
SERVER_API int __cdecl GetRep(const unsigned int& playerID, int& outRep) {
    outRep = -1;
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outRep = p->m_RepVibe;
    return 0;
}

// Player::GetBase -- retail 0x74bd0 (slot +0x3ec).
SERVER_API int __cdecl GetBase(const unsigned int& playerID, unsigned int& outBaseID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outBaseID = p->m_CurrentBase;
    return 0;
}

// Player::GetLocation -- retail 0x74c20 (slot +0x3f8).
SERVER_API int __cdecl GetLocation(const unsigned int& playerID, unsigned int& outLocationID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outLocationID = p->m_CurrentLocation;
    return 0;
}

// Player::GetCharacter -- retail .text:06d54c70 (slot +0x3fc).
SERVER_API int __cdecl GetCharacter(const unsigned int& playerID, unsigned int& outCharID) {
    if (!IsValidPlayer(playerID)) return -2;
    outCharID = g_Players[playerID].m_CharacterID;
    return 0;
}

// Player::GetRelativeHealth -- retail 0x74cc0 (slot +0x268); -1.0 on failure.
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& playerID, float& outHealth) {
    outHealth = -1.0f;
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outHealth = p->m_RelativeHealth;
    return 0;
}

// Player::EnumerateCargo -- retail 0x74d20, over slot->equipment (+0x278). Mounted items
// are skipped. Unlike SpaceObj::EnumerateCargo, Arch2Good's answer is not tested.
SERVER_API int __cdecl EnumerateCargo(const unsigned int& playerID, CCargoEnumerator& enumerator) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    for (std::list<EquipDesc>::const_iterator it = p->m_Equipment.m_Items.begin();
         it != p->m_Equipment.m_Items.end(); ++it) {
        EquipDesc const& item = *it;
        if (item.m_Equipped)
            continue;
        unsigned int const goodID = Arch2Good(item.m_ArchID);
        enumerator.NotifyCargo(goodID, item.m_Count, item.m_ID);
    }
    return 0;
}

// Player::GetRemainingHoldSize -- retail 0x74db0. Goes through pub::GetCargoHoldSize (an
// unsigned dword, zero-extended by FILD qword) rather than HoldSize directly, minus
// EquipDescList::get_cargo_space_occupied of slot->equipment (+0x278).
SERVER_API int __cdecl GetRemainingHoldSize(const unsigned int& playerID, float& outRemaining) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    unsigned int holdSize = 0;
    pub::GetCargoHoldSize(p->m_ShipArchetype, holdSize);
    outRemaining = (float)holdSize - p->m_Equipment.GetCargoSpaceOccupied();
    return 0;
}

// Player::AddCargo -- retail 0x74e90. In space: StarSystem::AddCargo (FUN_06d0e8d0) on the
// ship's system. Docked (no ship object): PlayerData::AddEquipment (FUN_06d4efc0) into the
// cargo bay.
// mission_flag: docked it is only FUN_06d4efc0's "do not combine with an existing stack"
// byte; in space it also becomes EquipDesc::bMission (direct byte store at .text:06d0eadd).
SERVER_API int __cdecl AddCargo(const unsigned int& playerID, const unsigned int& goodID,
                     unsigned int quantity, float health, bool missionFlag) {
    if (!IsValidPlayer(playerID)) return -2;
    // Retail's compares reject NaN as well, hence the negated tests.
    if (!(health >= 0.0f)) return -4;
    if (!(health <= 1.0f)) return -4;
    PlayerSlot* p = &g_Players[playerID];

    if (p->m_ShipObjectID != 0) {
        // A failed lookup is the only -2. The system is used untested (null for an
        // in-transit ship, as in retail).
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(p->m_ShipObjectID, shipObj, shipSys))
            return -2;
        // Good2Arch only after the lookup succeeded.
        shipSys->AddCargo(shipObj, Good2Arch(goodID), quantity, health,
                           missionFlag);
        return 0;
    }

    unsigned int const archID = Good2Arch(goodID);
    p->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                     (int)quantity, health, /*m_Equipped*/false,
                     missionFlag, /*bNotify*/true);
    return 0;
}

// Player::RemoveCargo -- retail 0x74fb0. In space: StarSystem::RemoveCargo (FUN_06d0ebf0,
// three stack args) on the ship's system, used untested; a failed lookup is the only -2.
// Docked: the tail is PlayerData::RemoveEquipment (FUN_06d4f100) inlined, so the port
// calls the shared helper.
SERVER_API int __cdecl RemoveCargo(const unsigned int& playerID, unsigned short cargoSlot, unsigned int quantity) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = &g_Players[playerID];

    if (p->m_ShipObjectID != 0) {
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* shipSys = nullptr;
        if (!Server_FindObject(p->m_ShipObjectID, shipObj, shipSys))
            return -2;
        shipSys->RemoveCargo(shipObj, cargoSlot, (int)quantity);
        return 0;
    }

    p->RemoveEquipment(cargoSlot, (int)quantity, /*bNotify*/true);
    return 0;
}

// Player::SetShipAndLoadout -- retail 0x750a0. SetShipArch (FUN_06d4ec10), then a local
// list copy of the vector with every id reset to SUBOBJ_ID_NONE, so LoadEquipment
// (FUN_06d4eeb0) mints a fresh EquipIdMaker id for each item.
SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& playerID, unsigned int shipArch,
                                          const EquipDescVector& equipDescVector) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    p->SetShipArch(shipArch);

    EquipDescList fresh;
    for (EquipDesc const* it = equipDescVector.m_Begin; it != equipDescVector.m_End; ++it) {
        EquipDesc copy(*it);
        copy.SetID(SUBOBJ_ID_NONE);
        fresh.AddEquipmentItem(copy, false);
    }
    p->LoadEquipment(fresh);
    return 0;
}

// Player::GetRank -- retail 0x75220 (slot +0x284).
SERVER_API int __cdecl GetRank(const unsigned int& playerID, int& outRank) {
    outRank = 0;
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outRank = (int)p->m_RankLevel;
    return 0;
}

// Player::GetMoneyNeededToNextRank -- retail 0x75280 (slot +0x288).
SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& playerID, int& outMoney) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    outMoney = p->m_MoneyNeededToNextRank;
    return 0;
}

// Player::GetAssetValue -- retail 0x752d0. Ship value is find_by_ship_arch (not
// find_by_archetype) price * 0.8f (.rdata:06d6ae78). Each item of slot->equipment (+0x278):
// combinable (GoodInfo+0x70) -> Count * price; otherwise ftol(Health * price) * Count *
// 0.3f (.rdata:06d6ae7c). FUN_06d4faf0 splits on the same flag with the same 0.3f.
SERVER_API int __cdecl GetAssetValue(const unsigned int& playerID, float& outValue) {
    outValue = 0.0f;
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;

    unsigned int const shipArch = p->m_ShipArchetype;
    if ((shipArch & 0x3fffffff) == 0) return -2;

    GoodInfoList* goodList = GoodListGet();
    if (!goodList) return -2;

    const CGoodInfo* shipGood = goodList->FindByShipArch(shipArch);
    if (!shipGood) return -2;

    outValue = 0.8f * shipGood->m_Price;

    for (std::list<EquipDesc>::const_iterator it = p->m_Equipment.m_Items.begin();
         it != p->m_Equipment.m_Items.end(); ++it) {
        EquipDesc const& item = *it;
        if ((item.m_ArchID & 0x3fffffff) == 0) continue;
        const CGoodInfo* itemGood = GoodList::FindByArchetype(item.m_ArchID);
        if (!itemGood) continue;

        if (itemGood->m_Combinable) {
            outValue += (float)item.m_Count * itemGood->m_Price;
        } else {
            int const unit = (int)(item.m_Health * itemGood->m_Price);
            outValue += (float)(unit * item.m_Count) * 0.3f;
        }
    }
    return 0;
}

// Player::AdjustCash (0x06d553c0) -- PlayerData::AdjustCash (0x06d4f4e0) inlined with its
// bool folded to true, so the running total at +0x320 always accumulates (even when the
// MP gate below skips the rest).
SERVER_API int __cdecl AdjustCash(const unsigned int& playerID, int amount) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    // The client id doubles as retail's "slot occupied" flag.
    if (p->m_ClientID == 0) return -2;

    p->m_TotalEarned += amount;
    int newCash = p->m_Cash + amount;

    // +0x64 is the selected character id (server_playerdata.h): an MP server only
    // adjusts the cash of a session that has picked a character. Skips the clamp, the
    // store and both notifications, yet returns 0.
    if (IsMPServer() && !p->m_SelectedCharacter.IsValid()) return 0;

    if (newCash < 0) newCash = 0;
    else if (newCash > 999999999) newCash = 999999999;
    p->m_Cash = newCash;

    // IClient +0x134; the client interface is not null-tested.
    g_ClientInterface->SendServerSetCash(p->m_ClientID, newCash);
    // FUN_06d43650(0, &m_ClientID): message 0 broadcast to every controller.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &p->m_ClientID);
    return 0;
}

// Player::InspectCash (0x06d55480) -- reads +0x31c and clamps it on the way out without
// writing it back. Same slot-occupied gate as AdjustCash; out_cash is zeroed first.
SERVER_API int __cdecl InspectCash(const unsigned int& playerID, int& outCash) {
    outCash = 0;
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    if (p->m_ClientID == 0) return -2;
    int cash = p->m_Cash;
    if (cash < 0) cash = 0;
    if (cash > 999999999) cash = 999999999;
    outCash = cash;
    return 0;
}

// Player::SetInitialPos -- retail 0x75500 (slot +0x350).
SERVER_API int __cdecl SetInitialPos(const unsigned int& playerID, const Vector& pos) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_InitialPos = pos;
    return 0;
}

// Player::SetInitialOrnt -- retail 0x75560 (slot +0x35c, nine dwords).
SERVER_API int __cdecl SetInitialOrnt(const unsigned int& playerID, const Matrix& orient) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    for (int i = 0; i < 9; i++) {
        (&p->m_InitialOrnt.e[0][0])[i] = (&orient.e[0][0])[i];
    }
    return 0;
}

// Player::GetNumKills -- retail 0x755c0 (slot +0x334); -1 on failure.
SERVER_API int __cdecl GetNumKills(const unsigned int& playerID, int& outKills) {
    if (!IsValidPlayer(playerID)) { outKills = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outKills = -1; return -2; }
    outKills = p->m_NumKills;
    return 0;
}

// Player::SetNumKills -- retail 0x06d55620. Store at +0x334, then IClient +0x138
// (FLPACKET_SERVER_SETNUMKILLS) with the client id passed by address.
SERVER_API int __cdecl SetNumKills(const unsigned int& playerID, int kills) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_NumKills = kills;
    g_ClientInterface->SendServerSetNumKills(p->m_ClientID, kills);
    return 0;
}

// Player::GetNumMissionSuccesses -- retail 0x75690 (slot +0x338); -1 on failure.
SERVER_API int __cdecl GetNumMissionSuccesses(const unsigned int& playerID, int& outCount) {
    if (!IsValidPlayer(playerID)) { outCount = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outCount = -1; return -2; }
    outCount = p->m_NumMissionSuccesses;
    return 0;
}

// Player::SetNumMissionSuccesses -- retail 0x06d556f0. As SetNumKills: +0x338, then
// IClient +0x13c (FLPACKET_SERVER_SETMISSIONSUCCESSES).
SERVER_API int __cdecl SetNumMissionSuccesses(const unsigned int& playerID, int count) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_NumMissionSuccesses = count;
    g_ClientInterface->SendServerSetMissionSuccesses(p->m_ClientID, count);
    return 0;
}

// Player::GetNumMissionFailures -- retail 0x75760 (slot +0x33c); -1 on failure.
SERVER_API int __cdecl GetNumMissionFailures(const unsigned int& playerID, int& outCount) {
    if (!IsValidPlayer(playerID)) { outCount = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) { outCount = -1; return -2; }
    outCount = p->m_NumMissionFailures;
    return 0;
}

// Player::SetNumMissionFailures -- retail 0x06d557c0. As SetNumKills: +0x33c, then
// IClient +0x140 (FLPACKET_SERVER_SETMISSIONFAILURES).
SERVER_API int __cdecl SetNumMissionFailures(const unsigned int& playerID, int count) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_NumMissionFailures = count;
    g_ClientInterface->SendServerSetMissionFailures(p->m_ClientID, count);
    return 0;
}

// Player::DisplayMissionMessage -- retail 0x75830, ordinal 109. Message type 0 sets
// m_SkipNextAutosave (+0x340). Broadcast goes to the player's group (+0x404) when there
// is one; otherwise IClient slot 70 (+0x118), the client interface untested.
SERVER_API int __cdecl DisplayMissionMessage(const unsigned int& playerID, const FmtStr& fmtStr,
                                               MissionMessageType msgType, bool broadcast) {
    if (!IsValidPlayer(playerID)) return -2;
    SetMissionMessageInfo record;
    record.text = fmtStr;
    record.type = (unsigned int)msgType;
    if (msgType == 0) {
        g_Players[playerID].m_SkipNextAutosave = 1;
    }
    CPlayerGroup* const group = g_Players[playerID].m_GroupPtr;
    if (broadcast && group != nullptr) {
        group->SetMissionMessage(record);
    } else {
        g_ClientInterface->SendServerSetMissionMessage(playerID, record);
    }
    return 0;
}

// Player::SetStoryCue -- retail 0x75d90. IClient slot 90 (+0x168,
// FLPACKET_SERVER_SET_STORY_CUE) with both arguments by address. Nothing is stored on
// the player slot.
SERVER_API int __cdecl SetStoryCue(const unsigned int& playerID, unsigned int cueID) {
    if (!IsValidPlayer(playerID)) return -2;
    g_ClientInterface->SendServerSetStoryCue(playerID, cueID);
    return 0;
}

// Player::PopUpDialog -- retail 0x06d55df0. No player validation; IClient +0x17c
// (FLPACKET_COMMON_POP_UP_DIALOG); always 0.
SERVER_API int __cdecl PopUpDialog(unsigned int playerID, const FmtStr& title, const FmtStr& text, unsigned int param) {
    g_ClientInterface->SendCommonPopUpDialog(playerID, title, text, param);
    return 0;
}

// Player::ReturnBestPath -- retail 0x06d55e20. IClient +0x174
// (FLPACKET_COMMON_REQUEST_BEST_PATH). No validation, always 0.
SERVER_API int __cdecl ReturnBestPath(unsigned int playerID, unsigned char* data, int dataLen) {
    g_ClientInterface->SendCommonRequestBestPath(playerID, data, (unsigned int)dataLen);
    return 0;
}

// Player::ReturnPlayerStats -- retail 0x06d55e40. IClient +0x178
// (FLPACKET_COMMON_REQUEST_PLAYER_STATS). No validation, always 0.
SERVER_API int __cdecl ReturnPlayerStats(unsigned int playerID, unsigned char* data, int dataLen) {
    g_ClientInterface->SendCommonRequestPlayerStats(playerID, data, (unsigned int)dataLen);
    return 0;
}

SERVER_API int __cdecl SetCamera(unsigned int playerID, const Transform& transform, float fov, float aspect) {
    if (!IsValidPlayer(playerID)) return -2;

    PayloadServerSetCamera block;
    block.position = transform.translation;

    // No null test on the engine and no seed for the quaternion (the call writes all
    // four dwords). Retail passes &transform, which works because Rotation is at +0x00.
    Server_MathEngine()->MatrixToQuaternion(block.orient, transform.rotation);

    block.fov = fov;
    block.aspect = aspect;

    // The client interface is not null-tested.
    g_ClientInterface->SendServerSetCamera(playerID, block);
    return 0;
}

// Player::RevertCamera -- retail 0x75f30. IClient +0x164 (FLPACKET_SERVER_REVERT_CAMERA),
// player id by address.
SERVER_API int __cdecl RevertCamera(unsigned int playerID) {
    if (!IsValidPlayer(playerID)) return -2;
    g_ClientInterface->SendServerRevertCamera(playerID);
    return 0;
}

// Player::LoadHint -- retail 0x06d55f80. IClient +0x144 (FLPACKET_SERVER_LOADHINT), id by
// address. No validation: neither the client interface nor the hint is tested; always 0.
SERVER_API int __cdecl LoadHint(unsigned int playerID, CBaseHint* hint) {
    g_ClientInterface->SendServerLoadHint(playerID, hint);
    return 0;
}

// Player::GetGroupSize -- retail 0x06d55fa0, ordinal 192. No player validation; no group
// means a party of one. Always 0.
SERVER_API int __cdecl GetGroupSize(unsigned int playerID, unsigned int& outSize) {
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* grp = p ? p->m_GroupPtr : nullptr;
    if (grp) {
        outSize = grp->GetMemberCount();
    } else {
        outSize = 1;
    }
    return 0;
}

// Player::GetName -- retail 0x75fe0 (ordinal 222). Retail's string is VC6's
// basic_string<unsigned short>; std::wstring here. Every path returns 0; an invalid id
// leaves the string untouched. PlayerDB::GetActiveCharacterName is inlined in retail.
SERVER_API int __cdecl GetName(unsigned int playerID, std::wstring& outName) {
    if (!IsValidPlayer(playerID)) return 0;
    const wchar_t* name = g_Players.GetActiveCharacterName(playerID);
    if (name != nullptr) {
        outName.assign(name);
    } else {
        outName.assign(L"<bad name>");
    }
    return 0;
}

// Player::IsGroupMember -- retail 0x06d56170, ordinal 314. No validation. Equal ids answer
// true; otherwise player1's group is asked, and no group answers false.
SERVER_API int __cdecl IsGroupMember(unsigned int player1ID, unsigned int player2ID, bool& outResult) {
    if (player1ID == player2ID) { outResult = true; return 0; }
    PlayerSlot* p1 = PlayerDB_GetPlayer(player1ID);
    CPlayerGroup* grp = p1 ? p1->m_GroupPtr : nullptr;
    outResult = grp ? grp->IsMember(player2ID) : false;
    return 0;
}

// Player::RemoveFromGroup -- retail 0x06d561c0, ordinal 361. No group returns -3.
// CPlayerGroup::DelMember clears m_GroupPtr, unregisters the player and notifies the rest.
SERVER_API int __cdecl RemoveFromGroup(unsigned int playerID) {
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    CPlayerGroup* grp = p ? p->m_GroupPtr : nullptr;
    if (!grp) return -3;
    grp->DelMember(playerID);
    return 0;
}

// Player::RewardGroup -- retail 0x06d563a0, ordinal 388. The slot's group (+0x404) is read
// raw, before any bounds or occupancy test. With a group: RewardMembers. Solo: the usual
// guard, then PlayerData::AdjustCash(amount, true) (FUN_06d4f4e0) inlined. Always 0.
SERVER_API int __cdecl RewardGroup(unsigned int playerID, int amount) {
    CPlayerGroup* const group = g_Players[playerID].m_GroupPtr;
    if (group != nullptr) {
        group->RewardMembers(amount);
        return 0;
    }
    if (IsValidPlayer(playerID)) {
        g_Players[playerID].AdjustCash(amount, true);
    }
    return 0;
}

// Player::SetMsnID -- retail 0x76460, ordinal 431. Every path returns 0. Stores +0x408 /
// +0x40c; flag -> IClient slot 74 (+0x128, MISSIONSAVEA) with the client id by value;
// then IClient slot 114 (+0x1c8) unconditionally. The client interface is not null-tested.
SERVER_API int __cdecl SetMsnID(unsigned int playerID, unsigned int msnID, unsigned int subID,
                                  bool flag, unsigned int param) {
    if (!IsValidPlayer(playerID)) return 0;
    PlayerData& slot = g_Players[playerID];
    slot.m_GroupMissionID = msnID;
    slot.m_GroupMissionSetBy = subID;
    if (flag) {
        g_ClientInterface->SendServerMissionSaveA(slot.m_ClientID, param);
    }
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, msnID, subID);
    return 0;
}

// Player::GetMsnID -- retail 0x76500, ordinal 221 (slot +0x408). out is untouched for an
// invalid id; always 0.
SERVER_API int __cdecl GetMsnID(unsigned int playerID, unsigned int& outMsnID) {
    if (IsValidPlayer(playerID)) {
        outMsnID = g_Players[playerID].m_GroupMissionID;
    }
    return 0;
}

// Player::SetRank -- retail 0x76550. Stores m_RankLevel (+0x284), then IClient slot 117
// (+0x1d4) with (id, id, rank): retail passes the same id twice, by value.
SERVER_API int __cdecl SetRank(unsigned int playerID, int rank) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_RankLevel = (unsigned int)rank;
    g_ClientInterface->SendServerMiscObjUpdateRank(playerID, playerID, rank);
    return 0;
}

// Player::SetMoneyNeededToNextRank -- slot +0x288.
SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int playerID, int money) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_MoneyNeededToNextRank = money;
    return 0;
}

// Player::SetMonkey / SetRobot / SetTrent -- retail 0x76600 / 0x76650 / 0x766c0. All three
// write the session Costume at PlayerData+0x2E4 and send nothing. The literals are
// nickname ids (CreateID hashes); SetMonkey touching only m_PartIDs[0] is retail.
SERVER_API int __cdecl SetMonkey(unsigned int playerID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_Costume.m_PartIDs[0] = 0x88db0044;
    return 0;
}

SERVER_API int __cdecl SetRobot(unsigned int playerID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    p->m_Costume.m_PartIDs[0] = 0;
    p->m_Costume.m_PartIDs[1] = 0x8dffc147;
    p->m_Costume.m_PartIDs[2] = 0x9dc4c883;
    p->m_Costume.m_PartIDs[3] = 0x93582d4f;
    return 0;
}

SERVER_API int __cdecl SetTrent(unsigned int playerID) {
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (!p) return -2;
    CostumeDescriptions const* costumes = GetCostumeDescriptions();
    if (costumes != nullptr) {
        costumes->GetCostume((int)0xb8249f07, p->m_Costume);
    }
    return 0;
}

// Player::SendNNMessage -- retail 0x76720. Every failure, an invalid player included,
// returns -4. IClient slot 69 (+0x114).
SERVER_API int __cdecl SendNNMessage(unsigned int playerID, unsigned int msgID) {
    if (msgID == 0) return -4;
    if (!IsValidPlayer(playerID)) return -4;
    g_ClientInterface->SendServerSendNNMessage(playerID, msgID);
    return 0;
}

// Player::ForceLand -- retail 0x76780: IServerImpl::Dock(base, player), both by reference
// (IServer slot 91). No player validation here; it lives inside Dock. `Server` is a static
// object, so there is nothing to null-test.
SERVER_API int __cdecl ForceLand(unsigned int playerID, unsigned int baseID) {
    GetServerInterface()->Dock(baseID, playerID);
    return 0;
}

// Player::SetCostume -- retail 0x767c0 is `XOR EAX,EAX / RET`: a shipped no-op, not a port
// stub. Do not "finish" it.
SERVER_API int __cdecl SetCostume(const unsigned int& playerID, int costumeID) {
    (void)playerID; (void)costumeID;
    return 0;
}

// Player::GetGender -- retail 0x767a0 (ordinal 183): always 1, no validation.
SERVER_API int __cdecl GetGender(const unsigned int& playerID, int& outGender) {
    outGender = 1;
    return 0;
}

// Player::GetBody -- retail 0x767b0 (ordinal 158): always 0, no validation.
SERVER_API int __cdecl GetBody(const unsigned int& playerID, unsigned int& outBody) {
    outBody = 0;
    return 0;
}

// Player::GetGroupMembers -- retail 0x761f0: CPlayerGroup::StoreMemberList when grouped.
SERVER_API int __cdecl GetGroupMembers(unsigned int playerID, std::vector<unsigned int>& outMembers) {
    outMembers.clear();
    if (!IsValidPlayer(playerID)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(playerID);
    if (p && p->m_GroupPtr) {
        CPlayerGroup* grp = p->m_GroupPtr;
        grp->StoreMemberList(outMembers);
    } else {
        outMembers.push_back(playerID);
    }
    return 0;
}

// Player::SetMissionObjectives -- retail .text:06d55960. Touches no server-side mission
// log: one ServerSetMissionObjectivesInfo to IClient slot 72 (+0x120), the client
// interface untested. The entry array is an eh-vector block (count cookie + count * 0x1c);
// retail fills it without testing the pointer after a failed new.
SERVER_API int __cdecl SetMissionObjectives(const unsigned int& playerID, const unsigned int& missionID, const MissionObjective* objs, unsigned int count, const FmtStr& title, unsigned char type, const FmtStr& desc) {
    if (!IsValidPlayer(playerID)) return -2;

    ServerSetMissionObjectivesInfo payload;
    payload.missionID = missionID;
    payload.count = count;
    payload.textA = title;
    payload.missionType = type;
    payload.textB = desc;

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
            entries[i].text = objs[i].description;
            entries[i].state = objs[i].type;
        }
    }
    payload.entries = entries;

    g_ClientInterface->SendServerSetMissionObjectives(playerID, payload);

    if (entries == nullptr)
        return 0;
    unsigned char* const block = reinterpret_cast<unsigned char*>(entries) - 4;
    unsigned int const cookie = *reinterpret_cast<unsigned int*>(block);
    for (unsigned int i = cookie; i != 0; --i)
        entries[i - 1].~ServerMissionObjectiveEntry();
    operator delete(block);                                           // FUN_06d5ffb0
    return 0;
}

// Player::ReplaceMissionObjective -- retail 0x75c10. One record to IClient slot 71
// (+0x11c), the client interface untested. Nothing is written to the player slot (the
// mission log at +0x390 is not touched).
SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& playerID, const unsigned int& missionID, unsigned int index, const MissionObjective& obj) {
    if (!IsValidPlayer(playerID)) return -2;
    ServerReplaceMissionObjectiveInfo record;
    record.missionID = missionID;
    record.objectiveIndex = (unsigned char)index;
    record.text = obj.description;
    record.objectiveType = obj.type;
    g_ClientInterface->SendServerReplaceMissionObjective(playerID, record);
    return 0;
}

// Player::SetMissionObjectiveState -- retail 0x75d20, ordinal 426. One record to IClient
// slot 73 (+0x124), the client interface untested.
SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& playerID, const unsigned int& missionID, int index, unsigned int state) {
    if (!IsValidPlayer(playerID)) return -2;
    ServerMissionObjectiveStateInfo record;
    record.missionID = missionID;
    record.objectiveIndex = (unsigned char)index;
    record.state = state;
    g_ClientInterface->SendServerSetMissionObjectiveState(playerID, record);
    return 0;
}

} // namespace Player

} // namespace pub
