// The pub::GF exports: base and location lookup, characters and their behaviours, character
// placements in rooms, mission-vendor offers, news broadcasts and ambient scripts.
//
// Retail: Server.dll, Server\gf\pubGF.cpp.

#include "Server/Pub.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "BaseDB.h"
#include "Common/PhySys.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstring>

// ===========================================================================
// pub::GF exports (Game Framework). Every object they create lives in the
// BaseDB (GetBaseDB(), src/Game/Server/GF/BaseDB.cpp).
// ===========================================================================

namespace pub {
namespace GF {

// ---- FindBase / FindLocation / GetSpaceflightLocation ----

// A bare CreateID. No null test.
// Retail: 0x06d17ca0
SERVER_API unsigned int __cdecl FindBase(const char* name) {
    return CreateID(name);
}

// A bare MakeLocationID. No null test.
// Retail: 0x06d17cc0
SERVER_API unsigned int __cdecl FindLocation(unsigned int baseID, const char* name) {
    return MakeLocationID(baseID, name);
}

// Common's g_SpaceflightLocationID (CreateID("Spaceflight"), CmnMisc.cpp).
// Retail: 0x06d17ce0
SERVER_API unsigned int __cdecl GetSpaceflightLocation() {
    return g_SpaceflightLocationID.ID;
}

// ---- GetBasePosition ----

// GetBasePosition's single-entry cache: the last base id found and its position.
static unsigned int g_CachedBasePosID = 0;

static Vector g_CachedBasePos = { 0, 0, 0 };

// The base id is tested before the system id; the Universe::GetSystem result is not
// null-tested. Walks the system's objects for one whose DockWith is the base.
// Retail: 0x06d17d20
SERVER_API int __cdecl GetBasePosition(const unsigned int& systemID, const unsigned int& baseID, Vector& outPos) {
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0) return -2;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) return -2;

    if (baseID == g_CachedBasePosID) {
        outPos = g_CachedBasePos;
        return 0;
    }

    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    Universe::SystemObject record;
    record.Nickname.Clear();
    record.Reputation.Clear();
    record.NextRing.Clear();
    record.PrevRing.Clear();

    unsigned int const count = (unsigned int)sys->GetObjectCount();
    for (unsigned int index = 0; index < count; ++index) {
        if (!sys->GetSystemObject(index, &record)) continue;
        if (record.DockWith != baseID) continue;
        g_CachedBasePosID = baseID;
        g_CachedBasePos = record.Pos;
        outPos = record.Pos;
        return 0;
    }
    return -2;
}

// ---- Costume / BodyPart / Accessory ----

// No null test.
// Retail: 0x06d17e70
SERVER_API void __cdecl GetCostumeByID(int id, Costume& outCostume) {
    GetCostumeDescriptions()->GetCostume(id, outCostume);
}

// A hit returns the record's ID. No null tests.
// Retail: 0x06d17e90
SERVER_API int __cdecl GetBodyPart(const char* name, int typeID) {
    Bodypart const* bp = GetCostumeDescriptions()->FindBodypart(typeID, name);
    if (bp) return (int)bp->ID;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find bodypart %s\n",
          "E:\\FL\\Scratch\\Source\\Server\\gf\\pubGF.cpp", 0x78, name);
    return 0;
}

// As GetBodyPart over FindAccessory.
// Retail: 0x06d17ee0
SERVER_API int __cdecl GetAccessory(const char* name) {
    Accessory const* acc = GetCostumeDescriptions()->FindAccessory(name);
    if (acc) return (int)acc->ID;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find accessory %s\n",
          "E:\\FL\\Scratch\\Source\\Server\\gf\\pubGF.cpp", 0x87, name);
    return 0;
}

// ---- Character Create/Destroy/SetBehavior ----

// BaseDB::CreateCharacter with description.Filter as the session filter.
// Retail: 0x06d17f30
SERVER_API unsigned int __cdecl CharacterCreate(const CharacterDescription& description) {
    CharacterProperties props;
    props.Init(description);
    return (unsigned int)GetBaseDB()->CreateCharacter(props, description.Filter);
}

// No null test of the pointer.
// Retail: 0x06d17fb0
SERVER_API void __cdecl CharacterDestroy(unsigned int* handle) {
    if ((*handle & FLIDMaker::ID_VALUE_MASK) != 0) {
        GetBaseDB()->DestroyCharacter(*handle);
        *handle = 0;
    }
}

// Forwards unconditionally.
// Retail: 0x06d17fe0
SERVER_API void __cdecl CharacterSetBehavior(unsigned int characterID, unsigned long behaviorHandle) {
    GetBaseDB()->SetCharacterBehavior(characterID, behaviorHandle);
}

// ---- CharacterBehavior Create/Destroy ----

// BaseDB::CreateBehavior with description.Filter as the session filter.
// Retail: 0x06d18000
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(const CharacterBehaviorDescription& description) {
    ScriptBehavior behavior;
    behavior.Init(description);
    return GetBaseDB()->CreateBehavior(behavior, description.Filter);
}

// -1 is the empty handle.
// Retail: 0x06d18090
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyBehavior(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// No null test.
// Retail: 0x06d180c0
SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& desc, int& outGender) {
    outGender = GetCostumeDescriptions()->GetCostumeGender(desc);
    return 0;
}

// ---- Character Placement functions ----
// All go through BaseDB::FindLocation (a miss FDUMPs 'Location %u is invalid' and
// returns), then read the room's RoomData unchecked. The placements are indexed with no
// bounds or element null test.

// Retail: 0x06d180e0
SERVER_API int __cdecl GetNumCharacterPlacements(unsigned int locationID) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return 0;
    RoomData* room = entry->Data;
    return (int)room->CharacterPlacements.size();
}

// Only the placement's name pointer is null-tested; `name` goes straight to stricmp.
// Retail: 0x06d18100
SERVER_API int __cdecl GetCharacterPlacementByName(unsigned int locationID, const char* name, int& outIndex) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return -2;
    RoomData* room = entry->Data;
    for (unsigned int i = 0; i < room->CharacterPlacements.size(); i++) {
        CharPlaceInfo* cp = room->CharacterPlacements[i];
        if (cp->Name && _stricmp(cp->Name, name) == 0) {
            outIndex = (int)i;
            return 0;
        }
    }
    outIndex = -1;
    return -3;
}

// Returns the placement's Name as-is, null included.
// Retail: 0x06d18140
SERVER_API const char* __cdecl GetCharacterPlacementName(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return "";
    RoomData* room = entry->Data;
    return room->CharacterPlacements[index]->Name;
}

// The placement's CharType (SETPOINT_CHAR_NONE, SETPOINT_CHAR_NPC, SETPOINT_CHAR_PC or
// SETPOINT_CHAR_RPC; see RoomData.h and RoomData::ReadSetScript).
// Retail: 0x06d18170
SERVER_API unsigned long __cdecl GetCharacterPlacementOccupancy(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return 0;
    RoomData* room = entry->Data;
    return (unsigned long)room->CharacterPlacements[index]->CharType;
}

// The placement's Posture (SETPOINT_POSTURE_STAND, SETPOINT_POSTURE_SIT_LOW,
// SETPOINT_POSTURE_SIT_HIGH, SETPOINT_POSTURE_SPECIAL or SETPOINT_POSTURE_UNSET).
// Retail: 0x06d181a0
SERVER_API int __cdecl GetCharacterPlacementPosture(unsigned int locationID, int index, unsigned long& outPosture) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return -2;
    RoomData* room = entry->Data;
    outPosture = (unsigned long)room->CharacterPlacements[index]->Posture;
    return 0;
}

// The placement's ZoneScript: 0 for a "zg/" zone-group prefix (normal), 1 for a "zs/"
// zone-script prefix (special).
// Retail: 0x06d181e0
SERVER_API bool __cdecl IsCharacterPlacementNormal(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return true;
    RoomData* room = entry->Data;
    return room->CharacterPlacements[index]->ZoneScript == 0;
}

// ZoneScript == 1.
// Retail: 0x06d18210
SERVER_API bool __cdecl IsCharacterPlacementSpecial(unsigned int locationID, int index) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData* room = entry->Data;
    return room->CharacterPlacements[index]->ZoneScript == 1;
}

// No callback null test.
// retail: EnumerateCharacterPlacementIni
// Retail: 0x06d18250
SERVER_API void __cdecl EnumerateCharacterPlacementINI(unsigned int locationID,
    void (__cdecl *callback)(int, INIReader*, void*), void* context) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return;
    RoomData* room = entry->Data;
    room->EnumerateCharacterPlacementINI(callback, context);
}

// Retail: 0x06d18280
SERVER_API unsigned int __cdecl GetCharacterOnPlacement(unsigned int locationID, unsigned int filterID, int placementIndex) {
    RoomEntry* room = GetBaseDB()->FindLocation(locationID);
    if (!room) return 0;
    return room->GetCharacterOnPlacement(filterID, placementIndex);
}

// Only the placement name is null-tested; outProps is not.
// Retail: 0x06d182b0
SERVER_API bool __cdecl GetCharacterPlacementProperties(unsigned int locationID, int index, SetpointProperties* outProps) {
    RoomEntry* entry = GetBaseDB()->FindLocation(locationID);
    if (!entry) return false;
    RoomData* room = entry->Data;
    CharPlaceInfo* cp = room->CharacterPlacements[index];
    if (!cp->Name) return false;
    outProps->ExtractFromName(cp->Name);
    return outProps->Valid != 0;
}

// Forwards to SetpointProperties::CombineToName; no null test.
// Retail: 0x06d18300
SERVER_API const char* __cdecl FormCharacterPlacementName(SetpointProperties const* props) {
    return props->CombineToName();
}

// ---- MissionVendor ----

// BaseDB::CreateMissionVendor with description.Filter as the session filter.
// Retail: 0x06d18310
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(const MissionVendorOfferDescription& description) {
    MissionVendorProperties props;
    props.Init(description);
    return GetBaseDB()->CreateMissionVendor(props, description.Filter);
}

// Retail: 0x06d18390
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyMissionVendor(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// Retail: 0x06d183c0
SERVER_API int __cdecl GetMissionVendorOfferCount(unsigned int baseID, unsigned int vendorType) {
    return GetBaseDB()->CountMissionVendors(baseID, vendorType);
}

// Forwards unconditionally.
// Retail: 0x06d183e0
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long handle, bool accepted, const FmtStr& reasonFmtstr, unsigned int sessionID) {
    GetBaseDB()->MissionVendorAcceptance(handle, accepted, reasonFmtstr, sessionID);
}

// Sends FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY to clientID (Content passes the mission
// state's player id). The client interface is not null-tested.
// Retail: 0x06d18410
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(unsigned int clientID, MVEmptyReason reason) {
    g_ClientInterface->SendServerGFMissionVendorWhyEmpty(clientID, (unsigned int)reason);
    return 0;
}

// ---- NewsBroadcast ----

// BaseDB::CreateNewsBroadcast with description.Filter as the session filter.
// Retail: 0x06d18430
SERVER_API unsigned long __cdecl NewsBroadcastCreate(const NewsBroadcastDescription& description) {
    NewsBroadcastProperties props;
    props.Init(description);
    return GetBaseDB()->CreateNewsBroadcast(props, description.Filter);
}

// Retail: 0x06d184b0
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyNewsBroadcast(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// ---- AmbientScript ----

// BaseDB::CreateAmbientScript with description.Filter as the session filter.
// Retail: 0x06d184e0
SERVER_API unsigned long __cdecl AmbientScriptCreate(const AmbientScriptDescription& description) {
    AmbientScriptProperties props;
    props.Init(description);
    return GetBaseDB()->CreateAmbientScript(props, description.Filter);
}

// Retail: 0x06d18560
SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* handle) {
    if (*handle != 0xFFFFFFFF) {
        GetBaseDB()->DestroyAmbientScript(*handle);
        *handle = 0xFFFFFFFF;
    }
}

// ---- GetRTCPerformanceSlider ----

// Gated on IsMPServer: the slider outside an MP server, else 1.0f.
// Retail: 0x06d18590
SERVER_API float __cdecl GetRTCPerformanceSlider() {  // retail: GetRtcPerformanceSlider
    if (!IsMPServer()) {
        return RtcSlider::GetSlider();
    }
    return 1.0f;
}

} // namespace GF
} // namespace pub
