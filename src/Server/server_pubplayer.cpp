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
#include "../include/x86math.h"      // I3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // FPayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>     // std::memcpy (SpaceObj::Create EquipIdMaker seed)
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

// The guard every pub::Player export opens with (e.g. SetMsnID .text:06d56461):
// id != 0, id-1 < Players.MaxPlayers (DAT_06d90264), and a non-zero client id at
// PlayerData+0x348 (stride 0x418). Retail has no "active" flag; occupancy is the client id.
static bool IsValidPlayer(unsigned int player_id) {
    if (player_id == 0 || (player_id - 1) >= PlayerDB_GetMaxPlayers()) return false;
    return Players[player_id].client_id != 0;
}

namespace pub {

// ===========================================================================
// pub::Player exports. Retail pattern: the IsValidPlayer guard, then field access on
// the PlayerData slot (stride 0x418).
// ===========================================================================
namespace Player {

// Player::MarkObj -- retail 0x74970. GameObject::mark_for_player (FUN_06cef3b0) records the
// mark, then IClient::SendServerMarkObj (+0x12c, FLPACKET_SERVER_MARKOBJ). The client
// interface (DAT_06d8fb14) is not null-tested.
SERVER_API int __cdecl MarkObj(unsigned int player_id, unsigned int obj_id, int mark_type) {
    if (!IsValidPlayer(player_id)) return -2;
    GameObject* obj = Server_LookupGameObject(obj_id);
    if (!obj) return -3;
    obj->mark_for_player(player_id, mark_type);
    ::g_pClientInterface->SendServerMarkObj(player_id, obj_id, mark_type);
    return 0;
}

// Player::CfgInterfaceNotification -- retail 0x74a10. IClient::
// SendServerCfgInterfaceNotification (+0x130) with a 12-byte
// FPayloadServerCfgInterfaceNotification; retail leaves the three pad bytes unwritten,
// and so does this. The client interface is not null-tested.
SERVER_API int __cdecl CfgInterfaceNotification(unsigned int player_id, unsigned int notif_type,
                                      bool enable, int param) {
    if (!IsValidPlayer(player_id)) return -2;
    FPayloadServerCfgInterfaceNotification Payload;
    Payload.NotifType = notif_type;
    Payload.Param = static_cast<unsigned int>(param);
    Payload.bEnable = enable ? 1u : 0u;
    ::g_pClientInterface->SendServerCfgInterfaceNotification(player_id, Payload);
    return 0;
}

// Player::GetSystem -- retail 0x74a80 (slot +0x3e0).
SERVER_API int __cdecl GetSystem(const unsigned int& player_id, unsigned int& out_system_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_system_id = p->system_id;
    return 0;
}

// Player::GetShip -- retail 0x74ad0 (slot +0x3e4).
SERVER_API int __cdecl GetShip(const unsigned int& player_id, unsigned int& out_ship_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_ship_id = p->ship_object_id;
    return 0;
}

// Player::GetShipID -- retail 0x74b20 (slot +0x264).
SERVER_API int __cdecl GetShipID(const unsigned int& player_id, unsigned int& out_ship_arch) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_ship_arch = p->ship_archetype;
    return 0;
}

// Player::GetRep -- retail 0x74b70 (slot +0x318); -1 on failure.
SERVER_API int __cdecl GetRep(const unsigned int& player_id, int& out_rep) {
    out_rep = -1;
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_rep = p->rep_vibe;
    return 0;
}

// Player::GetBase -- retail 0x74bd0 (slot +0x3ec).
SERVER_API int __cdecl GetBase(const unsigned int& player_id, unsigned int& out_base_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_base_id = p->current_base;
    return 0;
}

// Player::GetLocation -- retail 0x74c20 (slot +0x3f8).
SERVER_API int __cdecl GetLocation(const unsigned int& player_id, unsigned int& out_location_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_location_id = p->current_location;
    return 0;
}

// Player::GetCharacter -- retail .text:06d54c70 (slot +0x3fc).
SERVER_API int __cdecl GetCharacter(const unsigned int& player_id, unsigned int& out_char_id) {
    if (!IsValidPlayer(player_id)) return -2;
    out_char_id = Players[player_id].character_id;
    return 0;
}

// Player::GetRelativeHealth -- retail 0x74cc0 (slot +0x268); -1.0 on failure.
SERVER_API int __cdecl GetRelativeHealth(const unsigned int& player_id, float& out_health) {
    out_health = -1.0f;
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_health = p->relative_health;
    return 0;
}

// Player::EnumerateCargo -- retail 0x74d20, over slot->equipment (+0x278). Mounted items
// are skipped. Unlike SpaceObj::EnumerateCargo, Arch2Good's answer is not tested.
SERVER_API int __cdecl EnumerateCargo(const unsigned int& player_id, CargoEnumerator& enumerator) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;

    for (std::list<EquipDesc>::const_iterator It = p->equipment.Items.begin();
         It != p->equipment.Items.end(); ++It) {
        EquipDesc const& Item = *It;
        if (Item.bEquipped)
            continue;
        unsigned int const GoodId = Arch2Good(Item.ArchId);
        enumerator.notify_cargo(GoodId, Item.Count, Item.Id);
    }
    return 0;
}

// Player::GetRemainingHoldSize -- retail 0x74db0. Goes through pub::GetCargoHoldSize (an
// unsigned dword, zero-extended by FILD qword) rather than HoldSize directly, minus
// EquipDescList::get_cargo_space_occupied of slot->equipment (+0x278).
SERVER_API int __cdecl GetRemainingHoldSize(const unsigned int& player_id, float& out_remaining) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;

    unsigned int HoldSize = 0;
    pub::GetCargoHoldSize(p->ship_archetype, HoldSize);
    out_remaining = (float)HoldSize - p->equipment.get_cargo_space_occupied();
    return 0;
}

// Player::AddCargo -- retail 0x74e90. In space: StarSystem::add_cargo (FUN_06d0e8d0) on the
// ship's system. Docked (no ship object): PlayerData::add_equipment (FUN_06d4efc0) into the
// cargo bay.
// mission_flag: docked it is only FUN_06d4efc0's "do not combine with an existing stack"
// byte; in space it also becomes EquipDesc::bMission (direct byte store at .text:06d0eadd).
SERVER_API int __cdecl AddCargo(const unsigned int& player_id, const unsigned int& good_id,
                     unsigned int quantity, float health, bool mission_flag) {
    if (!IsValidPlayer(player_id)) return -2;
    // Retail's compares reject NaN as well, hence the negated tests.
    if (!(health >= 0.0f)) return -4;
    if (!(health <= 1.0f)) return -4;
    PlayerSlot* p = &Players[player_id];

    if (p->ship_object_id != 0) {
        // A failed lookup is the only -2. The system is used untested (null for an
        // in-transit ship, as in retail).
        GameObject* ShipObj = nullptr;
        StarSystem* ShipSys = nullptr;
        if (!Server_FindObject(p->ship_object_id, ShipObj, ShipSys))
            return -2;
        // Good2Arch only after the lookup succeeded.
        ShipSys->add_cargo(ShipObj, Good2Arch(good_id), quantity, health,
                           mission_flag);
        return 0;
    }

    unsigned int const ArchId = Good2Arch(good_id);
    p->add_equipment(ArchId, EquipDesc::CARGO_BAY_HP_NAME,
                     (int)quantity, health, /*bEquipped*/false,
                     mission_flag, /*bNotify*/true);
    return 0;
}

// Player::RemoveCargo -- retail 0x74fb0. In space: StarSystem::remove_cargo (FUN_06d0ebf0,
// three stack args) on the ship's system, used untested; a failed lookup is the only -2.
// Docked: the tail is PlayerData::remove_equipment (FUN_06d4f100) inlined, so the port
// calls the shared helper.
SERVER_API int __cdecl RemoveCargo(const unsigned int& player_id, unsigned short cargo_slot, unsigned int quantity) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = &Players[player_id];

    if (p->ship_object_id != 0) {
        GameObject* ShipObj = nullptr;
        StarSystem* ShipSys = nullptr;
        if (!Server_FindObject(p->ship_object_id, ShipObj, ShipSys))
            return -2;
        ShipSys->remove_cargo(ShipObj, cargo_slot, (int)quantity);
        return 0;
    }

    p->remove_equipment(cargo_slot, (int)quantity, /*bNotify*/true);
    return 0;
}

// Player::SetShipAndLoadout -- retail 0x750a0. set_ship_arch (FUN_06d4ec10), then a local
// list copy of the vector with every id reset to SUBOBJ_ID_NONE, so load_equipment
// (FUN_06d4eeb0) mints a fresh EquipIdMaker id for each item.
SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& player_id, unsigned int ship_arch,
                                          const EquipDescVector& equip_desc_vector) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;

    p->set_ship_arch(ship_arch);

    EquipDescList Fresh;
    for (EquipDesc const* It = equip_desc_vector.Begin; It != equip_desc_vector.End; ++It) {
        EquipDesc Copy(*It);
        Copy.set_id(SUBOBJ_ID_NONE);
        Fresh.add_equipment_item(Copy, false);
    }
    p->load_equipment(Fresh);
    return 0;
}

// Player::GetRank -- retail 0x75220 (slot +0x284).
SERVER_API int __cdecl GetRank(const unsigned int& player_id, int& out_rank) {
    out_rank = 0;
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_rank = (int)p->rank_level;
    return 0;
}

// Player::GetMoneyNeededToNextRank -- retail 0x75280 (slot +0x288).
SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& player_id, int& out_money) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    out_money = p->money_needed_to_next_rank;
    return 0;
}

// Player::GetAssetValue -- retail 0x752d0. Ship value is find_by_ship_arch (not
// find_by_archetype) price * 0.8f (.rdata:06d6ae78). Each item of slot->equipment (+0x278):
// combinable (GoodInfo+0x70) -> Count * price; otherwise ftol(Health * price) * Count *
// 0.3f (.rdata:06d6ae7c). FUN_06d4faf0 splits on the same flag with the same 0.3f.
SERVER_API int __cdecl GetAssetValue(const unsigned int& player_id, float& out_value) {
    out_value = 0.0f;
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;

    unsigned int const ship_arch = p->ship_archetype;
    if ((ship_arch & 0x3fffffffu) == 0) return -2;

    GoodInfoList* good_list = GoodList_get();
    if (!good_list) return -2;

    const GoodInfo* ship_good = good_list->find_by_ship_arch(ship_arch);
    if (!ship_good) return -2;

    out_value = 0.8f * ship_good->Price;

    for (std::list<EquipDesc>::const_iterator It = p->equipment.Items.begin();
         It != p->equipment.Items.end(); ++It) {
        EquipDesc const& Item = *It;
        if ((Item.ArchId & 0x3fffffffu) == 0) continue;
        const GoodInfo* item_good = GoodList::find_by_archetype(Item.ArchId);
        if (!item_good) continue;

        if (item_good->bCombinable) {
            out_value += (float)Item.Count * item_good->Price;
        } else {
            int const Unit = (int)(Item.Health * item_good->Price);
            out_value += (float)(Unit * Item.Count) * 0.3f;
        }
    }
    return 0;
}

// Player::AdjustCash (0x06d553c0) -- PlayerData::AdjustCash (0x06d4f4e0) inlined with its
// bool folded to true, so the running total at +0x320 always accumulates (even when the
// MP gate below skips the rest).
SERVER_API int __cdecl AdjustCash(const unsigned int& player_id, int amount) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    // The client id doubles as retail's "slot occupied" flag.
    if (p->client_id == 0) return -2;

    p->total_earned += amount;
    int new_cash = p->cash + amount;

    // +0x64 is the selected character id (server_playerdata.h): an MP server only
    // adjusts the cash of a session that has picked a character. Skips the clamp, the
    // store and both notifications, yet returns 0.
    if (IsMPServer() && !p->selected_character.is_valid()) return 0;

    if (new_cash < 0) new_cash = 0;
    else if (new_cash > 999999999) new_cash = 999999999;
    p->cash = new_cash;

    // IClient +0x134; the client interface is not null-tested.
    ::g_pClientInterface->SendServerSetCash(p->client_id, new_cash);
    // FUN_06d43650(0, &client_id): message 0 broadcast to every controller.
    Server_ControllerDispatch(0, pub::Controller::EMessage::PlayerWorthChanged, &p->client_id);
    return 0;
}

// Player::InspectCash (0x06d55480) -- reads +0x31c and clamps it on the way out without
// writing it back. Same slot-occupied gate as AdjustCash; out_cash is zeroed first.
SERVER_API int __cdecl InspectCash(const unsigned int& player_id, int& out_cash) {
    out_cash = 0;
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    if (p->client_id == 0) return -2;
    int cash = p->cash;
    if (cash < 0) cash = 0;
    if (cash > 999999999) cash = 999999999;
    out_cash = cash;
    return 0;
}

// Player::SetInitialPos -- retail 0x75500 (slot +0x350).
SERVER_API int __cdecl SetInitialPos(const unsigned int& player_id, const Vector& pos) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->initial_pos.x = pos.x;
    p->initial_pos.y = pos.y;
    p->initial_pos.z = pos.z;
    return 0;
}

// Player::SetInitialOrnt -- retail 0x75560 (slot +0x35c, nine dwords).
SERVER_API int __cdecl SetInitialOrnt(const unsigned int& player_id, const Matrix& orient) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    for (int i = 0; i < 9; i++) {
        (&p->initial_ornt.E[0][0])[i] = (&orient.E[0][0])[i];
    }
    return 0;
}

// Player::GetNumKills -- retail 0x755c0 (slot +0x334); -1 on failure.
SERVER_API int __cdecl GetNumKills(const unsigned int& player_id, int& out_kills) {
    if (!IsValidPlayer(player_id)) { out_kills = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) { out_kills = -1; return -2; }
    out_kills = p->num_kills;
    return 0;
}

// Player::SetNumKills -- retail 0x06d55620. Store at +0x334, then IClient +0x138
// (FLPACKET_SERVER_SETNUMKILLS) with the client id passed by address.
SERVER_API int __cdecl SetNumKills(const unsigned int& player_id, int kills) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->num_kills = kills;
    ::g_pClientInterface->SendServerSetNumKills(p->client_id, kills);
    return 0;
}

// Player::GetNumMissionSuccesses -- retail 0x75690 (slot +0x338); -1 on failure.
SERVER_API int __cdecl GetNumMissionSuccesses(const unsigned int& player_id, int& out_count) {
    if (!IsValidPlayer(player_id)) { out_count = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) { out_count = -1; return -2; }
    out_count = p->num_mission_successes;
    return 0;
}

// Player::SetNumMissionSuccesses -- retail 0x06d556f0. As SetNumKills: +0x338, then
// IClient +0x13c (FLPACKET_SERVER_SETMISSIONSUCCESSES).
SERVER_API int __cdecl SetNumMissionSuccesses(const unsigned int& player_id, int count) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->num_mission_successes = count;
    ::g_pClientInterface->SendServerSetMissionSuccesses(p->client_id, count);
    return 0;
}

// Player::GetNumMissionFailures -- retail 0x75760 (slot +0x33c); -1 on failure.
SERVER_API int __cdecl GetNumMissionFailures(const unsigned int& player_id, int& out_count) {
    if (!IsValidPlayer(player_id)) { out_count = -1; return -2; }
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) { out_count = -1; return -2; }
    out_count = p->num_mission_failures;
    return 0;
}

// Player::SetNumMissionFailures -- retail 0x06d557c0. As SetNumKills: +0x33c, then
// IClient +0x140 (FLPACKET_SERVER_SETMISSIONFAILURES).
SERVER_API int __cdecl SetNumMissionFailures(const unsigned int& player_id, int count) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->num_mission_failures = count;
    ::g_pClientInterface->SendServerSetMissionFailures(p->client_id, count);
    return 0;
}

// Player::DisplayMissionMessage -- retail 0x75830, ordinal 109. Message type 0 sets
// bSkipNextAutosave (+0x340). Broadcast goes to the player's group (+0x404) when there
// is one; otherwise IClient slot 70 (+0x118), the client interface untested.
SERVER_API int __cdecl DisplayMissionMessage(const unsigned int& player_id, const FmtStr& fmt_str,
                                               MissionMessageType msg_type, bool broadcast) {
    if (!IsValidPlayer(player_id)) return -2;
    CSetMissionMessage Record;
    Record.Text = fmt_str;
    Record.Type = static_cast<unsigned int>(msg_type);
    if (msg_type == 0) {
        Players[player_id].bSkipNextAutosave = 1;
    }
    CPlayerGroup* const Group = Players[player_id].group_ptr;
    if (broadcast && Group != nullptr) {
        Group->SetMissionMessage(Record);
    } else {
        ::g_pClientInterface->SendServerSetMissionMessage(player_id, Record);
    }
    return 0;
}

// Player::SetStoryCue -- retail 0x75d90. IClient slot 90 (+0x168,
// FLPACKET_SERVER_SET_STORY_CUE) with both arguments by address. Nothing is stored on
// the player slot.
SERVER_API int __cdecl SetStoryCue(const unsigned int& player_id, unsigned int cue_id) {
    if (!IsValidPlayer(player_id)) return -2;
    ::g_pClientInterface->SendServerSetStoryCue(player_id, cue_id);
    return 0;
}

// Player::PopUpDialog -- retail 0x06d55df0. No player validation; IClient +0x17c
// (FLPACKET_COMMON_POP_UP_DIALOG); always 0.
SERVER_API int __cdecl PopUpDialog(unsigned int player_id, const FmtStr& title, const FmtStr& text, unsigned int param) {
    ::g_pClientInterface->SendCommonPopUpDialog(player_id, title, text, param);
    return 0;
}

// Player::ReturnBestPath -- retail 0x06d55e20. IClient +0x174
// (FLPACKET_COMMON_REQUEST_BEST_PATH). No validation, always 0.
SERVER_API int __cdecl ReturnBestPath(unsigned int player_id, unsigned char* data, int data_len) {
    ::g_pClientInterface->SendCommonRequestBestPath(player_id, data, (unsigned int)data_len);
    return 0;
}

// Player::ReturnPlayerStats -- retail 0x06d55e40. IClient +0x178
// (FLPACKET_COMMON_REQUEST_PLAYER_STATS). No validation, always 0.
SERVER_API int __cdecl ReturnPlayerStats(unsigned int player_id, unsigned char* data, int data_len) {
    ::g_pClientInterface->SendCommonRequestPlayerStats(player_id, data, (unsigned int)data_len);
    return 0;
}

SERVER_API int __cdecl SetCamera(unsigned int player_id, const Transform& transform, float fov, float aspect) {
    if (!IsValidPlayer(player_id)) return -2;

    FPayloadServerSetCamera Block;
    Block.Position = transform.Translation;

    // No null test on the engine and no seed for the quaternion (the call writes all
    // four dwords). Retail passes &transform, which works because Rotation is at +0x00.
    Server_MathEngine()->MatrixToQuaternion(Block.Orient, transform.Rotation);

    Block.Fov = fov;
    Block.Aspect = aspect;

    // The client interface is not null-tested.
    ::g_pClientInterface->SendServerSetCamera(player_id, Block);
    return 0;
}

// Player::RevertCamera -- retail 0x75f30. IClient +0x164 (FLPACKET_SERVER_REVERT_CAMERA),
// player id by address.
SERVER_API int __cdecl RevertCamera(unsigned int player_id) {
    if (!IsValidPlayer(player_id)) return -2;
    ::g_pClientInterface->SendServerRevertCamera(player_id);
    return 0;
}

// Player::LoadHint -- retail 0x06d55f80. IClient +0x144 (FLPACKET_SERVER_LOADHINT), id by
// address. No validation: neither the client interface nor the hint is tested; always 0.
SERVER_API int __cdecl LoadHint(unsigned int player_id, BaseHint* hint) {
    ::g_pClientInterface->SendServerLoadHint(player_id, hint);
    return 0;
}

// Player::GetGroupSize -- retail 0x06d55fa0, ordinal 192. No player validation; no group
// means a party of one. Always 0.
SERVER_API int __cdecl GetGroupSize(unsigned int player_id, unsigned int& out_size) {
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    CPlayerGroup* grp = p ? p->group_ptr : nullptr;
    if (grp) {
        out_size = grp->GetMemberCount();
    } else {
        out_size = 1;
    }
    return 0;
}

// Player::GetName -- retail 0x75fe0 (ordinal 222). Retail's string is VC6's
// basic_string<unsigned short>; std::wstring here. Every path returns 0; an invalid id
// leaves the string untouched. PlayerDB::GetActiveCharacterName is inlined in retail.
SERVER_API int __cdecl GetName(unsigned int player_id, std::wstring& out_name) {
    if (!IsValidPlayer(player_id)) return 0;
    const wchar_t* Name = Players.GetActiveCharacterName(player_id);
    if (Name != nullptr) {
        out_name.assign(Name);
    } else {
        out_name.assign(L"<bad name>");
    }
    return 0;
}

// Player::IsGroupMember -- retail 0x06d56170, ordinal 314. No validation. Equal ids answer
// true; otherwise player1's group is asked, and no group answers false.
SERVER_API int __cdecl IsGroupMember(unsigned int player1_id, unsigned int player2_id, bool& out_result) {
    if (player1_id == player2_id) { out_result = true; return 0; }
    PlayerSlot* p1 = PlayerDB_GetPlayer(player1_id);
    CPlayerGroup* grp = p1 ? p1->group_ptr : nullptr;
    out_result = grp ? grp->IsMember(player2_id) : false;
    return 0;
}

// Player::RemoveFromGroup -- retail 0x06d561c0, ordinal 361. No group returns -3.
// CPlayerGroup::DelMember clears group_ptr, unregisters the player and notifies the rest.
SERVER_API int __cdecl RemoveFromGroup(unsigned int player_id) {
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    CPlayerGroup* grp = p ? p->group_ptr : nullptr;
    if (!grp) return -3;
    grp->DelMember(player_id);
    return 0;
}

// Player::RewardGroup -- retail 0x06d563a0, ordinal 388. The slot's group (+0x404) is read
// raw, before any bounds or occupancy test. With a group: RewardMembers. Solo: the usual
// guard, then PlayerData::AdjustCash(amount, true) (FUN_06d4f4e0) inlined. Always 0.
SERVER_API int __cdecl RewardGroup(unsigned int player_id, int amount) {
    CPlayerGroup* const Group = Players[player_id].group_ptr;
    if (Group != nullptr) {
        Group->RewardMembers(amount);
        return 0;
    }
    if (IsValidPlayer(player_id)) {
        Players[player_id].adjust_cash(amount, true);
    }
    return 0;
}

// Player::SetMsnID -- retail 0x76460, ordinal 431. Every path returns 0. Stores +0x408 /
// +0x40c; flag -> IClient slot 74 (+0x128, MISSIONSAVEA) with the client id by value;
// then IClient slot 114 (+0x1c8) unconditionally. The client interface is not null-tested.
SERVER_API int __cdecl SetMsnID(unsigned int player_id, unsigned int msn_id, unsigned int sub_id,
                                  bool flag, unsigned int param) {
    if (!IsValidPlayer(player_id)) return 0;
    PlayerData& Slot = Players[player_id];
    Slot.group_mission_id = msn_id;
    Slot.group_mission_set_by = sub_id;
    if (flag) {
        ::g_pClientInterface->SendServerMissionSaveA(Slot.client_id, param);
    }
    ::g_pClientInterface->SendServerMiscObjUpdateMission(player_id, msn_id, sub_id);
    return 0;
}

// Player::GetMsnID -- retail 0x76500, ordinal 221 (slot +0x408). out is untouched for an
// invalid id; always 0.
SERVER_API int __cdecl GetMsnID(unsigned int player_id, unsigned int& out_msn_id) {
    if (IsValidPlayer(player_id)) {
        out_msn_id = Players[player_id].group_mission_id;
    }
    return 0;
}

// Player::SetRank -- retail 0x76550. Stores rank_level (+0x284), then IClient slot 117
// (+0x1d4) with (id, id, rank): retail passes the same id twice, by value.
SERVER_API int __cdecl SetRank(unsigned int player_id, int rank) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->rank_level = (unsigned int)rank;
    ::g_pClientInterface->SendServerMiscObjUpdateRank(player_id, player_id, rank);
    return 0;
}

// Player::SetMoneyNeededToNextRank -- slot +0x288.
SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int player_id, int money) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->money_needed_to_next_rank = money;
    return 0;
}

// Player::SetMonkey / SetRobot / SetTrent -- retail 0x76600 / 0x76650 / 0x766c0. All three
// write the session Costume at PlayerData+0x2E4 and send nothing. The literals are
// nickname ids (CreateID hashes); SetMonkey touching only PartIds[0] is retail.
SERVER_API int __cdecl SetMonkey(unsigned int player_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->costume.PartIds[0] = 0x88db0044u;
    return 0;
}

SERVER_API int __cdecl SetRobot(unsigned int player_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    p->costume.PartIds[0] = 0u;
    p->costume.PartIds[1] = 0x8dffc147u;
    p->costume.PartIds[2] = 0x9dc4c883u;
    p->costume.PartIds[3] = 0x93582d4fu;
    return 0;
}

SERVER_API int __cdecl SetTrent(unsigned int player_id) {
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (!p) return -2;
    CostumeDescriptions const* Costumes = GetCostumeDescriptions();
    if (Costumes != nullptr) {
        Costumes->get_costume((int)0xb8249f07u, p->costume);
    }
    return 0;
}

// Player::SendNNMessage -- retail 0x76720. Every failure, an invalid player included,
// returns -4. IClient slot 69 (+0x114).
SERVER_API int __cdecl SendNNMessage(unsigned int player_id, unsigned int msg_id) {
    if (msg_id == 0) return -4;
    if (!IsValidPlayer(player_id)) return -4;
    ::g_pClientInterface->SendServerSendNNMessage(player_id, msg_id);
    return 0;
}

// Player::ForceLand -- retail 0x76780: IServerImpl::Dock(base, player), both by reference
// (IServer slot 91). No player validation here; it lives inside Dock. `Server` is a static
// object, so there is nothing to null-test.
SERVER_API int __cdecl ForceLand(unsigned int player_id, unsigned int base_id) {
    ::GetServerInterface()->Dock(base_id, player_id);
    return 0;
}

// Player::SetCostume -- retail 0x767c0 is `XOR EAX,EAX / RET`: a shipped no-op, not a port
// stub. Do not "finish" it.
SERVER_API int __cdecl SetCostume(const unsigned int& player_id, int costume_id) {
    (void)player_id; (void)costume_id;
    return 0;
}

// Player::GetGender -- retail 0x767a0 (ordinal 183): always 1, no validation.
SERVER_API int __cdecl GetGender(const unsigned int& player_id, int& out_gender) {
    out_gender = 1;
    return 0;
}

// Player::GetBody -- retail 0x767b0 (ordinal 158): always 0, no validation.
SERVER_API int __cdecl GetBody(const unsigned int& player_id, unsigned int& out_body) {
    out_body = 0;
    return 0;
}

// Player::GetGroupMembers -- retail 0x761f0: CPlayerGroup::StoreMemberList when grouped.
SERVER_API int __cdecl GetGroupMembers(unsigned int player_id, std::vector<unsigned int>& out_members) {
    out_members.clear();
    if (!IsValidPlayer(player_id)) return -2;
    PlayerSlot* p = PlayerDB_GetPlayer(player_id);
    if (p && p->group_ptr) {
        CPlayerGroup* grp = p->group_ptr;
        grp->StoreMemberList(out_members);
    } else {
        out_members.push_back(player_id);
    }
    return 0;
}

// Player::SetMissionObjectives -- retail .text:06d55960. Touches no server-side mission
// log: one FServerSetMissionObjectivesInfo to IClient slot 72 (+0x120), the client
// interface untested. The entry array is an eh-vector block (count cookie + count * 0x1c);
// retail fills it without testing the pointer after a failed new.
SERVER_API int __cdecl SetMissionObjectives(const unsigned int& player_id, const unsigned int& mission_id, const MissionObjective* objs, unsigned int count, const FmtStr& title, unsigned char type, const FmtStr& desc) {
    if (!IsValidPlayer(player_id)) return -2;

    FServerSetMissionObjectivesInfo Payload;
    Payload.MissionId = mission_id;
    Payload.Count = count;
    Payload.TextA = title;
    Payload.MissionType = type;
    Payload.TextB = desc;

    FServerMissionObjectiveEntry* Entries = nullptr;
    if (count != 0) {
        unsigned char* const Block = static_cast<unsigned char*>(
            operator new(count * sizeof(FServerMissionObjectiveEntry) + 4));
        if (Block != nullptr) {
            *reinterpret_cast<unsigned int*>(Block) = count;
            Entries = reinterpret_cast<FServerMissionObjectiveEntry*>(Block + 4);
            for (unsigned int I = 0; I < count; ++I)
                new (&Entries[I]) FServerMissionObjectiveEntry;
        }
        for (unsigned int I = 0; I < count; ++I) {
            Entries[I].Text = objs[I].Description;
            Entries[I].State = objs[I].Type;
        }
    }
    Payload.Entries = Entries;

    ::g_pClientInterface->SendServerSetMissionObjectives(player_id, Payload);

    if (Entries != nullptr) {
        unsigned char* const Block = reinterpret_cast<unsigned char*>(Entries) - 4;
        unsigned int const Cookie = *reinterpret_cast<unsigned int*>(Block);
        for (unsigned int I = Cookie; I != 0; --I)
            Entries[I - 1].~FServerMissionObjectiveEntry();
        operator delete(Block);                                           // FUN_06d5ffb0
    }
    return 0;
}

// Player::ReplaceMissionObjective -- retail 0x75c10. One record to IClient slot 71
// (+0x11c), the client interface untested. Nothing is written to the player slot (the
// mission log at +0x390 is not touched).
SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& player_id, const unsigned int& mission_id, unsigned int index, const MissionObjective& obj) {
    if (!IsValidPlayer(player_id)) return -2;
    FServerReplaceMissionObjectiveInfo Record;
    Record.MissionId = mission_id;
    Record.ObjectiveIndex = static_cast<unsigned char>(index);
    Record.Text = obj.Description;
    Record.ObjectiveType = obj.Type;
    ::g_pClientInterface->SendServerReplaceMissionObjective(player_id, Record);
    return 0;
}

// Player::SetMissionObjectiveState -- retail 0x75d20, ordinal 426. One record to IClient
// slot 73 (+0x124), the client interface untested.
SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& player_id, const unsigned int& mission_id, int index, unsigned int state) {
    if (!IsValidPlayer(player_id)) return -2;
    FServerMissionObjectiveStateInfo Record;
    Record.MissionId = mission_id;
    Record.ObjectiveIndex = static_cast<unsigned char>(index);
    Record.State = state;
    ::g_pClientInterface->SendServerSetMissionObjectiveState(player_id, Record);
    return 0;
}

} // namespace Player

} // namespace pub
