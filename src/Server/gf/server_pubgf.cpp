// The pub::GF exports: base and location lookup, characters and their behaviours, character
// placements in rooms, mission-vendor offers, news broadcasts and ambient scripts.
//
// Retail: Server.dll.

#include "../../include/server_pub.h"
#include "../../include/common_id.h"
#include "../../include/common_goods.h"
#include "../../include/common_universe.h"
#include "../../include/common_archetype.h"
#include "../../include/common_reputation.h"
#include "../../include/common_iface.h"
#include "../../include/common_cobjdb.h"
#include "../../include/server_playerdata.h"
#include "../../include/server_exports.h"
#include "../../include/server_basedb.h"
#include "../../include/common_physys.h"
#include "../../include/server_sysdb.h"
#include "../../include/common_misc.h"
#include "../../include/common_net.h"      // IsMPServer (AdjustCash's gate)
#include "../../include/common_newchar.h"   // RtcSlider::get_slider (pub::GF::GetRtcPerformanceSlider)
#include "../../include/rpc_iclient.h"
#include "../../include/common_casteroid.h"
#include "../server_internal.h"
#include <windows.h>
#include <cstring>     // std::memcpy (SpaceObj::Create EquipIdMaker seed)

// ===========================================================================
// pub::GF exports (Game Framework) -- gf/pubGF.cpp. Every object the family
// creates lives in the BaseDB (FUN_06d15650 = GetBaseDB(), src/Server/server_basedb.cpp).
// ===========================================================================

namespace pub {
namespace GF {

// ---- FindBase / FindLocation / GetSpaceflightLocation ----

// pub::GF::FindBase -- retail 0x37ca0 -> FUN_06d141f0, a bare CreateID. No null test.
SERVER_API unsigned int __cdecl FindBase(const char* name) {
    return CreateID(name);
}

// pub::GF::FindLocation -- retail 0x37cc0 -> FUN_06d14210, a bare MakeLocationID. No null
// test.
SERVER_API unsigned int __cdecl FindLocation(unsigned int baseID, const char* name) {
    return MakeLocationID(baseID, name);
}

// pub::GF::GetSpaceflightLocation -- retail 0x37ce0: Common's SpaceflightLocationID data
// export (CreateID("Spaceflight"), common_misc.cpp).
SERVER_API unsigned int __cdecl GetSpaceflightLocation() {
    return g_SpaceflightLocationID.m_ID;
}

// ---- GetBasePosition ----

// pub::GF::GetBasePosition -- retail .text:06d17d20. Single-entry memo cache DAT_06d8e578
// (base id) + DAT_06d8e57c/580/584 (the Vector), reset by LAB_06d17cf0.
static unsigned int g_CachedBasePosID = 0;

static Vector g_CachedBasePos = { 0, 0, 0 };

// Both ids are `unsigned int const&` (?GetBasePosition@GF@pub@@YAHABI0AAVVector@@@Z). The
// base id is tested before the system id; get_system is not null-tested. Walks the
// system's objects (ISystem slots 15/16) for one whose dock_with (+0x80) is the base.
SERVER_API int __cdecl GetBasePosition(const unsigned int& systemID, const unsigned int& baseID, Vector& outPos) {
    if ((baseID & 0x3fffffff) == 0) return -2;
    if ((systemID & 0x3fffffff) == 0) return -2;

    if (baseID == g_CachedBasePosID) {
        outPos = g_CachedBasePos;
        return 0;
    }

    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    Universe::SystemObject record;
    record.nickname.length = 0;
    record.nickname.data[0] = '\0';
    record.reputation.length = 0;
    record.reputation.data[0] = '\0';
    record.nextRing.length = 0;
    record.nextRing.data[0] = '\0';
    record.prevRing.length = 0;
    record.prevRing.data[0] = '\0';

    unsigned int const count = (unsigned int)sys->GetObjectCount();
    for (unsigned int index = 0; index < count; ++index) {
        if (!sys->GetSystemObject(index, &record)) continue;
        if (record.dockWith != baseID) continue;
        g_CachedBasePosID = baseID;
        g_CachedBasePos = record.pos;
        outPos = record.pos;
        return 0;
    }
    return -2;
}

// ---- Costume / BodyPart / Accessory ----

// pub::GF::GetCostumeByID -- retail .text:06d17e70. No null test.
SERVER_API void __cdecl GetCostumeByID(int id, Costume& outCostume) {
    GetCostumeDescriptions()->GetCostume(id, outCostume);
}

// pub::GF::GetBodyPart -- retail .text:06d17e90. A hit returns the record's first dword.
// No null tests.
SERVER_API int __cdecl GetBodyPart(const char* name, int typeID) {
    Bodypart const* bp = GetCostumeDescriptions()->FindBodypart(typeID, name);
    if (bp) return *(int const*)bp;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find bodypart %s\n",
          "E:\\FL\\Scratch\\Source\\Server\\gf\\pubGF.cpp", 0x78, name);
    return 0;
}

// pub::GF::GetAccessory -- retail .text:06d17ee0. As GetBodyPart over find_accessory.
SERVER_API int __cdecl GetAccessory(const char* name) {
    Accessory const* acc = GetCostumeDescriptions()->FindAccessory(name);
    if (acc) return *(int const*)acc;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find accessory %s\n",
          "E:\\FL\\Scratch\\Source\\Server\\gf\\pubGF.cpp", 0x87, name);
    return 0;
}

// ---- Character Create/Destroy/SetBehavior ----

// pub::GF::CharacterCreate -- retail .text:06d17f30. BaseDB::CreateCharacter
// (FUN_06d14870) with description+0x50 as the session filter.
SERVER_API unsigned int __cdecl CharacterCreate(const CharacterDescription& description) {
    CharacterProperties props;
    props.Init(description);
    return (unsigned int)GetBaseDB()->CreateCharacter(props, description.filter);
}

// pub::GF::CharacterDestroy -- retail .text:06d17fb0 (DestroyCharacter is FUN_06d149c0).
// No null test of the pointer.
SERVER_API void __cdecl CharacterDestroy(unsigned int* handle) {
    if ((*handle & 0x3fffffff) != 0) {
        GetBaseDB()->DestroyCharacter(*handle);
        *handle = 0;
    }
}

// pub::GF::CharacterSetBehavior -- retail .text:06d17fe0 (FUN_06d14ac0, unconditional).
SERVER_API void __cdecl CharacterSetBehavior(unsigned int characterID, unsigned long behaviorHandle) {
    GetBaseDB()->SetCharacterBehavior(characterID, behaviorHandle);
}

// ---- CharacterBehavior Create/Destroy ----

// pub::GF::CharacterBehaviorCreate -- retail .text:06d18000. BaseDB::CreateBehavior
// (FUN_06d14b70) with description+0x25c as the session filter.
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(const CharacterBehaviorDescription& description) {
    ScriptBehavior behavior;
    behavior.Init(description);
    return GetBaseDB()->CreateBehavior(behavior, description.filter);
}

// pub::GF::CharacterBehaviorDestroy -- retail .text:06d18090 (DestroyBehavior is
// FUN_06d14cc0); -1 is the empty handle.
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyBehavior(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// pub::GF::GetCostumeSkeletonGender -- retail .text:06d180c0. No null test.
SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& desc, int& outGender) {
    outGender = GetCostumeDescriptions()->GetCostumeGender(desc);
    return 0;
}

// ---- Character Placement functions ----
// All go through BaseDB::FindLocation (FUN_06d14170; a miss FDUMPs 'Location %u is
// invalid' and returns), then a FUN_06d127xx helper that reads the RoomData [entry+0x8]
// unchecked. The placement helpers index the vector with no bounds or element null test.

// pub::GF::GetNumCharacterPlacements -- retail 0x380e0 (FUN_06d12720: RoomData+0x178/0x17C).
SERVER_API int __cdecl GetNumCharacterPlacements(unsigned int locationID) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return 0;
    RoomData* room = entry->m_Data;
    return (int)room->m_CharacterPlacements.size();
}

// pub::GF::GetCharacterPlacementByName -- retail 0x38100 (FUN_06d12740). Only the record's
// name pointer is null-tested; `name` goes straight to stricmp.
SERVER_API int __cdecl GetCharacterPlacementByName(unsigned int locationID, const char* name, int& outIndex) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return -2;
    RoomData* room = entry->m_Data;
    for (unsigned int i = 0; i < room->m_CharacterPlacements.size(); i++) {
        CharPlaceInfo* cp = room->m_CharacterPlacements[i];
        if (cp->m_Name && _stricmp(cp->m_Name, name) == 0) {
            outIndex = (int)i;
            return 0;
        }
    }
    outIndex = -1;
    return -3;
}

// pub::GF::GetCharacterPlacementName -- retail 0x38140 (FUN_06d127b0). Returns the name
// (record +0x00) as-is, null included.
SERVER_API const char* __cdecl GetCharacterPlacementName(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return "";
    RoomData* room = entry->m_Data;
    return room->m_CharacterPlacements[index]->m_Name;
}

// pub::GF::GetCharacterPlacementOccupancy -- retail 0x38170. CharPlaceInfo+0x34 m_CharType
// (-1 none, 0 npc, 1 pc, 2 rpc; see common_goods.h and RoomData::read_set_script).
SERVER_API unsigned long __cdecl GetCharacterPlacementOccupancy(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return 0;
    RoomData* room = entry->m_Data;
    return (unsigned long)room->m_CharacterPlacements[index]->m_CharType;
}

// pub::GF::GetCharacterPlacementPosture -- retail 0x381a0. CharPlaceInfo+0x38 Posture
// (0 stand, 1 sitlow, 2 sithigh, 3 special, -1 unset).
SERVER_API int __cdecl GetCharacterPlacementPosture(unsigned int locationID, int index, unsigned long& outPosture) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return -2;
    RoomData* room = entry->m_Data;
    outPosture = (unsigned long)room->m_CharacterPlacements[index]->m_Posture;
    return 0;
}

// pub::GF::IsCharacterPlacementNormal -- retail 0x381e0. CharPlaceInfo+0x3C m_ZoneScript
// (0 = "zg/" zone-group prefix = normal, 1 = "zs/" zone-script prefix = special).
SERVER_API bool __cdecl IsCharacterPlacementNormal(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return true;
    RoomData* room = entry->m_Data;
    return room->m_CharacterPlacements[index]->m_ZoneScript == 0;
}

// pub::GF::IsCharacterPlacementSpecial -- retail 0x38210 (m_ZoneScript == 1).
SERVER_API bool __cdecl IsCharacterPlacementSpecial(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData* room = entry->m_Data;
    return room->m_CharacterPlacements[index]->m_ZoneScript == 1;
}

// pub::GF::EnumerateCharacterPlacementIni -- retail 0x38250 (FUN_06d12850). The mangled
// name's trailing `1` repeats PAX, so the context is a void*. No callback null test.
// retail: EnumerateCharacterPlacementIni
SERVER_API void __cdecl EnumerateCharacterPlacementINI(unsigned int locationID,
    void (__cdecl *callback)(int, INIReader*, void*), void* context) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return;
    RoomData* room = entry->m_Data;
    room->EnumerateCharacterPlacementINI(callback, context);
}

// pub::GF::GetCharacterOnPlacement -- retail .text:06d18280 (FUN_06d127d0).
SERVER_API unsigned int __cdecl GetCharacterOnPlacement(unsigned int locationID, unsigned int filterID, int placementIndex) {
    RoomEntry* room = GetBaseDB()->FindLocation(locationID);
    if (!room) return 0;
    return room->GetCharacterOnPlacement(filterID, placementIndex);
}

// pub::GF::GetCharacterPlacementProperties -- retail 0x382b0. Only the placement name is
// null-tested; out_props is not.
SERVER_API bool __cdecl GetCharacterPlacementProperties(unsigned int locationID, int index, SetpointProperties* outProps) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData* room = entry->m_Data;
    CharPlaceInfo* cp = room->m_CharacterPlacements[index];
    if (!cp->m_Name) return false;
    outProps->ExtractFromName(cp->m_Name);
    return outProps->m_Valid != 0;
}

// pub::GF::FormCharacterPlacementName -- retail .text:06d18300, a tail jump to
// SetpointProperties::combine_to_name; no null test.
SERVER_API const char* __cdecl FormCharacterPlacementName(SetpointProperties const* props) {
    return props->CombineToName();
}

// ---- MissionVendor ----

// pub::GF::MissionVendorOfferCreate -- retail .text:06d18310. BaseDB::CreateMissionVendor
// (FUN_06d14dc0) with description+0x5c as the session filter.
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(const MissionVendorOfferDescription& description) {
    MissionVendorProperties props;
    props.Init(description);
    return GetBaseDB()->CreateMissionVendor(props, description.filter);
}

// pub::GF::MissionVendorOfferDestroy -- retail .text:06d18390 (FUN_06d14f10).
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyMissionVendor(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// pub::GF::GetMissionVendorOfferCount -- retail .text:06d183c0 (FUN_06d15010).
SERVER_API int __cdecl GetMissionVendorOfferCount(unsigned int baseID, unsigned int vendorType) {
    return GetBaseDB()->CountMissionVendors(baseID, vendorType);
}

// pub::GF::MissionVendorAcceptance -- retail .text:06d183e0 (FUN_06d150a0, unconditional).
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long handle, bool accepted, const FmtStr& reasonFmtstr, unsigned int sessionID) {
    GetBaseDB()->MissionVendorAcceptance(handle, accepted, reasonFmtstr, sessionID);
}

// pub::GF::ReportWhyMissionVendorEmpty -- retail 0x38410. A real packet send: IClient +0xa8
// (FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY) to client_id (Content passes the mission
// state's PlayerId). The client interface is not null-tested.
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(unsigned int clientID, MVEmptyReason reason) {
    g_ClientInterface->SendServerGFMissionVendorWhyEmpty(clientID, (unsigned int)reason);
    return 0;
}

// ---- NewsBroadcast ----

// pub::GF::NewsBroadcastCreate -- retail .text:06d18430. BaseDB::CreateNewsBroadcast
// (FUN_06d15140) with description+0x5c as the session filter.
SERVER_API unsigned long __cdecl NewsBroadcastCreate(const NewsBroadcastDescription& description) {
    NewsBroadcastProperties props;
    props.Init(description);
    return GetBaseDB()->CreateNewsBroadcast(props, description.filter);
}

// pub::GF::NewsBroadcastDestroy -- retail .text:06d184b0 (FUN_06d15290).
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyNewsBroadcast(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// ---- AmbientScript ----

// pub::GF::AmbientScriptCreate -- retail .text:06d184e0. BaseDB::CreateAmbientScript
// (FUN_06d15390) with description+0x10 as the session filter.
SERVER_API unsigned long __cdecl AmbientScriptCreate(const AmbientScriptDescription& description) {
    AmbientScriptProperties props;
    props.Init(description);
    return GetBaseDB()->CreateAmbientScript(props, description.filter);
}

// pub::GF::AmbientScriptDestroy -- retail .text:06d18560 (FUN_06d15510).
SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyAmbientScript(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// ---- GetRtcPerformanceSlider ----

// pub::GF::GetRtcPerformanceSlider -- retail 0x38590. Gated on IsMPServer (not
// SinglePlayer): the slider outside an MP server, else 1.0f.
SERVER_API float __cdecl GetRTCPerformanceSlider() {  // retail: GetRtcPerformanceSlider
    if (!IsMPServer()) {
        return RtcSlider::GetSlider();
    }
    return 1.0f;
}

} // namespace GF
} // namespace pub
