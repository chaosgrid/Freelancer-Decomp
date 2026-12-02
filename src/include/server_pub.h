// The shared Server.dll interface: the declarations behind its pub:: exports (GF, System, Zone,
// Market, Audio, Phantom, AI, Player, SpaceObj) and CPlayerGroup. CRemotePhysicsSimulation is in
// common_remotephysics.h, which this header includes.
//
// The types must match the retail mangled names exactly. CRemotePhysicsSimulation is emitted by
// retail into Common.dll, Server.dll and freelancer.exe alike (see common_exports.h). Content.dll
// and FLServer.exe call these exports.
//
// Retail: Server.dll, pub:: exports; Common.dll, CRemotePhysicsSimulation.

#pragma once

#include "common_pubai.h"
#include "common_text.h"
#include "common_csys.h"
#include "server_types.h"
#include "server_controller.h"
// common_net.h: CPlayerAccount by value (PlayerDB embeds one at +0x10, ctor 0x06d50b10).
#include "common_metalist.h"
#include "common_net.h"
#include "common_exports.h"
#include "server_exports.h"
// common_cobject.h: CDeadReckonedVector complete, for CRemotePhysicsSimulation's inline
// copy ctor / operator= below.
#include "common_cobject.h"
#include "dacom.h"
#include "ivp/ivp_controller.h"  // IVP_Controller_Golem, CRemotePhysicsController's first base
#include <cmath>     // sqrt (CRemotePhysicsSimulation::CalcPositionError)
#include <new>
#include <string>
#include <cstring>   // _strnicmp (ci_char_traits)
#include <cwchar>    // _wcsnicmp (ci_wchar_traits)
#include <vector>
#include <map>
#include <list>
#include <set>

// ===========================================================================
// Forward declarations and type definitions for Server.dll export signatures
// These types must match retail mangled names exactly.
// ===========================================================================

// Global types used in Server.dll exports
struct FmtStr;
struct CBaseHint;
struct AmbientScriptDescription;
struct CharacterBehaviorDescription; // common_iface.h (pub::GF::CharacterBehaviorCreate)
struct NewsBroadcastDescription; // common_goods.h (pub::GF::NewsBroadcastCreate)
struct MissionVendorOfferDescription; // common_goods.h (pub::GF::MissionVendorOfferCreate)
struct EquipDescVector; // common_goods.h (pub::GetLoadout / pub::Player::SetShipAndLoadout)
class Transform;
// AmbientScriptDescription / AmbientScriptProperties are defined in common_goods.h.

// MissionMessageType — used in Player::DisplayMissionMessage
// The client (StoryStarOnMissionMessage, FUN_004b9c60) acts on the value: 0 and 1 queue the
// message under the "Mission Result: Failure" / "Mission Result: Success" heading (ids 0x412 /
// 0x4cf) and open the mission log, 2 and 3 clear the pending objectives first (3 with the
// success heading), 7 / 8 / 9 are the OBJECTIVE / HISTORY / OBJECTIVE_HISTORY keywords of the
// mission scripts, 0xa prunes the history.
enum MissionMessageType {
    MISSION_MSG_FAILURE = 0,
    MISSION_MSG_SUCCESS = 1,
    MISSION_MSG_TYPE_2 = 2,
    MISSION_MSG_TYPE_3 = 3,
    MISSION_MSG_OBJECTIVE = 7,
    MISSION_MSG_HISTORY = 8,
    MISSION_MSG_OBJECTIVE_HISTORY = 9,
    MISSION_MSG_PRUNE_HISTORY = 0xa,
};

// The State of pub::Player::SetMissionObjectiveState: the script keywords of Content's
// Act_SetNNState (ACTIVE, FAILED, COMPLETE, INACTIVE). The client's best path list keeps the
// state in the low nibble of FBestPathWaypoint::ObjectiveState (3 = COMPLETE; 9 and 0xa are the
// list kinds of EObjectiveState).
enum NNObjectiveState
{
    NN_OBJECTIVE_ACTIVE = 1,      // ACTIVE
    NN_OBJECTIVE_FAILED = 2,      // FAILED
    NN_OBJECTIVE_COMPLETE = 3,    // COMPLETE
    NN_OBJECTIVE_INACTIVE = 4     // INACTIVE
};

// The Buttons bits of pub::Player::PopUpDialog (and the Pressed button of the message 0x30):
// Content's Act_PopUpDialog YES_NO is 3, YES_NO_LATER 7, CLOSE 8; the Cnd_PopUpDialog keywords
// YES, NO, LATER, CLOSE name the bits.
enum PopUpButton
{
    POP_UP_BUTTON_YES = 1,
    POP_UP_BUTTON_NO = 2,
    POP_UP_BUTTON_LATER = 4,
    POP_UP_BUTTON_CLOSE = 8    // OK in the client's dialog
};

// DOCK_HOST_RESPONSE — used in SpaceObj::Dock
// The enumerator names are the port's, after what Content.dll's producers mean by each value:
// CheckDockPermission (FUN_06f6c920) and ChooseDockTerminal (FUN_06f6c580). Server's
// pub::SpaceObj::Dock (06cfa6e0) switches the docking lights on for 3 and 4 and stops after
// the lights for 3; Ship::RequestReturned (FUN_06d01e80) keeps a dock request (type 0)
// answered 3 pending (m_DockInUse).
enum DockHostResponse {  // retail: DOCK_HOST_RESPONSE
    DOCK_HOST_RESPONSE_DENIED_HOSTILE = 0,      // the target's attitude to the ship is hostile
    DOCK_HOST_RESPONSE_ACCESS_DENIED = 1,       // gate locked for the ship / docking not allowed
    DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL = 2, // no terminal fits the ship's class
    DOCK_HOST_RESPONSE_BUSY = 3,                // every fitting terminal busy, or the target moves
    // Content passes 4 after a granted dock (FUN_06f6e9d0) and 5 when a ship's docking is
    // cancelled (FUN_06f6e810); ChooseDockTerminal answers 5 for a target without terminals.
    DOCK_HOST_RESPONSE_PROCEED = 4,
    DOCK_HOST_RESPONSE_NO_TERMINAL = 5,
};

// EQInfo and TerminalInfo are declared in server_cobject.h under pub::SpaceObj namespace

// ZoneShape — used in Zone::GetShape, which answers IZone::Shape: the values are
// Universe::IZone's ZoneShape (the zone "shape" keyword table, 0 = invalid).
enum ZoneShape {
    ZONE_SHAPE_SPHERE = 1,
    ZONE_SHAPE_ELLIPSOID = 2,
    ZONE_SHAPE_BOX = 3,
    ZONE_SHAPE_CYLINDER = 4,
    ZONE_SHAPE_RING = 5,
    ZONE_SHAPE_MESH = 6,
};

// MVEmptyReason — used in GF::ReportWhyMissionVendorEmpty
enum MVEmptyReason {
    MV_EMPTY_REASON_0 = 0,
    MV_EMPTY_REASON_1 = 1,
    MV_EMPTY_REASON_2 = 2,
};

// Defined in common_weighted_vector.h.
template <typename T>
class WeightedVector;

// ---------------------------------------------------------------------------
// pub::CargoEnumerator — the sink pub::SpaceObj::EnumerateCargo (.text:06cf95f0) and
// pub::Player::EnumerateCargo (.text:06d54d20) call through slot 0 with (&GoodId, Count,
// Id): the good id by reference to a stack local. Not the same type as
// IObjInspect::CargoEnumerator (common_iface.h), whose order is (Id, ArchId, Count).
// ---------------------------------------------------------------------------
namespace pub {
struct CCargoEnumerator {  // retail: CargoEnumerator
    virtual void NotifyCargo(unsigned int const& goodID, int count, unsigned short id) = 0;
};
} // namespace pub

struct Costume; // common_reputation.h
struct CharacterDescription; // common_goods.h

// pub::Reputation::Enumerator
namespace pub {
namespace Reputation {
// One virtual in slot 0: retail's adapter thunk (0x06d5f940) dereferences the group id and
// tail-calls the sink's slot 0 with it by value.
struct CEnumerator {  // retail: Enumerator
    virtual char Execute(unsigned int groupID) = 0;
};

SERVER_API int __cdecl EnumerateGroups(CEnumerator& groupEnumerator);

// pubGlobalReputation::SetRank; Content passes the table rank as float.
SERVER_API int __cdecl SetRank(int const& vibeHandle, float rank);

// Server.dll 0x7f0f0.
SERVER_API int __cdecl Alloc(int& vibeHandle, FmtStr const& name, FmtStr const& nickname);

// Server.dll 0x7f730.
SERVER_API int __cdecl GetName(int const& vibeHandle, FmtStr& outName, FmtStr& outNickname);

// Server.dll 0x7f400.
SERVER_API int __cdecl GetAffiliation(int const& vibeHandle, unsigned int& outAffiliation);

// Server.dll 0x7f430.
SERVER_API int __cdecl SetAffiliation(int const& vibeHandle, unsigned int const& affiliation);

SERVER_API int __cdecl SetAttitude(int const& vibeA, int const& vibeB, float attitude);

// Server.dll 0x7f6a0.
SERVER_API int __cdecl GetReputationGroup(unsigned int& outID, char const* name);

// Server.dll 0x7f810.
SERVER_API int __cdecl GetGroupName(unsigned int const& groupID, unsigned int& outNameID);

// Server.dll 0x7f840.
SERVER_API int __cdecl GetShortGroupName(unsigned int const& groupID, unsigned int& outNameID);

// Server.dll 0x7f8a0.
SERVER_API int __cdecl GetReputation(int& outRep, char const* name);

// Server.dll 0x7f470 (vibe overload).
SERVER_API int __cdecl SetReputation(int const& vibeHandle, unsigned int const& groupID,
                                     float value);

// Server.dll 0x7f590.
SERVER_API int __cdecl GetRank(int const& vibeHandle, float& outRank);

// Server.dll 0x7f870.
SERVER_API int __cdecl GetGroupFeelingsTowards(int const& vibeHandle, unsigned int const& groupID,
                                               float& outFeeling);

// Server.dll 0x7f4b0 (vibe/group overload): OutValue = 0, then Vibe::GetGroupFeelingsTowards.
SERVER_API int __cdecl GetReputation(int const& vibeHandle, unsigned int const& groupID,
                                     float& outValue);

// Frees a vibe handle.
SERVER_API int __cdecl Free(int const& vibeHandle);

// Server.dll 0x7f760 (group/group overload): -4 for an invalid id without writing
// OutValue, else get_feelings_towards.
SERVER_API int __cdecl GetReputation(unsigned int const& groupA, unsigned int const& groupB,
                                     float& outValue);

// Server.dll 0x7f4e0.
SERVER_API int __cdecl GetAttitude(int const& vibeA, int const& vibeB, float& outAttitude);
} // namespace Reputation

namespace GF {
// MakeLocationID(base, room).
SERVER_API unsigned int __cdecl FindLocation(unsigned int baseID, char const* name);

// Server.dll 0x37ce0: Common's SpaceflightLocationID.
SERVER_API unsigned int __cdecl GetSpaceflightLocation();

// Server.dll 0x37d20: position of the solar that docks with base_id in system_id; 0 on
// success, -2 when none.
SERVER_API int __cdecl GetBasePosition(const unsigned int& systemID, const unsigned int& baseID,
                                       Vector& outPos);

// Server.dll 0x38100: index of the named character placement of a room, 0 on success.
SERVER_API int __cdecl GetCharacterPlacementByName(unsigned int locationID, char const* name,
                                                   int& outIndex);

// Costume tables.
SERVER_API int __cdecl GetBodyPart(char const* name, int typeID);
SERVER_API int __cdecl GetAccessory(char const* name);

// Server.dll 0x37e70.
SERVER_API void __cdecl GetCostumeByID(int id, Costume& outCostume);

// BaseDB destroy.
SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* handle);

// Server.dll 0x384e0.
SERVER_API unsigned long __cdecl AmbientScriptCreate(AmbientScriptDescription const& description);

// Bar characters.
// Server.dll .text:06d180c0.
SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& desc, int& outGender);
// Server.dll .text:06d17f30.
SERVER_API unsigned int __cdecl CharacterCreate(CharacterDescription const& description);
// Server.dll .text:06d17fb0.
SERVER_API void __cdecl CharacterDestroy(unsigned int* handle);
// Server.dll .text:06d17fe0.
SERVER_API void __cdecl CharacterSetBehavior(unsigned int characterID, unsigned long behaviorHandle);
// Server.dll .text:06d18000 (struct in common_iface.h).
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(CharacterBehaviorDescription const& description);
// Server.dll .text:06d18090.
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* handle);
// Server.dll 0x380e0.
SERVER_API int __cdecl GetNumCharacterPlacements(unsigned int locationID);
// Server.dll 0x38140.
SERVER_API char const* __cdecl GetCharacterPlacementName(unsigned int locationID, int index);
// Server.dll 0x381a0.
SERVER_API int __cdecl GetCharacterPlacementPosture(unsigned int locationID, int index,
                                                    unsigned long& outPosture);
// News and mission vendor.
SERVER_API unsigned long __cdecl NewsBroadcastCreate(NewsBroadcastDescription const& description);
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* handle);
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(MissionVendorOfferDescription const& description);
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* handle);
// Content.dll (FUN_06f047e0) passes the player id and the reason of FUN_06f04450 (0 offers
// made, 1 no faction to offer for, 2 no difficulty, 3 no objective zone, 4 other
// CreateMission failure); Server only forwards both to IClient slot 42.
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(unsigned int clientID, MVEmptyReason reason);
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long handle, bool accepted,
                                                FmtStr const& reason, unsigned int playerID);
} // namespace GF
} // namespace pub

// pub::System enumerators and ConnectionType enum
enum ConnectionType {
    CONN_TYPE_ALL = 0,
    CONN_TYPE_JUMP_GATE = 1,
    CONN_TYPE_JUMP_HOLE = 2,
    CONN_TYPE_TRADELANE = 3,
};

namespace pub {
namespace System {
// Not an interface: pub::System::EnumerateConnections (.text:06cfb170) writes straight into
// the caller's arrays at index Count, with no bound check on the count.
struct ConnectionEnumerator {
    unsigned int gotoSystemID[10]; // +0x00  SystemConnection +0x00
    IDString object[10];          // +0x28  SystemConnection +0x04
    unsigned int objectID[10];     // +0x50  SystemConnection +0x08
    Vector pos[10];                // +0x78  SystemConnection +0x0c
    unsigned int count;            // +0xf0
};
static_assert(sizeof(ConnectionEnumerator) == 0xf4, "ConnectionEnumerator size is 0xf4");

// Appends from enumerator.Count on (the caller zeroes Count and clears Object[] first).
SERVER_API int __cdecl EnumerateConnections(const unsigned int& systemID,
                                            ConnectionEnumerator& enumerator,
                                            ConnectionType connectionType);

// The 0x64-byte record pub::System::EnumerateObjects builds from each
// Universe::SystemObject before handing it to the sink. The type name is the port's.
struct SysObj {
    char nickname[0x20];        // +0x00 strncpy(SystemObject::Nickname.Data, 0x20)
    Vector pos;                 // +0x20
    unsigned int archetypeID;   // +0x2c
    int idsName;                // +0x30
    int idsInfo;                // +0x34
    char reputation[0x20];      // +0x38 strncpy(SystemObject::Reputation.Data, 0x20)
    unsigned int dockWith;      // +0x58 SystemObject +0x80
    unsigned int gotoValue;          // +0x5c SystemObject +0x84
    unsigned int systemID;      // +0x60 the enumerated system
};
static_assert(sizeof(SysObj) == 0x64, "FSysObj size is 0x64");

// One virtual in slot 0; the enumeration stops when it returns false.
struct CSysObjEnumerator {  // retail: SysObjEnumerator
    virtual bool OnObject(SysObj const* object) = 0;
};

// One virtual in slot 0, called with the reader already set_state'd to the zone's [Zone]
// section. The return value is not read; retail's name/return type are not exported.
struct CZoneEnumerator {  // retail: ZoneEnumerator
    virtual void OnZone(unsigned int const* zoneID, INIReader* reader) = 0;
};

// Server.dll .text:06cfb2e0.
SERVER_API int __cdecl EnumerateObjects(const unsigned int& systemID, CSysObjEnumerator& enumerator);

// Walks the Universe zone INI sections.
SERVER_API int __cdecl EnumerateZones(unsigned int const& systemID, CZoneEnumerator& enumerator);

// ISystem zone-property query.
SERVER_API int __cdecl GetNestedProperties(unsigned int const& systemID, Vector const& position,
                                           unsigned long& outProps);

// Server.dll .text:06cfb8e0: the system's name string id.
SERVER_API int __cdecl GetName(unsigned int systemID, unsigned int& outNameID);

// Server.dll .text:06cfb640 (Vector overload).
SERVER_API int __cdecl InZones(unsigned int systemID, const Vector& position, float radius,
                               unsigned int* const outZones, unsigned int maxZones,
                               unsigned int& outCount);
// Server.dll .text:06cfb760 (view frustum overload: angle x, angle y, distance).
SERVER_API int __cdecl InZones(unsigned int systemID, const Transform& transform,
                               float angleX, float angleY, float distance,
                               unsigned int* const outZones, unsigned int maxZones,
                               unsigned int& outCount);

// Server.dll .text:06cfad10.
SERVER_API int __cdecl ScanObjects(const unsigned int& systemID, unsigned int* const buffer,
                                   unsigned int maxResults, const Vector& position, float radius,
                                   unsigned int typeMask, unsigned int& outCount);
} // namespace System

namespace Zone {
// Server.dll .text:06cfba60.
SERVER_API float __cdecl GetRadius(unsigned int zoneID);
// Server.dll .text:06cfbb70 (signed, negative inside).
SERVER_API float __cdecl GetDistance(unsigned int zoneID, const Vector& point);
// Server.dll .text:06cfba80.
SERVER_API int __cdecl GetSize(unsigned int zoneID, Vector& outSize);
// Server.dll .text:06cfbad0.
SERVER_API int __cdecl GetShape(unsigned int zoneID, ZoneShape& outShape);
// Server.dll .text:06cfb9d0.
SERVER_API Vector __cdecl GetPos(unsigned int zoneID);
// Server.dll .text:06cfba20.
SERVER_API int __cdecl GetOrientation(const unsigned int& zoneID, Matrix& outMatrix);
// Server.dll .text:06cfbbe0.
SERVER_API int __cdecl GetProperties(unsigned int zoneID, unsigned long& outProps);
// Server.dll .text:06cfb970 (0 for an unknown zone).
SERVER_API unsigned int __cdecl GetSystem(unsigned int zoneID);
// Server.dll .text:06cfb990: the zone's faction population; null and -2 for an unknown zone.
SERVER_API int __cdecl GetPopulation(unsigned int zoneID,
                                     WeightedVector<unsigned int> const*& outPopulation);
// Content's wander guide takes a point when the result is < 1.0.
SERVER_API float __cdecl ClassifyPoint(unsigned int zoneID, const Vector& point);
// Server.dll .text:06cfbca0: the zone's name string id, -2 for an unknown zone.
SERVER_API int __cdecl GetName(unsigned int zoneID, unsigned int& outNameID);
} // namespace Zone
} // namespace pub

// IServer (92 slots), IChatServer, GetServerInterface / GetChatServerInterface and the three
// chat hooks live in server_iserver.h, whose closure avoids common_cobject.h so FLServer.exe's
// MFC TUs can include it.
#include "server_iserver.h"

// FUN_06d18ea0 (Server.dll internal, cdecl): format, wrap as StyleNode(Style) +
// TextNode(text) rich text, encode into the chat command buffer and send it to Target from
// the console id. Defined in src/Server/server_chat.cpp.
void __cdecl Server_SendStyledChat(unsigned short style, unsigned int target,
                                   const wchar_t* fmt, ...);

// ci traits, CiString / CiWString, CAccount, PlayerDB and `Players` live in
// server_playerdb.h (its closure avoids common_cobject.h, so MFC TUs of FLServer.exe
// can include it).
#include "server_playerdb.h"

// ============================================================================
// SrvAsteroid
// ============================================================================
namespace CmnAsteroid {
    class AsteroidSystem;
    class AsteroidField;
}

namespace SrvAsteroid {
    // One server-side record per CmnAsteroid::CAsteroidField: retail's 0x20-byte
    // "field entry" (operator new(0x20)). Defined in src/Server/server_srvasteroid.cpp.
    struct SrvAsteroidField;

    // Retail layout (.text:06d03710) in member order; the port does not reproduce the
    // VC6 std::list layout (no retail ABI here).
    class SERVER_API SrvAsteroidSystem {
    public:
        SrvAsteroidSystem();
        SrvAsteroidSystem(const SrvAsteroidSystem& other);
        ~SrvAsteroidSystem();
        SrvAsteroidSystem& operator=(const SrvAsteroidSystem& other);

        void Load(const char* path);  // retail: load
        void Update();  // retail: update
        void SetSysID(unsigned int systemID);  // retail: set_sys_id
        void SetCmnSystem(CmnAsteroid::AsteroidSystem* sys);  // retail: set_cmn_system
        void MapAsteroidFields();  // retail: map_asteroid_fields
        int AddRef();
        int Release();

    protected:
        CmnAsteroid::AsteroidSystem* m_CmnSystem;      // +0x00
        std::list<SrvAsteroidField*> m_Fields;         // +0x04..+0x0c
        unsigned int m_SystemID;                        // +0x10
        int m_RefCount;                                 // +0x14

        // The module-internal free functions below operate on the members
        // directly, as retail's inline copies of AddRef/set_cmn_system do.
        friend int SrvAsteroid_LoadSystem(unsigned int systemID, const char* path);
        friend int SrvAsteroid_UnloadSystem(unsigned int systemID);
        friend void SrvAsteroid_UpdateSystem(IObjDB* db);
        friend void SrvAsteroid_MapSystem(unsigned int systemID);
    };

    // -- Server.dll-internal free functions over the per-system map DAT_06d8d980
    //    (std::map<unsigned int, SrvAsteroidSystem>).

    // FUN_06d032b0. Multiplayer: StarSystem::load, right after CmnAsteroid::Load.
    // Existing entry -> ++RefCount, return 2; otherwise insert a default entry,
    // ++RefCount, SystemId = id, load(Path), return 1.
    int SrvAsteroid_LoadSystem(unsigned int systemID, const char* path);

    // FUN_06d03410. From StarSystem::unload. Missing -> 0; --RefCount != 0 -> 2;
    // else erase -> 1.
    int SrvAsteroid_UnloadSystem(unsigned int systemID);

    // FUN_06d03480. StarSystem's step: the id from Db->GetZoneDB()'s vtable[0], then
    // FUN_06d04480 on every field entry.
    void SrvAsteroid_UpdateSystem(IObjDB* db);

    // FUN_06d03500. Single player: StarSystem::load. Mirrors the fields the client
    // already built (CmnAsteroid::Find).
    void SrvAsteroid_MapSystem(unsigned int systemID);
}

// ============================================================================
// CPlayerGroup
// ============================================================================
// BaseGroupMessage::Type is the first dword of the 8-byte payload FUN_06d190d0 hands to
// IChatClient::SendCommonChatMsg(CHAT_ID{target}, DAT_06d8f5dc, 8, &{ MsgType, Param }).
// Retail fires 6 from CPlayerGroup::AddMember, 7 from DelMember to the removed player and
// 8 from DelMember to every remaining member.
namespace BaseGroupMessage {
    enum Type {
        MEMBER_JOINED = 6,
        MEMBER_REMOVED_FROM_GROUP = 7,
        MEMBER_LEFT = 8,
    };
}

// FUN_06d19110 (cdecl): the same 8-byte control payload { MsgType, Param & 0xffff } sent
// to every active player, each addressed by CHAT_ID{slot client id}. Only caller: EqObj's
// destroy override FUN_06ce8080 (MsgType 0x14 with the dead player's id).
// Defined in server_chat.cpp.
void Server_BroadcastGroupControl(unsigned int msgType, unsigned int param);

struct MissionObjectives {  // retail: CMissionObjectives
    void* data;
};

// Layout ({FmtStr Text; uint Type;}, 0x1c bytes) in rpc_iclient_args.h.
struct SetMissionMessageInfo;

// Retail layout (0x30 bytes), from the default ctor at 0x06d5b320:
//   +0x00  vftable (one slot, the scalar deleting dtor at 0x06ce13c0)
//   +0x04  m_GroupID
//   +0x08  m_Members  std::set<unsigned int>, size at +0x18
//   +0x1c  m_Invites  std::set<unsigned int>, size at +0x2c
// IsFull (0x06ce10e0) is m_Members.size() >= 8. Only GetMember is const (QBE).
class SERVER_API CPlayerGroup {
public:
    CPlayerGroup();
    CPlayerGroup(const CPlayerGroup& other);
    virtual ~CPlayerGroup();
    CPlayerGroup& operator=(const CPlayerGroup& other);
    static CPlayerGroup* __cdecl FromGroupID(unsigned int groupID);
    bool AddMember(unsigned int playerID);
    bool DelMember(unsigned int playerID);
    bool IsMember(unsigned int playerID);
    bool AddInvite(unsigned int playerID);
    bool DelInvite(unsigned int playerID);
    bool IsInvited(unsigned int playerID);
    unsigned int GetMemberCount();
    unsigned int GetMember(int index) const;
    unsigned int GetInviteCount();
    unsigned int GetID();
    bool IsFull();
    void HandleClientLogout(unsigned int playerID);
    void SendGroup(BaseGroupMessage::Type msgType, unsigned int param);
    void SendChat(int style, const wchar_t* msg, ...);
    void DeliverChat(unsigned long msgType, const void* msgData);
    void SetMissionObjectives(MissionObjectives& objs);
    void SetMissionMessage(SetMissionMessageInfo& msg);
    void StoreMemberList(std::vector<unsigned int>& outMembers);
    void RewardMembers(int amount);
    unsigned int GetMissionID();
    unsigned int GetMissionSetBy();
    void SetMissionID(unsigned int missionID, unsigned int setBy);
protected:
    unsigned int m_GroupID;
    std::set<unsigned int> m_Members;
    std::set<unsigned int> m_Invites;

    // Retail exports both protected statics: s_GroupIDToGroupPtrMap (ordinal 508,
    // .data:06d90400) and s_uiGroupID (.data:06d90450). No retail ABI: retail's VC6 map spelled
    // its allocator with the mapped type; the port uses a plain std::map, so the decorated
    // name differs on purpose.
    typedef std::map<unsigned int, CPlayerGroup*> GroupMapType;
    static GroupMapType s_GroupIDToGroupPtrMap;
    static unsigned int s_UIGroupID;  // retail: s_uiGroupID
};

// ============================================================================
// pub namespaces
// ============================================================================
namespace pub {

SERVER_API int __cdecl IsCommodity(const unsigned int& goodID, bool& outCommodity);
SERVER_API int __cdecl GetCargoHoldSize(const unsigned int& shipArchID, unsigned int& outSize);
// Server.dll 0x7e3f0: Equipment volume, Root mass.
SERVER_API int __cdecl GetGoodProperties(const unsigned int& goodID, float& outVolume, float& outMass);
SERVER_API int __cdecl GetLoadoutName(const unsigned int& loadoutID, char* outBuffer, int maxLen);
SERVER_API int __cdecl GetLoadoutID(unsigned int& outID, const char* nickname);
// Server.dll ordinal 201.
SERVER_API int __cdecl GetLoadout(EquipDescVector& outLoadout, const unsigned int& loadoutID);
SERVER_API int __cdecl GetEquipmentID(unsigned int& outID, const char* nickname);
SERVER_API int __cdecl GetGoodID(unsigned int& outID, const char* nickname);
// Server.dll 0x7E2E0.
SERVER_API int __cdecl GetShipID(unsigned int& outShipID, const char* shipName);
SERVER_API int __cdecl TranslateArchToGood(const unsigned int& archID, unsigned int& outGoodID);
SERVER_API int __cdecl GetVoiceID(unsigned int& outID, const char* nickname);
SERVER_API int __cdecl GetCostumeID(int& outID, const char* nickname);
SERVER_API struct IFileSystem* __cdecl GetDataPath();
SERVER_API int __cdecl GetTime(double& outTime);
SERVER_API int __cdecl GetRwTime(double& outTime);
// Server.dll 0x7e1e0 (forwards to Common ::SinglePlayer).
SERVER_API bool __cdecl SinglePlayer();
SERVER_API bool __cdecl NextSystemID(unsigned int& inOutID);
SERVER_API bool __cdecl NextBaseID(unsigned int& inOutID);
SERVER_API int __cdecl GetSystemID(unsigned int& outID, const char* nickname);
SERVER_API int __cdecl GetSystemGateConnection(const unsigned int& gateID, unsigned int& outConnectedSystemID);
SERVER_API int __cdecl GetBaseID(unsigned int& outID, const char* nickname);
// Server.dll 0x7efa0.
SERVER_API int __cdecl Save(unsigned int playerID, unsigned int saveType);
SERVER_API bool __cdecl SinglePlayer();
SERVER_API int __cdecl BuildSystemReader(INIReader& reader, const unsigned int& systemID);
SERVER_API int __cdecl BuildBaseReader(INIReader& reader, const unsigned int& baseID);
SERVER_API unsigned int __cdecl GetSystemNickname(char* outBuffer, unsigned int maxLen, const unsigned int& systemID);
SERVER_API unsigned int __cdecl GetBaseNickname(char* outBuffer, unsigned int maxLen, const unsigned int& baseID);
SERVER_API int __cdecl GetBaseStridName(unsigned int& outStrid, const unsigned int& baseID);
SERVER_API int __cdecl GetLocations(const unsigned int& baseID, unsigned int* const outLocations, unsigned int maxCount, unsigned int& outCount);
SERVER_API unsigned int __cdecl GetLocationNickname(char* outBuffer, unsigned int maxLen, const unsigned int& roomID);
SERVER_API int __cdecl GetBases(const unsigned int& systemID, unsigned int* const outBases, unsigned int maxCount, unsigned int& outCount);
SERVER_API int __cdecl GetSystem(unsigned int& outSystemID, const unsigned int& baseID);
SERVER_API unsigned int __cdecl GetNicknameID(const char* nickname);  // retail: GetNicknameId
// Server.dll 0x7e160.
// retail: TranslateSystemToMsgIdPrefix
SERVER_API int __cdecl TranslateSystemToMsgIDPrefix(unsigned int systemID, FixedString<64>& outPrefix);
// Server.dll 0x7e0d0: the ship archetype's msg_id_prefix.
// retail: TranslateShipToMsgIdPrefix
SERVER_API int __cdecl TranslateShipToMsgIDPrefix(unsigned int shipArchID, FixedString<64>& outPrefix);
// Server.dll 0x7e050: the good's msg_id_prefix.
// retail: TranslateGoodToMsgIdPrefix
SERVER_API int __cdecl TranslateGoodToMsgIDPrefix(unsigned int goodID, FixedString<64>& outPrefix);
// Server.dll 0x7e330: the ship archetype's Root::m_ObjectType.
SERVER_API int __cdecl GetType(const unsigned int& shipArchID, unsigned int& outType);
// Server.dll 0x7e230.
SERVER_API int __cdecl GetShipArchSTRID(const unsigned int& shipArchID, unsigned int& outStrid);
// Server.dll ordinal 211. 0 success, -2 solar missing, -4 bad id.
SERVER_API int __cdecl GetMaxHitPoints(unsigned int const& objID, int& outHP);
SERVER_API unsigned short __cdecl MakeID(const char* nickname);  // retail: MakeId
SERVER_API void __cdecl DebugPrint(const char* msg, int level);
SERVER_API int __cdecl GetNavMapScale(unsigned int systemID, float& outScale);
SERVER_API int __cdecl ReportFreeTerminal(unsigned int p1, int p2);
SERVER_API HINSTANCE __cdecl DLLLoadLibrary(const char* dllPath);  // retail: DLL_LoadLibrary

namespace Market {
    SERVER_API int __cdecl GetMinInventory(unsigned int baseID, unsigned int goodID, int& outInv);
    SERVER_API int __cdecl GetPrice(unsigned int baseID, unsigned int goodID, float& outPrice);
    SERVER_API int __cdecl GetNominalPrice(unsigned int goodID, float& outPrice);
    SERVER_API int __cdecl GetGoodJumpDist(unsigned int goodID, unsigned int& outDist);
    SERVER_API int __cdecl IsGoodInDemand(unsigned int baseID, unsigned int goodID, bool& outDemand);
    SERVER_API int __cdecl GetNumCommoditiesForSale(unsigned int baseID, int* outCount);
    SERVER_API int __cdecl GetCommoditiesForSale(unsigned int baseID, unsigned int* const outGoods, int* inOutCount);
    SERVER_API int __cdecl GetNumCommoditiesInDemand(unsigned int baseID, int* outCount);
    SERVER_API int __cdecl GetCommoditiesInDemand(unsigned int baseID, unsigned int* const outGoods, int* inOutCount);
}

namespace Audio {
    struct Tryptich {
        unsigned int spaceMusic;
        unsigned int dangerMusic;
        unsigned int battleMusic;
        unsigned int overrideMusic;
        // +0x10: Content's Act_PlayMusic stores value 5 of its line (bool), the death music 1;
        // SetMusic (06d5eec0) passes it as a byte to IClient SET_MUSIC, and freelancer.exe
        // FUN_00553340 stores its negation (SETZ) beside the override tracks.
        unsigned char playOnce; // +0x10: the music plays once, not looping (Act_PlayMusic value 5; the death music 1)
        // +0x14: the fade time, a float's bits (-1.0f = none). Declared unsigned: the dword is
        // moved by integer copies in retail (SetMusic pushes it as a dword); declared float, every
        // reader and writer (ActPlayMusic, the random mission and death music, SetMusic) compiles
        // to a different instruction sequence.
        unsigned int fadeBits;
    };

    SERVER_API int __cdecl SetMusic(unsigned int playerID, const Tryptich& track);
    SERVER_API int __cdecl CancelMusic(unsigned int playerID);
    SERVER_API int __cdecl PlaySoundEffect(unsigned int playerID, unsigned int soundID);
}

namespace Phantom {
    SERVER_API int __cdecl Create(unsigned int systemID, const Vector& minPos, const Vector& maxPos, const Matrix& orient, unsigned int flags, void*& outHandle);
    SERVER_API int __cdecl Create(unsigned int systemID, float radius, const Vector& center, unsigned int flags, void*& outHandle);
    SERVER_API int __cdecl Destroy(void* handle);
    SERVER_API int __cdecl SetActive(void* handle, bool active);
    SERVER_API int __cdecl Attach(const unsigned int& objID, void* handle);
    SERVER_API int __cdecl Detach(void* handle);
}

namespace AI {
    SERVER_API OpRtype __cdecl SubmitState(unsigned int flid, CBaseOp* op);
    SERVER_API OpRtype __cdecl SubmitDirective(unsigned int flid, CBaseOp* op);
    // retail: set_directive_priority
    SERVER_API OpRtype __cdecl SetDirectivePriority(unsigned int flid, DirectivePriority priority);
    SERVER_API int __cdecl GetBehaviorID(unsigned int flid);  // retail: get_behavior_id
    SERVER_API int __cdecl GetStateGraphID(unsigned int flid);  // retail: get_state_graph_id
    // retail: get_personality
    SERVER_API bool __cdecl GetPersonality(unsigned int flid, Personality& outPersonality);
    // retail: enable_maneuver
    SERVER_API bool __cdecl EnableManeuver(unsigned int flid, int maneuverID, bool enable);
    SERVER_API bool __cdecl EnableAllManeuvers(unsigned int flid);  // retail: enable_all_maneuvers
    SERVER_API bool __cdecl LockManeuvers(unsigned int flid, bool lock);  // retail: lock_maneuvers
    // retail: get_scan_response
    SERVER_API ScanResponse __cdecl GetScanResponse(unsigned int scannerFlid, unsigned int targetFlid, unsigned int goodID);
    // retail: submit_forced_target
    SERVER_API int __cdecl SubmitForcedTarget(unsigned int flid, unsigned int targetFlid);
    // retail: remove_forced_target
    SERVER_API int __cdecl RemoveForcedTarget(unsigned int flid, unsigned int targetFlid);
    // retail: set_player_enemy_clamp
    SERVER_API bool __cdecl SetPlayerEnemyClamp(unsigned int flid, int minClamp, int maxClamp);
    // .text:06d5d7a0: ShipFlid is the ship whose IObjAffect +0x10/+0x14 get the new
    // leader/offset.
    // retail: update_formation_state
    SERVER_API FormationRtype __cdecl UpdateFormationState(unsigned int shipFlid, unsigned int leaderFlid, const Vector& offset);
    SERVER_API void __cdecl RefreshStateGraph(unsigned int flid);  // retail: refresh_state_graph
}

namespace Player {
    struct MissionObjective {
        unsigned int type;
        FmtStr description;
    };

    SERVER_API int __cdecl GetRep(const unsigned int& playerID, int& outRep);
    SERVER_API int __cdecl SendNNMessage(unsigned int playerID, unsigned int messageID);
    SERVER_API int __cdecl ForceLand(unsigned int playerID, unsigned int baseID);
    SERVER_API int __cdecl RevertCamera(unsigned int playerID);
    // Server.dll .text:06d55e60.
    SERVER_API int __cdecl SetCamera(unsigned int playerID, const Transform& camera, float fov,
                                     float aspect);
    // Server.dll .text:06d54d20 / .text:06d54fb0.
    SERVER_API int __cdecl EnumerateCargo(const unsigned int& playerID,
                                          CCargoEnumerator& enumerator);
    SERVER_API int __cdecl RemoveCargo(const unsigned int& playerID, unsigned short cargoSlot,
                                       unsigned int quantity);
    // Server.dll .text:06d550a0.
    SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& playerID, unsigned int shipArchID,
                                             const EquipDescVector& loadout);
    SERVER_API int __cdecl InspectCash(const unsigned int& playerID, int& outCash);
    SERVER_API int __cdecl SetInitialPos(const unsigned int& playerID, const Vector& position);
    SERVER_API int __cdecl SetInitialOrnt(const unsigned int& playerID, const Matrix& orientation);
    SERVER_API int __cdecl AdjustCash(const unsigned int& playerID, int amount);
    SERVER_API int __cdecl GetShipID(const unsigned int& playerID, unsigned int& outShipID);
    // The ship's space object id.
    SERVER_API int __cdecl GetShip(const unsigned int& playerID, unsigned int& outShipObjID);
    SERVER_API int __cdecl GetAssetValue(const unsigned int& playerID, float& outValue);
    SERVER_API int __cdecl GetRank(const unsigned int& playerID, int& outRank);
    SERVER_API int __cdecl SetRank(unsigned int playerID, int rank);
    // Server.dll 0x06d56460; Content's loader calls (player, controller, player, false, 0).
    SERVER_API int __cdecl SetMsnID(unsigned int playerID, unsigned int missionID,
                                   unsigned int subID, bool notify, unsigned int notifyArg);
    // Server.dll .text:06d55830.
    SERVER_API int __cdecl DisplayMissionMessage(unsigned int const& playerID, FmtStr const& text,
                                                MissionMessageType msgType, bool broadcast);
    // Server.dll .text:06d55df0.
    SERVER_API int __cdecl PopUpDialog(unsigned int playerID, FmtStr const& title,
                                      FmtStr const& text, unsigned int buttons);
    // Server.dll .text:06d55f80.
    SERVER_API int __cdecl LoadHint(unsigned int playerID, CBaseHint* hint);
    // Server.dll .text:06d549d5.
    SERVER_API int __cdecl MarkObj(unsigned int playerID, unsigned int objectID, int markType);
    SERVER_API int __cdecl GetGender(const unsigned int& playerID, int& outGender);
    SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int playerID, int money);
    // Server.dll 0x75280.
    SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& playerID, int& outMoney);
    // Server.dll 0x75e40.
    SERVER_API int __cdecl ReturnPlayerStats(unsigned int playerID, unsigned char* data, int dataLen);
    // Server.dll 0x75e20.
    SERVER_API int __cdecl ReturnBestPath(unsigned int playerID, unsigned char* data, int dataLen);
    SERVER_API int __cdecl GetGroupMembers(unsigned int playerID, std::vector<unsigned int>& outMembers);
    // Server.dll 0x75fa0.
    SERVER_API int __cdecl GetGroupSize(unsigned int playerID, unsigned int& outSize);
    // Server.dll 0x763a0.
    SERVER_API int __cdecl RewardGroup(unsigned int playerID, int amount);
    // Server.dll 0x75fe0; retail takes VC6's wstring.
    SERVER_API int __cdecl GetName(unsigned int playerID, std::wstring& outName);
    // Server.dll 0x76170.
    SERVER_API int __cdecl IsGroupMember(unsigned int playerID, unsigned int otherID, bool& outResult);
    // Server.dll 0x761c0.
    SERVER_API int __cdecl RemoveFromGroup(unsigned int playerID);
    SERVER_API int __cdecl SetMissionObjectives(const unsigned int& playerID, const unsigned int& missionID, const MissionObjective* objs, unsigned int count, const FmtStr& title, unsigned char type, const FmtStr& desc);
    SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& playerID, const unsigned int& missionID, unsigned int index, const MissionObjective& obj);
    SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& playerID, const unsigned int& missionID, int index, unsigned int state);
}

} // namespace pub

#include "common_remotephysics.h"  // CRemotePhysicsSimulation, CRemotePhysicsController

// ============================================================================
// OwnerList<pub::SpaceObj::CargoDesc> (templates in common_metalist.h). Retail exports
// the six OwnerList<CargoDesc> members (default and copy ctor, dtor, operator=, vftable,
// free) from Common.dll, Server.dll and freelancer.exe with identical bodies, so each
// module expands OWNERLIST_CARGODESC_EXPORTS once (common_goodinfo.cpp,
// Space/server_starsys.cpp, client_objdb.cpp).
// ============================================================================
namespace pub {
namespace SpaceObj {
    // Full definition in server_cobject.h; OwnerList frees Data with operator delete.
    struct CargoDesc;

    // Server.dll .text:06cf8700. Content passes a duration stored in its list node.
    SERVER_API int __cdecl SetInvincible(unsigned int objID, bool invincible, bool param3,
                                        float duration);
    // Content calls (id, false, true, 1.0f) for a critical loot.
    SERVER_API int __cdecl SetInvincible2(unsigned int objID, unsigned char invincible,
                                         unsigned char param3, float duration);
    // 06cf88a0: writes the two raw getter bytes into its output references.
    SERVER_API int __cdecl GetInvincible(unsigned int objID, unsigned char& outFromPlayers,
                                         unsigned char& outProtect, float& outMaxHPLoss);

    // Server.dll 0x18da0.
    SERVER_API int __cdecl GetType(unsigned int objID, unsigned int& outType);
    // Server.dll 0x19a40.
    SERVER_API int __cdecl GetJumpTarget(const unsigned int& objID, unsigned int& outSystemID,
                                         unsigned int& outObjectID);

    // Server.dll 0x19880.
    SERVER_API int __cdecl GetDockingTarget(const unsigned int& objID, unsigned int& outTarget);

    // Server.dll 0x18ba0.
    SERVER_API int __cdecl GetRep(unsigned int objID, int& outRep);

    // Server.dll 0x20551.
    SERVER_API int __cdecl GetRelativeHealth(unsigned int const& objID, float& outRatio);

    SERVER_API int __cdecl SetRelativeHealth(const unsigned int& objID, float ratio);

    SERVER_API int __cdecl LightFuse(const unsigned int& objID, const char* fuseName, float delay);

    // ClientId is the client the request goes to (IClient::SendServerRequestSpaceScript).
    SERVER_API int __cdecl RequestSpaceScript(const unsigned int& objID, const Vector& pos,
                                              const int& cameraMode, unsigned int clientID,
                                              const char* scriptName);

    // Server.dll .text:06cf8a80.
    SERVER_API int __cdecl GetLocation(unsigned int objID, Vector& outPos, Matrix& outOrient);

    // Server.dll .text:06cf8e00.
    SERVER_API int __cdecl GetSystem(unsigned int objID, unsigned int& outSystemID);

    SERVER_API int __cdecl GetRadius(unsigned int const& objID, float& outRadius,
                                     Vector& outCenter);

    SERVER_API int __cdecl GetTarget(unsigned int const& objID, unsigned int& outTargetID);

    SERVER_API int __cdecl GetSolarRep(unsigned int solarID, int& outRep);

    // Server.dll 0x18d00.
    SERVER_API int __cdecl GetSolarParent(unsigned int const& objID, unsigned int& outParentID);

    // Server.dll 0x1ac00.
    SERVER_API int __cdecl GetTradelaneNextAndPrev(const unsigned int& objIDRef,
                                                   unsigned int& outNext, unsigned int& outPrev);

    // Server.dll 0x18b20.
    SERVER_API int __cdecl GetMotion(unsigned int objID, Vector& outLinear, Vector& outAngular);

    // OutArchId = Good2Arch(GoodId).
    SERVER_API int __cdecl GetArchetypeID(unsigned int const& goodID, unsigned int& outArchID);

    // Server.dll 0x196d0.
    SERVER_API int __cdecl GetCargoSpaceOccupied(unsigned int const& objID, unsigned int& outOccupied);

    // Server.dll .text:06cf9230.
    SERVER_API int __cdecl SendComm(unsigned int senderID, unsigned int targetID,
                                     unsigned int voiceID, const Costume* commCostume,
                                     unsigned int captionIDs, unsigned int* textIDs,
                                     int textCount, unsigned int permutationIDs, float duration,
                                     bool interrupt);

    SERVER_API int __cdecl DrainShields(unsigned int objID);

    // Server.dll 0x18870. 0 when the object exists and is alive, -2 otherwise.
    SERVER_API int __cdecl ExistsAndAlive(unsigned int objID);

    SERVER_API int __cdecl GetVoiceID(unsigned int const& objID, unsigned int& outVoiceID);

    SERVER_API int __cdecl DockRequest(const unsigned int& objID, const unsigned int& targetID);

    // Server.dll 0x1a6e0. DockPort is -1 for any port.
    SERVER_API int __cdecl Dock(const unsigned int& shipID, const unsigned int& targetID,
                                int dockPort, DockHostResponse response);

    // Server.dll 0x1a370.
    SERVER_API int __cdecl Relocate(const unsigned int& objID, const unsigned int& systemID,
                                    const Vector& position, const Matrix& orientation);

    // Server.dll .text:06cfa220.
    SERVER_API int __cdecl JumpIn(const unsigned int& shipID, const unsigned int& gateID);

    // Server.dll 0x18e70.
    SERVER_API int __cdecl GetHardpoint(const unsigned int& objID, const char* hardpointName,
                                        Vector* outPosition, Matrix* outOrientation);

    // Server.dll .text:06cfa520.
    SERVER_API int __cdecl Launch(const unsigned int& launchObjID, const unsigned int& dockObjID,
                                  int dockPortIndex);

    // Server.dll .text:06cf9ac0. Content passes (dock target, occupied, terminal).
    SERVER_API int __cdecl Activate(const unsigned int& objID, bool activate, int param);

    // Server.dll .text:06cfa9f0.
    SERVER_API int __cdecl FormationResponse(const unsigned int& objID, FormationRtype response);

    // Server.dll .text:06cfaa50. Content passes responses 1/4/5.
    SERVER_API int __cdecl LaneResponse(const unsigned int& objID, int response);

    SERVER_API int __cdecl GetScannerRange(unsigned int objID, int& outRadarRange,
                                           int& outCargoScanRange);

    SERVER_API int __cdecl JettisonEquipment(const unsigned int& objID,
                                             const unsigned short& equipID, const int& quantity);
} // namespace SpaceObj

// Server.dll .text:06cffd10.
SERVER_API int __cdecl ReportFreeTerminal(unsigned int dockTargetID, int terminalIndex);

// Server.dll 0x7e270. 0 found, -2 the archetype failed to load, -3 no such hardpoint.
SERVER_API int __cdecl FindHardpoint(char const* name, unsigned int shipArchID, Vector& outPos,
                                     Matrix& outRot);
} // namespace pub

static_assert(sizeof(COwnerList<pub::SpaceObj::CargoDesc>) == 0x14, "COwnerList sizeof 0x14");

// Member-level export on purpose: class-level dllexport (or an extern-template base) also
// exports all of MetaList<CargoDesc>, which retail never exports. Known gap: MSVC
// member-level export emits no ??_7.
#define OWNERLIST_CARGODESC_EXPORTS                                                               \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::COwnerList();                  \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::COwnerList(                    \
        COwnerList<pub::SpaceObj::CargoDesc> const&);                                              \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>::~COwnerList();                 \
    template SHARED_INLINE_API COwnerList<pub::SpaceObj::CargoDesc>&                               \
        COwnerList<pub::SpaceObj::CargoDesc>::operator=(COwnerList<pub::SpaceObj::CargoDesc> const&); \
    template SHARED_INLINE_API void COwnerList<pub::SpaceObj::CargoDesc>::Free();
