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
struct BaseHint;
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
enum ENnObjectiveState
{
    kNnObjectiveActive = 1,      // ACTIVE
    kNnObjectiveFailed = 2,      // FAILED
    kNnObjectiveComplete = 3,    // COMPLETE
    kNnObjectiveInactive = 4     // INACTIVE
};

// The Buttons bits of pub::Player::PopUpDialog (and the Pressed button of the message 0x30):
// Content's Act_PopUpDialog YES_NO is 3, YES_NO_LATER 7, CLOSE 8; the Cnd_PopUpDialog keywords
// YES, NO, LATER, CLOSE name the bits.
enum EPopUpButton
{
    kPopUpButtonYes = 1,
    kPopUpButtonNo = 2,
    kPopUpButtonLater = 4,
    kPopUpButtonClose = 8    // OK in the client's dialog
};

// DOCK_HOST_RESPONSE — used in SpaceObj::Dock
// The enumerator names are the port's, after what Content.dll's producers mean by each value:
// CheckDockPermission (FUN_06f6c920) and ChooseDockTerminal (FUN_06f6c580). Server's
// pub::SpaceObj::Dock (06cfa6e0) switches the docking lights on for 3 and 4 and stops after
// the lights for 3; Ship::request_returned (FUN_06d01e80) keeps a dock request (type 0)
// answered 3 pending (bDockInUse).
enum DOCK_HOST_RESPONSE {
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
// Universe::IZone's EZoneShape (the zone "shape" keyword table, 0 = invalid).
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
class weighted_vector;

// ---------------------------------------------------------------------------
// pub::CargoEnumerator — the sink pub::SpaceObj::EnumerateCargo (.text:06cf95f0) and
// pub::Player::EnumerateCargo (.text:06d54d20) call through slot 0 with (&GoodId, Count,
// Id): the good id by reference to a stack local. Not the same type as
// IObjInspect::CargoEnumerator (common_iface.h), whose order is (Id, ArchId, Count).
// ---------------------------------------------------------------------------
namespace pub {
struct CargoEnumerator {
    virtual void notify_cargo(unsigned int const& GoodId, int Count, unsigned short Id) = 0;
};
} // namespace pub

struct Costume; // common_reputation.h
struct CharacterDescription; // common_goods.h

// pub::Reputation::Enumerator
namespace pub {
namespace Reputation {
// One virtual in slot 0: retail's adapter thunk (0x06d5f940) dereferences the group id and
// tail-calls the sink's slot 0 with it by value.
struct Enumerator {
    virtual char Execute(unsigned int GroupId) = 0;
};

SERVER_API int __cdecl EnumerateGroups(Enumerator& GroupEnumerator);

// pubGlobalReputation::SetRank; Content passes the table rank as float.
SERVER_API int __cdecl SetRank(int const& VibeHandle, float Rank);

// Server.dll 0x7f0f0.
SERVER_API int __cdecl Alloc(int& VibeHandle, FmtStr const& Name, FmtStr const& Nickname);

// Server.dll 0x7f730.
SERVER_API int __cdecl GetName(int const& VibeHandle, FmtStr& OutName, FmtStr& OutNickname);

// Server.dll 0x7f400.
SERVER_API int __cdecl GetAffiliation(int const& VibeHandle, unsigned int& OutAffiliation);

// Server.dll 0x7f430.
SERVER_API int __cdecl SetAffiliation(int const& VibeHandle, unsigned int const& Affiliation);

SERVER_API int __cdecl SetAttitude(int const& VibeA, int const& VibeB, float Attitude);

// Server.dll 0x7f6a0.
SERVER_API int __cdecl GetReputationGroup(unsigned int& OutId, char const* Name);

// Server.dll 0x7f810.
SERVER_API int __cdecl GetGroupName(unsigned int const& GroupId, unsigned int& OutNameId);

// Server.dll 0x7f840.
SERVER_API int __cdecl GetShortGroupName(unsigned int const& GroupId, unsigned int& OutNameId);

// Server.dll 0x7f8a0.
SERVER_API int __cdecl GetReputation(int& OutRep, char const* Name);

// Server.dll 0x7f470 (vibe overload).
SERVER_API int __cdecl SetReputation(int const& VibeHandle, unsigned int const& GroupId,
                                     float Value);

// Server.dll 0x7f590.
SERVER_API int __cdecl GetRank(int const& VibeHandle, float& OutRank);

// Server.dll 0x7f870.
SERVER_API int __cdecl GetGroupFeelingsTowards(int const& VibeHandle, unsigned int const& GroupId,
                                               float& OutFeeling);

// Server.dll 0x7f4b0 (vibe/group overload): OutValue = 0, then Vibe::GetGroupFeelingsTowards.
SERVER_API int __cdecl GetReputation(int const& VibeHandle, unsigned int const& GroupId,
                                     float& OutValue);

// Frees a vibe handle.
SERVER_API int __cdecl Free(int const& VibeHandle);

// Server.dll 0x7f760 (group/group overload): -4 for an invalid id without writing
// OutValue, else get_feelings_towards.
SERVER_API int __cdecl GetReputation(unsigned int const& GroupA, unsigned int const& GroupB,
                                     float& OutValue);

// Server.dll 0x7f4e0.
SERVER_API int __cdecl GetAttitude(int const& VibeA, int const& VibeB, float& OutAttitude);
} // namespace Reputation

namespace GF {
// MakeLocationID(base, room).
SERVER_API unsigned int __cdecl FindLocation(unsigned int BaseId, char const* Name);

// Server.dll 0x37ce0: Common's SpaceflightLocationID.
SERVER_API unsigned int __cdecl GetSpaceflightLocation();

// Server.dll 0x37d20: position of the solar that docks with base_id in system_id; 0 on
// success, -2 when none.
SERVER_API int __cdecl GetBasePosition(const unsigned int& system_id, const unsigned int& base_id,
                                       Vector& out_pos);

// Server.dll 0x38100: index of the named character placement of a room, 0 on success.
SERVER_API int __cdecl GetCharacterPlacementByName(unsigned int LocationId, char const* Name,
                                                   int& OutIndex);

// Costume tables.
SERVER_API int __cdecl GetBodyPart(char const* Name, int TypeId);
SERVER_API int __cdecl GetAccessory(char const* Name);

// Server.dll 0x37e70.
SERVER_API void __cdecl GetCostumeByID(int Id, Costume& OutCostume);

// BaseDB destroy.
SERVER_API void __cdecl AmbientScriptDestroy(unsigned long* Handle);

// Server.dll 0x384e0.
SERVER_API unsigned long __cdecl AmbientScriptCreate(AmbientScriptDescription const& Description);

// Bar characters.
// Server.dll .text:06d180c0.
SERVER_API int __cdecl GetCostumeSkeletonGender(Costume const& Desc, int& OutGender);
// Server.dll .text:06d17f30.
SERVER_API unsigned int __cdecl CharacterCreate(CharacterDescription const& Description);
// Server.dll .text:06d17fb0.
SERVER_API void __cdecl CharacterDestroy(unsigned int* Handle);
// Server.dll .text:06d17fe0.
SERVER_API void __cdecl CharacterSetBehavior(unsigned int CharacterId, unsigned long BehaviorHandle);
// Server.dll .text:06d18000 (struct in common_iface.h).
SERVER_API unsigned long __cdecl CharacterBehaviorCreate(CharacterBehaviorDescription const& Description);
// Server.dll .text:06d18090.
SERVER_API void __cdecl CharacterBehaviorDestroy(unsigned long* Handle);
// Server.dll 0x380e0.
SERVER_API int __cdecl GetNumCharacterPlacements(unsigned int LocationId);
// Server.dll 0x38140.
SERVER_API char const* __cdecl GetCharacterPlacementName(unsigned int LocationId, int Index);
// Server.dll 0x381a0.
SERVER_API int __cdecl GetCharacterPlacementPosture(unsigned int LocationId, int Index,
                                                    unsigned long& OutPosture);
// News and mission vendor.
SERVER_API unsigned long __cdecl NewsBroadcastCreate(NewsBroadcastDescription const& Description);
SERVER_API void __cdecl NewsBroadcastDestroy(unsigned long* Handle);
SERVER_API unsigned long __cdecl MissionVendorOfferCreate(MissionVendorOfferDescription const& Description);
SERVER_API void __cdecl MissionVendorOfferDestroy(unsigned long* Handle);
// Content.dll (FUN_06f047e0) passes the player id and the reason of FUN_06f04450 (0 offers
// made, 1 no faction to offer for, 2 no difficulty, 3 no objective zone, 4 other
// CreateMission failure); Server only forwards both to IClient slot 42.
SERVER_API int __cdecl ReportWhyMissionVendorEmpty(unsigned int ClientId, MVEmptyReason Reason);
SERVER_API void __cdecl MissionVendorAcceptance(unsigned long Handle, bool bAccepted,
                                                FmtStr const& Reason, unsigned int PlayerId);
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
    unsigned int GotoSystemId[10]; // +0x00  FSystemConnection +0x00
    ID_String Object[10];          // +0x28  FSystemConnection +0x04
    unsigned int ObjectId[10];     // +0x50  FSystemConnection +0x08
    Vector Pos[10];                // +0x78  FSystemConnection +0x0c
    unsigned int Count;            // +0xf0
};
static_assert(sizeof(ConnectionEnumerator) == 0xf4, "ConnectionEnumerator size is 0xf4");

// Appends from enumerator.Count on (the caller zeroes Count and clears Object[] first).
SERVER_API int __cdecl EnumerateConnections(const unsigned int& system_id,
                                            ConnectionEnumerator& enumerator,
                                            ConnectionType connection_type);

// The 0x64-byte record pub::System::EnumerateObjects builds from each
// Universe::FSystemObject before handing it to the sink. The type name is the port's.
struct FSysObj {
    char Nickname[0x20];        // +0x00 strncpy(FSystemObject::Nickname.Data, 0x20)
    Vector Pos;                 // +0x20
    unsigned int ArchetypeId;   // +0x2c
    int IdsName;                // +0x30
    int IdsInfo;                // +0x34
    char Reputation[0x20];      // +0x38 strncpy(FSystemObject::Reputation.Data, 0x20)
    unsigned int DockWith;      // +0x58 FSystemObject +0x80
    unsigned int Goto;          // +0x5c FSystemObject +0x84
    unsigned int SystemId;      // +0x60 the enumerated system
};
static_assert(sizeof(FSysObj) == 0x64, "FSysObj size is 0x64");

// One virtual in slot 0; the enumeration stops when it returns false.
struct SysObjEnumerator {
    virtual bool OnObject(FSysObj const* Object) = 0;
};

// One virtual in slot 0, called with the reader already set_state'd to the zone's [Zone]
// section. The return value is not read; retail's name/return type are not exported.
struct ZoneEnumerator {
    virtual void OnZone(unsigned int const* ZoneId, INI_Reader* Reader) = 0;
};

// Server.dll .text:06cfb2e0.
SERVER_API int __cdecl EnumerateObjects(const unsigned int& SystemId, SysObjEnumerator& Enumerator);

// Walks the Universe zone INI sections.
SERVER_API int __cdecl EnumerateZones(unsigned int const& SystemId, ZoneEnumerator& Enumerator);

// ISystem zone-property query.
SERVER_API int __cdecl GetNestedProperties(unsigned int const& SystemId, Vector const& Position,
                                           unsigned long& OutProps);

// Server.dll .text:06cfb8e0: the system's name string id.
SERVER_API int __cdecl GetName(unsigned int SystemId, unsigned int& OutNameId);

// Server.dll .text:06cfb640 (Vector overload).
SERVER_API int __cdecl InZones(unsigned int system_id, const Vector& position, float radius,
                               unsigned int* const out_zones, unsigned int max_zones,
                               unsigned int& out_count);
// Server.dll .text:06cfb760 (view frustum overload: angle x, angle y, distance).
SERVER_API int __cdecl InZones(unsigned int system_id, const Transform& transform,
                               float angle_x, float angle_y, float distance,
                               unsigned int* const out_zones, unsigned int max_zones,
                               unsigned int& out_count);

// Server.dll .text:06cfad10.
SERVER_API int __cdecl ScanObjects(const unsigned int& system_id, unsigned int* const buffer,
                                   unsigned int max_results, const Vector& position, float radius,
                                   unsigned int type_mask, unsigned int& out_count);
} // namespace System

namespace Zone {
// Server.dll .text:06cfba60.
SERVER_API float __cdecl GetRadius(unsigned int zone_id);
// Server.dll .text:06cfbb70 (signed, negative inside).
SERVER_API float __cdecl GetDistance(unsigned int zone_id, const Vector& point);
// Server.dll .text:06cfba80.
SERVER_API int __cdecl GetSize(unsigned int zone_id, Vector& out_size);
// Server.dll .text:06cfbad0.
SERVER_API int __cdecl GetShape(unsigned int zone_id, ZoneShape& out_shape);
// Server.dll .text:06cfb9d0.
SERVER_API Vector __cdecl GetPos(unsigned int zone_id);
// Server.dll .text:06cfba20.
SERVER_API int __cdecl GetOrientation(const unsigned int& zone_id, Matrix& out_matrix);
// Server.dll .text:06cfbbe0.
SERVER_API int __cdecl GetProperties(unsigned int zone_id, unsigned long& out_props);
// Server.dll .text:06cfb970 (0 for an unknown zone).
SERVER_API unsigned int __cdecl GetSystem(unsigned int zone_id);
// Server.dll .text:06cfb990: the zone's faction population; null and -2 for an unknown zone.
SERVER_API int __cdecl GetPopulation(unsigned int zone_id,
                                     weighted_vector<unsigned int> const*& out_population);
// Content's wander guide takes a point when the result is < 1.0.
SERVER_API float __cdecl ClassifyPoint(unsigned int zone_id, const Vector& point);
// Server.dll .text:06cfbca0: the zone's name string id, -2 for an unknown zone.
SERVER_API int __cdecl GetName(unsigned int zone_id, unsigned int& out_name_id);
} // namespace Zone
} // namespace pub

// IServer (92 slots), IChatServer, GetServerInterface / GetChatServerInterface and the three
// chat hooks live in server_iserver.h, whose closure avoids common_cobject.h so FLServer.exe's
// MFC TUs can include it.
#include "server_iserver.h"

// FUN_06d18ea0 (Server.dll internal, cdecl): format, wrap as StyleNode(Style) +
// TextNode(text) rich text, encode into the chat command buffer and send it to Target from
// the console id. Defined in src/Server/server_chat.cpp.
void __cdecl Server_SendStyledChat(unsigned short Style, unsigned int Target,
                                   const wchar_t* Fmt, ...);

// ci traits, CiString / CiWString, CAccount, PlayerDB and `Players` live in
// server_playerdb.h (its closure avoids common_cobject.h, so MFC TUs of FLServer.exe
// can include it).
#include "server_playerdb.h"

// ============================================================================
// SrvAsteroid
// ============================================================================
namespace CmnAsteroid {
    class CAsteroidSystem;
    class CAsteroidField;
}

namespace SrvAsteroid {
    // One server-side record per CmnAsteroid::CAsteroidField: retail's 0x20-byte
    // "field entry" (operator new(0x20)). Defined in src/Server/server_srvasteroid.cpp.
    struct FSrvAsteroidField;

    // Retail layout (.text:06d03710) in member order; the port does not reproduce the
    // VC6 std::list layout (no retail ABI here).
    class SERVER_API SrvAsteroidSystem {
    public:
        SrvAsteroidSystem();
        SrvAsteroidSystem(const SrvAsteroidSystem& Other);
        ~SrvAsteroidSystem();
        SrvAsteroidSystem& operator=(const SrvAsteroidSystem& Other);

        void load(const char* Path);
        void update();
        void set_sys_id(unsigned int SystemId);
        void set_cmn_system(CmnAsteroid::CAsteroidSystem* Sys);
        void map_asteroid_fields();
        int AddRef();
        int Release();

    protected:
        CmnAsteroid::CAsteroidSystem* m_CmnSystem;      // +0x00
        std::list<FSrvAsteroidField*> m_Fields;         // +0x04..+0x0c
        unsigned int m_SystemId;                        // +0x10
        int m_RefCount;                                 // +0x14

        // The module-internal free functions below operate on the members
        // directly, as retail's inline copies of AddRef/set_cmn_system do.
        friend int SrvAsteroid_LoadSystem(unsigned int SystemId, const char* Path);
        friend int SrvAsteroid_UnloadSystem(unsigned int SystemId);
        friend void SrvAsteroid_UpdateSystem(IObjDB* Db);
        friend void SrvAsteroid_MapSystem(unsigned int SystemId);
    };

    // -- Server.dll-internal free functions over the per-system map DAT_06d8d980
    //    (std::map<unsigned int, SrvAsteroidSystem>).

    // FUN_06d032b0. Multiplayer: StarSystem::load, right after CmnAsteroid::Load.
    // Existing entry -> ++RefCount, return 2; otherwise insert a default entry,
    // ++RefCount, SystemId = id, load(Path), return 1.
    int SrvAsteroid_LoadSystem(unsigned int SystemId, const char* Path);

    // FUN_06d03410. From StarSystem::unload. Missing -> 0; --RefCount != 0 -> 2;
    // else erase -> 1.
    int SrvAsteroid_UnloadSystem(unsigned int SystemId);

    // FUN_06d03480. StarSystem's step: the id from Db->GetZoneDb()'s vtable[0], then
    // FUN_06d04480 on every field entry.
    void SrvAsteroid_UpdateSystem(IObjDB* Db);

    // FUN_06d03500. Single player: StarSystem::load. Mirrors the fields the client
    // already built (CmnAsteroid::Find).
    void SrvAsteroid_MapSystem(unsigned int SystemId);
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
        MemberJoined = 6,
        RemovedFromGroup = 7,
        MemberLeft = 8,
    };
}

// FUN_06d19110 (cdecl): the same 8-byte control payload { MsgType, Param & 0xffff } sent
// to every active player, each addressed by CHAT_ID{slot client id}. Only caller: EqObj's
// destroy override FUN_06ce8080 (MsgType 0x14 with the dead player's id).
// Defined in server_chat.cpp.
void Server_BroadcastGroupControl(unsigned int MsgType, unsigned int Param);

struct CMissionObjectives {
    void* Data;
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
    CPlayerGroup(const CPlayerGroup& Other);
    virtual ~CPlayerGroup();
    CPlayerGroup& operator=(const CPlayerGroup& Other);
    static CPlayerGroup* __cdecl FromGroupID(unsigned int GroupId);
    bool AddMember(unsigned int PlayerId);
    bool DelMember(unsigned int PlayerId);
    bool IsMember(unsigned int PlayerId);
    bool AddInvite(unsigned int PlayerId);
    bool DelInvite(unsigned int PlayerId);
    bool IsInvited(unsigned int PlayerId);
    unsigned int GetMemberCount();
    unsigned int GetMember(int Index) const;
    unsigned int GetInviteCount();
    unsigned int GetID();
    bool IsFull();
    void HandleClientLogout(unsigned int PlayerId);
    void SendGroup(BaseGroupMessage::Type MsgType, unsigned int Param);
    void SendChat(int Style, const wchar_t* Msg, ...);
    void DeliverChat(unsigned long MsgType, const void* MsgData);
    void SetMissionObjectives(CMissionObjectives& Objs);
    void SetMissionMessage(SetMissionMessageInfo& Msg);
    void StoreMemberList(std::vector<unsigned int>& OutMembers);
    void RewardMembers(int Amount);
    unsigned int GetMissionID();
    unsigned int GetMissionSetBy();
    void SetMissionID(unsigned int MissionId, unsigned int SetBy);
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
    static unsigned int s_uiGroupID;
};

// ============================================================================
// pub namespaces
// ============================================================================
namespace pub {

SERVER_API int __cdecl IsCommodity(const unsigned int& GoodId, bool& OutCommodity);
SERVER_API int __cdecl GetCargoHoldSize(const unsigned int& ShipArchId, unsigned int& OutSize);
// Server.dll 0x7e3f0: Equipment volume, Root mass.
SERVER_API int __cdecl GetGoodProperties(const unsigned int& GoodId, float& OutVolume, float& OutMass);
SERVER_API int __cdecl GetLoadoutName(const unsigned int& LoadoutId, char* OutBuffer, int MaxLen);
SERVER_API int __cdecl GetLoadoutID(unsigned int& OutId, const char* Nickname);
// Server.dll ordinal 201.
SERVER_API int __cdecl GetLoadout(EquipDescVector& OutLoadout, const unsigned int& LoadoutId);
SERVER_API int __cdecl GetEquipmentID(unsigned int& OutId, const char* Nickname);
SERVER_API int __cdecl GetGoodID(unsigned int& OutId, const char* Nickname);
// Server.dll 0x7E2E0.
SERVER_API int __cdecl GetShipID(unsigned int& OutShipId, const char* ShipName);
SERVER_API int __cdecl TranslateArchToGood(const unsigned int& ArchId, unsigned int& OutGoodId);
SERVER_API int __cdecl GetVoiceID(unsigned int& OutId, const char* Nickname);
SERVER_API int __cdecl GetCostumeID(int& OutId, const char* Nickname);
SERVER_API struct IFileSystem* __cdecl GetDataPath();
SERVER_API int __cdecl GetTime(double& OutTime);
SERVER_API int __cdecl GetRwTime(double& OutTime);
// Server.dll 0x7e1e0 (forwards to Common ::SinglePlayer).
SERVER_API bool __cdecl SinglePlayer();
SERVER_API bool __cdecl NextSystemID(unsigned int& InOutId);
SERVER_API bool __cdecl NextBaseID(unsigned int& InOutId);
SERVER_API int __cdecl GetSystemID(unsigned int& OutId, const char* Nickname);
SERVER_API int __cdecl GetSystemGateConnection(const unsigned int& GateId, unsigned int& OutConnectedSystemId);
SERVER_API int __cdecl GetBaseID(unsigned int& OutId, const char* Nickname);
// Server.dll 0x7efa0.
SERVER_API int __cdecl Save(unsigned int PlayerId, unsigned int SaveType);
SERVER_API bool __cdecl SinglePlayer();
SERVER_API int __cdecl BuildSystemReader(INI_Reader& Reader, const unsigned int& SystemId);
SERVER_API int __cdecl BuildBaseReader(INI_Reader& Reader, const unsigned int& BaseId);
SERVER_API unsigned int __cdecl GetSystemNickname(char* OutBuffer, unsigned int MaxLen, const unsigned int& SystemId);
SERVER_API unsigned int __cdecl GetBaseNickname(char* OutBuffer, unsigned int MaxLen, const unsigned int& BaseId);
SERVER_API int __cdecl GetBaseStridName(unsigned int& OutStrid, const unsigned int& BaseId);
SERVER_API int __cdecl GetLocations(const unsigned int& BaseId, unsigned int* const OutLocations, unsigned int MaxCount, unsigned int& OutCount);
SERVER_API unsigned int __cdecl GetLocationNickname(char* OutBuffer, unsigned int MaxLen, const unsigned int& RoomId);
SERVER_API int __cdecl GetBases(const unsigned int& SystemId, unsigned int* const OutBases, unsigned int MaxCount, unsigned int& OutCount);
SERVER_API int __cdecl GetSystem(unsigned int& OutSystemId, const unsigned int& BaseId);
SERVER_API unsigned int __cdecl GetNicknameId(const char* Nickname);
// Server.dll 0x7e160.
SERVER_API int __cdecl TranslateSystemToMsgIdPrefix(unsigned int SystemId, TString<64>& OutPrefix);
// Server.dll 0x7e0d0: the ship archetype's msg_id_prefix.
SERVER_API int __cdecl TranslateShipToMsgIdPrefix(unsigned int ShipArchId, TString<64>& OutPrefix);
// Server.dll 0x7e050: the good's msg_id_prefix.
SERVER_API int __cdecl TranslateGoodToMsgIdPrefix(unsigned int GoodId, TString<64>& OutPrefix);
// Server.dll 0x7e330: the ship archetype's Root::ObjectType.
SERVER_API int __cdecl GetType(const unsigned int& ShipArchId, unsigned int& OutType);
// Server.dll 0x7e230.
SERVER_API int __cdecl GetShipArchSTRID(const unsigned int& ShipArchId, unsigned int& OutStrid);
// Server.dll ordinal 211. 0 success, -2 solar missing, -4 bad id.
SERVER_API int __cdecl GetMaxHitPoints(unsigned int const& ObjId, int& OutHP);
SERVER_API unsigned short __cdecl MakeId(const char* Nickname);
SERVER_API void __cdecl DebugPrint(const char* Msg, int Level);
SERVER_API int __cdecl GetNavMapScale(unsigned int SystemId, float& OutScale);
SERVER_API int __cdecl ReportFreeTerminal(unsigned int P1, int P2);
SERVER_API HINSTANCE __cdecl DLL_LoadLibrary(const char* DllPath);

namespace Market {
    SERVER_API int __cdecl GetMinInventory(unsigned int BaseId, unsigned int GoodId, int& OutInv);
    SERVER_API int __cdecl GetPrice(unsigned int BaseId, unsigned int GoodId, float& OutPrice);
    SERVER_API int __cdecl GetNominalPrice(unsigned int GoodId, float& OutPrice);
    SERVER_API int __cdecl GetGoodJumpDist(unsigned int GoodId, unsigned int& OutDist);
    SERVER_API int __cdecl IsGoodInDemand(unsigned int BaseId, unsigned int GoodId, bool& OutDemand);
    SERVER_API int __cdecl GetNumCommoditiesForSale(unsigned int BaseId, int* OutCount);
    SERVER_API int __cdecl GetCommoditiesForSale(unsigned int BaseId, unsigned int* const OutGoods, int* InOutCount);
    SERVER_API int __cdecl GetNumCommoditiesInDemand(unsigned int BaseId, int* OutCount);
    SERVER_API int __cdecl GetCommoditiesInDemand(unsigned int BaseId, unsigned int* const OutGoods, int* InOutCount);
}

namespace Audio {
    struct Tryptich {
        unsigned int SpaceMusic;
        unsigned int DangerMusic;
        unsigned int BattleMusic;
        unsigned int OverrideMusic;
        // +0x10: Content's Act_PlayMusic stores value 5 of its line (bool), the death music 1;
        // SetMusic (06d5eec0) passes it as a byte to IClient SET_MUSIC, and freelancer.exe
        // FUN_00553340 stores its negation (SETZ) beside the override tracks.
        unsigned char bPlayOnce; // +0x10: the music plays once, not looping (Act_PlayMusic value 5; the death music 1)
        // +0x14: the fade time, a float's bits (-1.0f = none). Declared unsigned: the dword is
        // moved by integer copies in retail (SetMusic pushes it as a dword); declared float, every
        // reader and writer (ActPlayMusic, the random mission and death music, SetMusic) compiles
        // to a different instruction sequence.
        unsigned int FadeBits;
    };

    SERVER_API int __cdecl SetMusic(unsigned int PlayerId, const Tryptich& Track);
    SERVER_API int __cdecl CancelMusic(unsigned int PlayerId);
    SERVER_API int __cdecl PlaySoundEffect(unsigned int PlayerId, unsigned int SoundId);
}

namespace Phantom {
    SERVER_API int __cdecl Create(unsigned int SystemId, const Vector& MinPos, const Vector& MaxPos, const Matrix& Orient, unsigned int Flags, void*& OutHandle);
    SERVER_API int __cdecl Create(unsigned int SystemId, float Radius, const Vector& Center, unsigned int Flags, void*& OutHandle);
    SERVER_API int __cdecl Destroy(void* Handle);
    SERVER_API int __cdecl SetActive(void* Handle, bool bActive);
    SERVER_API int __cdecl Attach(const unsigned int& ObjId, void* Handle);
    SERVER_API int __cdecl Detach(void* Handle);
}

namespace AI {
    SERVER_API OP_RTYPE __cdecl SubmitState(unsigned int Flid, BaseOp* Op);
    SERVER_API OP_RTYPE __cdecl SubmitDirective(unsigned int Flid, BaseOp* Op);
    SERVER_API OP_RTYPE __cdecl set_directive_priority(unsigned int Flid, DirectivePriority Priority);
    SERVER_API int __cdecl get_behavior_id(unsigned int Flid);
    SERVER_API int __cdecl get_state_graph_id(unsigned int Flid);
    SERVER_API bool __cdecl get_personality(unsigned int Flid, Personality& OutPersonality);
    SERVER_API bool __cdecl enable_maneuver(unsigned int Flid, int ManeuverId, bool bEnable);
    SERVER_API bool __cdecl enable_all_maneuvers(unsigned int Flid);
    SERVER_API bool __cdecl lock_maneuvers(unsigned int Flid, bool bLock);
    SERVER_API ScanResponse __cdecl get_scan_response(unsigned int ScannerFlid, unsigned int TargetFlid, unsigned int GoodId);
    SERVER_API int __cdecl submit_forced_target(unsigned int Flid, unsigned int TargetFlid);
    SERVER_API int __cdecl remove_forced_target(unsigned int Flid, unsigned int TargetFlid);
    SERVER_API bool __cdecl set_player_enemy_clamp(unsigned int Flid, int MinClamp, int MaxClamp);
    // .text:06d5d7a0: ShipFlid is the ship whose IObjAffect +0x10/+0x14 get the new
    // leader/offset.
    SERVER_API FORMATION_RTYPE __cdecl update_formation_state(unsigned int ShipFlid, unsigned int LeaderFlid, const Vector& Offset);
    SERVER_API void __cdecl refresh_state_graph(unsigned int Flid);
}

namespace Player {
    struct MissionObjective {
        unsigned int Type;
        FmtStr Description;
    };

    SERVER_API int __cdecl GetRep(const unsigned int& PlayerId, int& OutRep);
    SERVER_API int __cdecl SendNNMessage(unsigned int PlayerId, unsigned int MessageId);
    SERVER_API int __cdecl ForceLand(unsigned int PlayerId, unsigned int BaseId);
    SERVER_API int __cdecl RevertCamera(unsigned int PlayerId);
    // Server.dll .text:06d55e60.
    SERVER_API int __cdecl SetCamera(unsigned int PlayerId, const Transform& Camera, float Fov,
                                     float Aspect);
    // Server.dll .text:06d54d20 / .text:06d54fb0.
    SERVER_API int __cdecl EnumerateCargo(const unsigned int& PlayerId,
                                          CargoEnumerator& Enumerator);
    SERVER_API int __cdecl RemoveCargo(const unsigned int& PlayerId, unsigned short CargoSlot,
                                       unsigned int Quantity);
    // Server.dll .text:06d550a0.
    SERVER_API int __cdecl SetShipAndLoadout(const unsigned int& PlayerId, unsigned int ShipArchId,
                                             const EquipDescVector& Loadout);
    SERVER_API int __cdecl InspectCash(const unsigned int& PlayerId, int& OutCash);
    SERVER_API int __cdecl SetInitialPos(const unsigned int& PlayerId, const Vector& Position);
    SERVER_API int __cdecl SetInitialOrnt(const unsigned int& PlayerId, const Matrix& Orientation);
    SERVER_API int __cdecl AdjustCash(const unsigned int& PlayerId, int Amount);
    SERVER_API int __cdecl GetShipID(const unsigned int& PlayerId, unsigned int& OutShipId);
    // The ship's space object id.
    SERVER_API int __cdecl GetShip(const unsigned int& PlayerId, unsigned int& OutShipObjId);
    SERVER_API int __cdecl GetAssetValue(const unsigned int& PlayerId, float& OutValue);
    SERVER_API int __cdecl GetRank(const unsigned int& PlayerId, int& OutRank);
    SERVER_API int __cdecl SetRank(unsigned int PlayerId, int Rank);
    // Server.dll 0x06d56460; Content's loader calls (player, controller, player, false, 0).
    SERVER_API int __cdecl SetMsnID(unsigned int PlayerId, unsigned int MissionId,
                                   unsigned int SubId, bool bNotify, unsigned int NotifyArg);
    // Server.dll .text:06d55830.
    SERVER_API int __cdecl DisplayMissionMessage(unsigned int const& PlayerId, FmtStr const& Text,
                                                MissionMessageType MsgType, bool bBroadcast);
    // Server.dll .text:06d55df0.
    SERVER_API int __cdecl PopUpDialog(unsigned int PlayerId, FmtStr const& Title,
                                      FmtStr const& Text, unsigned int Buttons);
    // Server.dll .text:06d55f80.
    SERVER_API int __cdecl LoadHint(unsigned int PlayerId, BaseHint* Hint);
    // Server.dll .text:06d549d5.
    SERVER_API int __cdecl MarkObj(unsigned int PlayerId, unsigned int ObjectId, int MarkType);
    SERVER_API int __cdecl GetGender(const unsigned int& PlayerId, int& OutGender);
    SERVER_API int __cdecl SetMoneyNeededToNextRank(unsigned int PlayerId, int Money);
    // Server.dll 0x75280.
    SERVER_API int __cdecl GetMoneyNeededToNextRank(const unsigned int& PlayerId, int& OutMoney);
    // Server.dll 0x75e40.
    SERVER_API int __cdecl ReturnPlayerStats(unsigned int PlayerId, unsigned char* Data, int DataLen);
    // Server.dll 0x75e20.
    SERVER_API int __cdecl ReturnBestPath(unsigned int PlayerId, unsigned char* Data, int DataLen);
    SERVER_API int __cdecl GetGroupMembers(unsigned int PlayerId, std::vector<unsigned int>& OutMembers);
    // Server.dll 0x75fa0.
    SERVER_API int __cdecl GetGroupSize(unsigned int PlayerId, unsigned int& OutSize);
    // Server.dll 0x763a0.
    SERVER_API int __cdecl RewardGroup(unsigned int PlayerId, int Amount);
    // Server.dll 0x75fe0; retail takes VC6's wstring.
    SERVER_API int __cdecl GetName(unsigned int PlayerId, std::wstring& OutName);
    // Server.dll 0x76170.
    SERVER_API int __cdecl IsGroupMember(unsigned int PlayerId, unsigned int OtherId, bool& OutResult);
    // Server.dll 0x761c0.
    SERVER_API int __cdecl RemoveFromGroup(unsigned int PlayerId);
    SERVER_API int __cdecl SetMissionObjectives(const unsigned int& PlayerId, const unsigned int& MissionId, const MissionObjective* Objs, unsigned int Count, const FmtStr& Title, unsigned char Type, const FmtStr& Desc);
    SERVER_API int __cdecl ReplaceMissionObjective(const unsigned int& PlayerId, const unsigned int& MissionId, unsigned int Index, const MissionObjective& Obj);
    SERVER_API int __cdecl SetMissionObjectiveState(const unsigned int& PlayerId, const unsigned int& MissionId, int Index, unsigned int State);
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
    SERVER_API int __cdecl SetInvincible(unsigned int ObjId, bool bInvincible, bool Param3,
                                        float Duration);
    // Content calls (id, false, true, 1.0f) for a critical loot.
    SERVER_API int __cdecl SetInvincible2(unsigned int ObjId, unsigned char bInvincible,
                                         unsigned char Param3, float Duration);
    // 06cf88a0: writes the two raw getter bytes into its output references.
    SERVER_API int __cdecl GetInvincible(unsigned int ObjId, unsigned char& OutFromPlayers,
                                         unsigned char& OutProtect, float& OutMaxHpLoss);

    // Server.dll 0x18da0.
    SERVER_API int __cdecl GetType(unsigned int ObjId, unsigned int& OutType);
    // Server.dll 0x19a40.
    SERVER_API int __cdecl GetJumpTarget(const unsigned int& ObjId, unsigned int& OutSystemId,
                                         unsigned int& OutObjectId);

    // Server.dll 0x19880.
    SERVER_API int __cdecl GetDockingTarget(const unsigned int& ObjId, unsigned int& OutTarget);

    // Server.dll 0x18ba0.
    SERVER_API int __cdecl GetRep(unsigned int ObjId, int& OutRep);

    // Server.dll 0x20551.
    SERVER_API int __cdecl GetRelativeHealth(unsigned int const& ObjId, float& OutRatio);

    SERVER_API int __cdecl SetRelativeHealth(const unsigned int& ObjId, float Ratio);

    SERVER_API int __cdecl LightFuse(const unsigned int& ObjId, const char* FuseName, float Delay);

    // ClientId is the client the request goes to (IClient::SendServerRequestSpaceScript).
    SERVER_API int __cdecl RequestSpaceScript(const unsigned int& ObjId, const Vector& Pos,
                                              const int& CameraMode, unsigned int ClientId,
                                              const char* ScriptName);

    // Server.dll .text:06cf8a80.
    SERVER_API int __cdecl GetLocation(unsigned int ObjId, Vector& OutPos, Matrix& OutOrient);

    // Server.dll .text:06cf8e00.
    SERVER_API int __cdecl GetSystem(unsigned int ObjId, unsigned int& OutSystemId);

    SERVER_API int __cdecl GetRadius(unsigned int const& ObjId, float& OutRadius,
                                     Vector& OutCenter);

    SERVER_API int __cdecl GetTarget(unsigned int const& ObjId, unsigned int& OutTargetId);

    SERVER_API int __cdecl GetSolarRep(unsigned int SolarId, int& OutRep);

    // Server.dll 0x18d00.
    SERVER_API int __cdecl GetSolarParent(unsigned int const& ObjId, unsigned int& OutParentId);

    // Server.dll 0x1ac00.
    SERVER_API int __cdecl GetTradelaneNextAndPrev(const unsigned int& obj_id_ref,
                                                   unsigned int& out_next, unsigned int& out_prev);

    // Server.dll 0x18b20.
    SERVER_API int __cdecl GetMotion(unsigned int ObjId, Vector& OutLinear, Vector& OutAngular);

    // OutArchId = Good2Arch(GoodId).
    SERVER_API int __cdecl GetArchetypeID(unsigned int const& GoodId, unsigned int& OutArchId);

    // Server.dll 0x196d0.
    SERVER_API int __cdecl GetCargoSpaceOccupied(unsigned int const& ObjId, unsigned int& OutOccupied);

    // Server.dll .text:06cf9230.
    SERVER_API int __cdecl SendComm(unsigned int SenderId, unsigned int TargetId,
                                     unsigned int VoiceId, const Costume* CommCostume,
                                     unsigned int CaptionIds, unsigned int* TextIds,
                                     int TextCount, unsigned int PermutationIds, float Duration,
                                     bool bInterrupt);

    SERVER_API int __cdecl DrainShields(unsigned int ObjId);

    // Server.dll 0x18870. 0 when the object exists and is alive, -2 otherwise.
    SERVER_API int __cdecl ExistsAndAlive(unsigned int ObjId);

    SERVER_API int __cdecl GetVoiceID(unsigned int const& ObjId, unsigned int& OutVoiceId);

    SERVER_API int __cdecl DockRequest(const unsigned int& ObjId, const unsigned int& TargetId);

    // Server.dll 0x1a6e0. DockPort is -1 for any port.
    SERVER_API int __cdecl Dock(const unsigned int& ShipId, const unsigned int& TargetId,
                                int DockPort, DOCK_HOST_RESPONSE Response);

    // Server.dll 0x1a370.
    SERVER_API int __cdecl Relocate(const unsigned int& ObjId, const unsigned int& SystemId,
                                    const Vector& Position, const Matrix& Orientation);

    // Server.dll .text:06cfa220.
    SERVER_API int __cdecl JumpIn(const unsigned int& ShipId, const unsigned int& GateId);

    // Server.dll 0x18e70.
    SERVER_API int __cdecl GetHardpoint(const unsigned int& ObjId, const char* HardpointName,
                                        Vector* OutPosition, Matrix* OutOrientation);

    // Server.dll .text:06cfa520.
    SERVER_API int __cdecl Launch(const unsigned int& LaunchObjId, const unsigned int& DockObjId,
                                  int DockPortIndex);

    // Server.dll .text:06cf9ac0. Content passes (dock target, occupied, terminal).
    SERVER_API int __cdecl Activate(const unsigned int& ObjId, bool bActivate, int Param);

    // Server.dll .text:06cfa9f0.
    SERVER_API int __cdecl FormationResponse(const unsigned int& ObjId, FORMATION_RTYPE Response);

    // Server.dll .text:06cfaa50. Content passes responses 1/4/5.
    SERVER_API int __cdecl LaneResponse(const unsigned int& ObjId, int Response);

    SERVER_API int __cdecl GetScannerRange(unsigned int ObjId, int& OutRadarRange,
                                           int& OutCargoScanRange);

    SERVER_API int __cdecl JettisonEquipment(const unsigned int& ObjId,
                                             const unsigned short& EquipId, const int& Quantity);
} // namespace SpaceObj

// Server.dll .text:06cffd10.
SERVER_API int __cdecl ReportFreeTerminal(unsigned int DockTargetId, int TerminalIndex);

// Server.dll 0x7e270. 0 found, -2 the archetype failed to load, -3 no such hardpoint.
SERVER_API int __cdecl FindHardpoint(char const* Name, unsigned int ShipArchId, Vector& OutPos,
                                     Matrix& OutRot);
} // namespace pub

static_assert(sizeof(OwnerList<pub::SpaceObj::CargoDesc>) == 0x14, "OwnerList sizeof 0x14");

// Member-level export on purpose: class-level dllexport (or an extern-template base) also
// exports all of MetaList<CargoDesc>, which retail never exports. Known gap: MSVC
// member-level export emits no ??_7.
#define OWNERLIST_CARGODESC_EXPORTS                                                               \
    template SHARED_INLINE_API OwnerList<pub::SpaceObj::CargoDesc>::OwnerList();                  \
    template SHARED_INLINE_API OwnerList<pub::SpaceObj::CargoDesc>::OwnerList(                    \
        OwnerList<pub::SpaceObj::CargoDesc> const&);                                              \
    template SHARED_INLINE_API OwnerList<pub::SpaceObj::CargoDesc>::~OwnerList();                 \
    template SHARED_INLINE_API OwnerList<pub::SpaceObj::CargoDesc>&                               \
        OwnerList<pub::SpaceObj::CargoDesc>::operator=(OwnerList<pub::SpaceObj::CargoDesc> const&); \
    template SHARED_INLINE_API void OwnerList<pub::SpaceObj::CargoDesc>::free();
