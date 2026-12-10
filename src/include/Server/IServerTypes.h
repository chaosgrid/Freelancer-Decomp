// Parameter structures and enums of the IServer interface: login info, fire-weapon, activate,
// set-target, trade-lane, cargo and goods records, object and collision updates, the
// visited-state, best-path and player-stats blocks, CharacterID, ChatID, ServerStats and the
// result codes.
//
// Shared by Server.dll, rpclocal.dll and freelancer.exe; Content.dll builds the best-path reply
// and the player-stats block.
// RetailVector is the VC6 vector layout that some records use.
//
// Retail: Server.dll, the IServer interface.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

#include <cfloat>
#include <cstddef>
#include <cstring>
#include <list>
#include <vector>

// The VC6 std::vector layout, used by some records and by rpclocal's internal packet
// storage: allocator padding followed by three pointers. The owning payloads
// FireWeaponInfo and TractorObjectsInfo use std::vector.
template<typename T>
struct RetailVector {
    // The VC6 vector's allocator<T> member, an empty class: one byte, then three
    // alignment bytes. The original's FIREWEAPON / TRACTOROBJECTS packet constructors
    // (rpclocal) store this one byte; nothing reads it.
    unsigned char AllocPad;
    unsigned char Pad_0x01[3];
    T* Begin;                // _First
    T* End;                  // _Last
    T* Cap;                  // _End

    unsigned int Count() const {
        return Begin != nullptr ? (unsigned int)(End - Begin) : 0;
    }
};

// IServer::Startup's parameters. Server.dll's Startup passes them to PlayerDB::Init,
// LoadLibrary(ModulePath), DataConfig::startup(INIPath) and IClient::Startup; rpclocal's
// Startup copies ModulePath.
#pragma pack(push, 1)
struct StartupInfo {  // retail: SStartupInfo
    // Path of the module that owns GetClientInterface (the caller's own module; rpclocal
    // overwrites this with its own path before forwarding).
    char ModulePath[0x104];

    // Path of freelancer.ini (DataConfig::startup / initial_world reader).
    char INIPath[0x104];

    // Max player count (PlayerDB::Init, IClient::Startup's maxPlayers).
    unsigned int MaxPlayers;

    // The DirectPlay host port. Forwarded to IClient::Startup; RemoteClient passes it to
    // CDPServer::BeginHosting, which adds it as the address's "port" component when
    // non-zero. FLServer's -P switch sets it.
    unsigned int Port;

    // Players may damage other players. Stored in g_AllowPvp; the damage paths drop
    // player-on-player hits while it is 0. FLServer: "Allow Players to Harm Other
    // Players"; single player sets 1.
    unsigned char AllowPvp;

    // New accounts may be created (PlayerDB::Init keeps it; it gates account creation at
    // login). FLServer: "Allow New Players"; single player 1.
    unsigned char AllowNewPlayers;

    unsigned char Pad_0x212[2];
};
#pragma pack(pop)

// Passed to IServer::Login and PlayerDB::Login. CreateFlag is checked in LoadUserData before
// CreateAccount.
#pragma pack(push, 1)
struct LoginInfo {  // retail: SLoginInfo
    // rpclocal's IServerImpl::Login copies AccountName and Password, then reads CreateFlag;
    // the receiver caps the strings at 40 and 16 characters.
    wchar_t AccountName[40];    // account/character name (wide)
    // Never written by the client (CLoginMgr::Login leaves it uninitialised) nor copied by
    // rpclocal; nothing reads it.
    unsigned char Field_0x50[0x50];
    // The second wide string; only its 16-character width is known (the name is the port's).
    wchar_t Password[16];
    unsigned int CreateFlag;    // nonzero = allow account creation
    unsigned int Pad_C4;        // padding
};
#pragma pack(pop)

// IServer payload structures. A member whose purpose is not known keeps a Field_0xNN name.

// FireWeapon's record. The original's vector is a VC6 std::vector<unsigned short> owned by
// the record; here it is std::vector. The original inlines the special members everywhere:
// the constructor sets ObjectID 0, TargetPos to FLT_MAX x3 and an empty vector; copy is a
// deep element copy; the destructor frees the vector -- what the implicit members do.
struct FireWeaponInfo {  // retail: XFireWeaponInfo
    FireWeaponInfo()
        : ObjectID(0)
    {
        TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
    }

    unsigned int ObjectID;
    Vector TargetPos;
    std::vector<unsigned short> Hardpoints;
};

// ActivateEquip's record.
struct ActivateEquipInfo {  // retail: XActivateEquip
    unsigned int ObjectID;
    unsigned short EquipID;
    bool Activate;
    unsigned char Pad_0x07;
};

// ActivateCruise's record.
struct ActivateCruiseInfo {  // retail: XActivateCruise
    unsigned int ObjectID;
    bool Activate;
    unsigned char DisruptCruise; // second argument of IObjAffect::ToggleCruise
    unsigned char Pad_0x06[2];
};

// ActivateThrusters's record.
struct ActivateThrustersInfo {  // retail: XActivateThrusters
    unsigned int ObjectID;
    bool Activate;
    unsigned char Pad_0x05[3];
};

// SetTarget's record.
struct SetTargetInfo {  // retail: XSetTarget
    unsigned int ObjectID;
    unsigned short SubObjID;        // compared against the SUBOBJ_ID_NONE export
    unsigned short Pad_0x06;
    unsigned int TargetObjectID;
    unsigned short TargetSubObjID;
    unsigned short Pad_0x0e;
};

// TractorObjects's record. The original's VC6 vector owns its ids; here it is std::vector.
struct TractorObjectsInfo {  // retail: XTractorObjects
    unsigned int ObjectID;
    unsigned short TractorEquipID;
    unsigned short Pad_0x06;
    std::vector<unsigned int> TargetIDs;
};

// GoTradelane's record.
struct GoTradelaneInfo {  // retail: XGoTradelane
    unsigned int ObjectID;        // compared against the player's ship id
    unsigned int TradelaneRing1;
    unsigned int TradelaneRing2;
    // One byte, passed on by Server.dll's trade-lane start: copied unread into the type-4
    // message it hands the other ships' IBehaviorManager and into the
    // IClient::SendCommonGoTradeLane notification to the observing players. Nothing in
    // Server.dll tests it; the name is the port's.
    bool MidLane;
    unsigned char Pad_0x0d[3];
};

// JettisonCargo's record.
struct JettisonCargoInfo {  // retail: XJettisonCargo
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Pad_0x06;
    unsigned int Count;
};

// SPRequestUseItem's record.
struct SPUseItem {  // retail: SSPUseItem
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

// GFGoodBuy's record, filled by ClientMarketRequestBuy.
struct GFGoodBuyInfo {  // retail: SGFGoodBuyInfo
    unsigned int BaseID;   // +0x00
    unsigned int Null04;   // +0x04  always 0 from client
    unsigned int GoodID;   // +0x08
    unsigned int Count;    // +0x0c
};
static_assert(sizeof(GFGoodBuyInfo) == 0x10, "SGFGoodBuyInfo sizeof 0x10");

// GFGoodSell's record, filled by ClientMarketRequestSell; three dwords are serialized.
struct GFGoodSellInfo {  // retail: SGFGoodSellInfo
    unsigned int BaseID;
    unsigned int GoodID;
    unsigned int Count;
};

// GFGoodVaporized's record, three dwords like GFGoodSellInfo. Server.dll copies them
// unread, with the session id, into GF_GOOD_VAPORIZED; nothing reads them, and no client
// sender of GFGoodVaporized is known.
struct GFGoodVaporizedInfo {  // retail: SGFGoodVaporizedInfo
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

// SPObjUpdate's record.
struct SPObjUpdateInfo {  // retail: SSPObjUpdateInfo
    unsigned int ObjectID;
    Quaternion Orientation;
    Vector Position;
    double Timestamp;            // read as an 8-byte double, narrowed to float on the wire
    unsigned int ThrottleBits;   // throttle float bits
    unsigned char State;         // ship state/behavior byte
    unsigned char Pad_0x2d[3];
};

// SPMunitionCollision's record, read by CStarSystem::MunitionCollision; the hit position
// stays raw float bits because rpclocal's wire marshalling copies dwords.
struct SPMunitionCollisionInfo {  // retail: SSPMunitionCollisionInfo
    unsigned int ProjectileArchID; // munition archetype id (Archetype::GetEquipment)
    unsigned int AttackerID;       // shooter object id (MunitionImpact::ShooterID, DamageList inflictor)
    unsigned int ObjectID;         // Server.dll looks the object up by this member
    unsigned short SubObjID;       // sub-object hit (MunitionImpact::SubObjID)
    unsigned short Pad_0x0e;
    unsigned int HitPosX;          // hit position x (float bits, MunitionImpact::HitPos)
    unsigned int HitPosY;          // hit position y (float bits)
    unsigned int HitPosZ;          // hit position z (float bits)
};

// SPObjCollision's record. The client object that collided sends it about itself (source)
// and its partner (target); Server.dll damages the target.
struct SPObjCollisionInfo {  // retail: SSPObjCollisionInfo
    unsigned int SourceID;          // +0x00  the sending object
    unsigned short SourceSubObjID;  // +0x04  the sub-object it was hit on
    unsigned short Pad_0x06;        // +0x06
    unsigned int TargetID;          // +0x08  the partner; Server.dll looks the object up by this field
    unsigned short TargetSubObjID;  // +0x0c  the partner's sub-object
    unsigned short Pad_0x0e;        // +0x0e
    unsigned int DamageBits;        // +0x10  collision damage float bits (CollisionDamageInfo::Damage)
};
static_assert(sizeof(SPObjCollisionInfo) == 0x14, "SSPObjCollisionInfo sizeof 0x14");

// SPBadLandsObjCollision's record.
struct SPBadLandsObjCollisionInfo {  // retail: SSPBadLandsObjCollisionInfo
    // CStarSystem::BadlandsCollision passes it as the killer of Destroy(DESTROY_FUSE, ...)
    // on the object; the name is the port's.
    unsigned int BadLandsObjID;
    unsigned int ObjectID;      // the object destroyed (FindObject)
    unsigned short SubObjID;  // serialized by rpclocal; Server.dll does not read it
    unsigned short Pad_0x0a;
};

// The visited-state block that IServer::SetVisitedState and IClient::SendCommonSetVisitedState
// carry: this header, then Count VisitedStateEntry records at a 5-byte stride. The client sends
// one visit (SetPlayerVisitFlags), PlayerData::SendVisitedState the whole visit map.
struct VisitedStateHeader {
    int Count;                  // +0x00 signed; the readers refuse a negative count
};
static_assert(sizeof(VisitedStateHeader) == 4, "visited-state header is 4 bytes");

// One visit of the visited-state block.
#pragma pack(push, 1)
struct VisitedStateEntry {
    unsigned int ID;            // +0x00 the key of the visit map (PlayerData::VisitMap)
    unsigned char VisitFlags;   // +0x04
};
#pragma pack(pop)
static_assert(sizeof(VisitedStateEntry) == 5, "visited-state entry is 5 bytes");

// The best-path block: this header, then Count points. The client's request
// (RequestPlayerBestPath, IServer::RequestBestPath) is a BestPathRequest; the reply (Content's
// GameSupport, pub::Player::ReturnBestPath, IClient::SendCommonRequestBestPath) is the header
// and the points of the path.
struct BestPathHeader {
    unsigned int ClientCookie;   // +0x00 the requester's cookie, echoed in the reply
    int Count;                   // +0x04 the points that follow
    // +0x08 the reply: no path was found (the client shows its no-best-path text); the
    // request: 0.
    unsigned char NoPath;
    unsigned char Pad_0x09[3];
};
static_assert(sizeof(BestPathHeader) == 0x0c, "best-path header is 0x0c bytes");

struct BestPathPoint {
    Vector Position;             // +0x00
    // +0x0c the reply: the trade-lane ring or jump connection the point belongs to; the
    // request: 0.
    unsigned int ObjectID;
    unsigned int SystemID;       // +0x10
};
static_assert(sizeof(BestPathPoint) == 0x14, "best-path point is 0x14 bytes");

// The request: the header with Count 2, the start point and the end point. Server.dll reads
// the cookie, both positions and both system ids.
struct BestPathRequest {
    BestPathHeader Header;       // +0x00
    BestPathPoint From;          // +0x0c
    BestPathPoint To;            // +0x20
};
static_assert(offsetof(BestPathRequest, From) == 0x0c, "BestPathRequest::From offset");
static_assert(offsetof(BestPathRequest, To) == 0x20, "BestPathRequest::To offset");
static_assert(sizeof(BestPathRequest) == 0x34, "best-path request is 0x34 bytes");

// The player-stats block: Content's GameSupport builds it for Message::REQUEST_PLAYER_STATS and
// sends it with pub::Player::ReturnPlayerStats; the client (IClient::SendCommonRequestPlayerStats)
// shows it in the player information sheet. This header, then ShipKillCount PlayerStatsShipKills,
// then ReputationCount Reputation::Relation {group, feeling of the player's vibe towards it}.
// The ids are the resources.dll headings the client shows the values under.
struct PlayerStatsHeader {
    // +0x00 random missions completed, mission type 7 and types 0..5; ids 0x64b "Total
    // Missions:"
    int RandomMissionsCompleted;
    int RandomMissionsAborted;   // +0x04 mission types 0..5; not shown
    int RandomMissionsFailed;    // +0x08 mission types 0..5; not shown
    float TotalCashEarned;       // +0x0c (float) of the int total; not shown
    float TotalTimePlayed;       // +0x10 seconds; ids 0x646 "Total Time:"
    int SystemsVisited;          // +0x14 ids 0x647
    int BasesVisited;            // +0x18 ids 0x648
    int HolesVisited;            // +0x1c jump holes found; ids 0x649
    int ShipKillCount;           // +0x20 entries of the first table
    int Rank;                    // +0x24 ids 0x61d "Current Level:"
    int Worth;                   // +0x28 cash + (int) asset value; ids 0x61e "Current Worth:"
    // +0x2c ids 0x61f; 0x7fffffff at the maximum level, <= 0 when a mission is needed
    int MoneyNeededToNextRank;
    int ReputationCount;         // +0x30 entries of the second table
};
static_assert(offsetof(PlayerStatsHeader, ShipKillCount) == 0x20, "player-stats ShipKillCount offset");
static_assert(offsetof(PlayerStatsHeader, ReputationCount) == 0x30, "player-stats ReputationCount offset");
static_assert(sizeof(PlayerStatsHeader) == 0x34, "player-stats header is 0x34 bytes");

// One entry of the player-stats block's first table: kills per ship archetype, in id order.
struct PlayerStatsShipKills {
    unsigned int ShipArchID;     // +0x00 Archetype::GetShip
    int Count;                   // +0x04
};
static_assert(sizeof(PlayerStatsShipKills) == 8, "player-stats ship-kill entry is 8 bytes");

// CollisionGroupDesc: ReqCollisionGroups takes a std::list of them. Defined once, in
// Archetype.h.
struct CollisionGroupDesc;

// The status byte PlayerDB::Login returns and IServerImpl::Login sends in
// FLPACKET_SERVER_LOGINRESPONSE (SendServerLoginResponse's Status); the client's LoginMgr
// keeps it.
enum LoginStatus : unsigned char
{
    LOGIN_BANNED = 0,           // PlayerData::LoginAccount: the account is banned
    LOGIN_ALREADY_LOGGED_IN = 1,  // PlayerDB::Login: the account name is already in a slot
    // PlayerDB::LoadUserData: the account could not be opened or created (the single-player
    // client then logs in again asking for it to be created).
    LOGIN_NO_ACCOUNT = 2,
    LOGIN_ACCEPTED = 3,
    // PlayerData::LoginAccount: the account directory is not accessible, or in single player
    // no character could be loaded from it. The client has no case of its own for it.
    LOGIN_NO_CHARACTER = 6,
    LOGIN_ACCOUNT_LOCKED = 7,    // PlayerData::LoginAccount: CAccount::Locked
};

// InvincibilityReason — SPRequestInvincibility's 3rd argument, and the key of the server's
// Invincibility records (one record per reason). rpclocal writes it as one byte; the ABI
// passes a dword. Server.dll's SPRequestInvincibility honours turning it on for
// INVINCIBILITY_DOCKING (the ship is in a dockable solar's dock queue) and
// INVINCIBILITY_CAMERA only. The fixed underlying type admits every byte value decoded from
// the wire.
enum InvincibilityReason : int {
    INVINCIBILITY_LAUNCH = 1,    // the server, from launch until LaunchComplete
    // The client while a docking is pending; the server through a jump gate or hole, cleared
    // on the tradelane release.
    INVINCIBILITY_DOCKING = 2,
    INVINCIBILITY_SCRIPT = 3,    // pub::SpaceObj::SetInvincible
    INVINCIBILITY_FUSE = 4,      // a fuse's make-invincible action
    INVINCIBILITY_CAMERA = 5,    // the client's script / static camera scenes
};

// CommResult enum
enum class CommResult : int {
    SUCCESS = 0,
    FAILED = 1,
    CANCELLED = 2,
    TIMEOUT = 3
};

// EFLConnection enum
enum class FLConnection : int {  // retail: EFLConnection
    NONE = 0,
    LOCAL = 1,
    REMOTE = 2
};

// SetManeuver's record. HUD_Maneuvers::RequestManeuver fills
// {ShipFrom (watched player ship), ObjectID (target), ManeuverID (behavior id)}.
struct SetManeuverInfo {  // retail: XSetManeuver
    unsigned int ShipFrom;    // player ship id
    unsigned int ObjectID;    // target object id
    unsigned int ManeuverID;        // behavior/maneuver id
};

// CDAPacket: the RPC packet base, a class as in the original, defined in
// src/include/RPC/Packet.h. The IServer / IClient interfaces only pass pointers to it.
// Registry: src/Network/RPCLocal/PacketRegistry.cpp (protocol: docs/re/rpclocal.md).
class CDAPacket;

// Defined in EquipDesc.h; EquipDescList is a class in retail.
class EquipDescList;
struct EquipDesc;

// CharacterID: a 0x200-byte NUL-terminated, case-insensitive character/account identifier
// (freelancer.exe's CharacterInfo places flag bytes right after it). Common.dll exports
// exactly seven members (no destructor, copy constructor or operator>): the constructor
// (Buffer[0] = 0), IsValid (Buffer[0] != 0), Invalidate, operator= (strcpy) and
// operator< / == / != (stricmp). Server.dll imports operator= by name, so all seven are
// COMMON_API and defined out of line in src/Game/Common/Core/FLIDMaker.cpp.
struct CharacterID {  // retail: CHARACTER_ID
    char Buffer[0x200];

    // The original zeroes only Buffer[0]; here the whole buffer is zeroed.
    COMMON_API CharacterID();

    COMMON_API bool IsValid() const;  // retail: is_valid
    COMMON_API void Invalidate();  // retail: invalidate

    // Returns a const reference, as in the original.
    COMMON_API CharacterID const& operator=(CharacterID const& other);
};

static_assert(sizeof(CharacterID) == 0x200, "CharacterID must match the retail 512-byte buffer");

COMMON_API bool operator<(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator==(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator!=(CharacterID const& lhs, CharacterID const& rhs);

// CreateNewCharacter's first argument. Name is a wide, NUL-terminated character name
// (rpclocal copies up to 0x40 characters with wcsncpy; PlayerDB::CreateNewCharacter takes
// its wcslen); rpclocal's serializer reads the four ids one by one. FactionID, the first
// dword after Name, bounds Name to 24 characters, against rpclocal's wcsncpy count of 0x40
// (safe only because of the terminator). The exact capacity of Name is not known, so there
// is no size assert. (The serialized payload is 0x90 bytes, the packet's size.)
struct CreateCharacterInfo {  // retail: SCreateCharacterInfo
    wchar_t Name[24];
    // Server.dll looks each one up in NewChar::g_TheDB:
    unsigned int FactionID;  // [Faction] nickname id
    unsigned int BaseID;  // home base id (a [Faction] `base`)
    unsigned int PackageID;  // [Package] nickname id
    unsigned int PilotID;  // [Pilot] nickname id
};

// GetServerStats copies Server.dll's g_ServerStats, overriding PlayerCount with the active
// player count and Reserved1..Reserved3 with 0. rpclocal's body does nothing. Startup
// zero-fills it; the counters below are the only other writers.
struct ServerStats {
    unsigned int PlayerCount;           // active player count (overridden)
    unsigned int LoginSuccessCount;     // Login, LOGIN_ACCEPTED
    unsigned int LogoutCount;           // PlayerDB::Logout
    unsigned int LoginFailCount;        // Login, other results
    // Multiplayer player-ship deaths, incremented by CSrvEqObj::Destroy for a player-owned
    // object with kind DESTROY_FUSE, after the PLAYER_DIED group-control broadcast.
    unsigned int PlayerDeathCount;
    unsigned int Field_0x14;            // only the Startup zero-fill writes it
    unsigned int Field_0x18;            // only the Startup zero-fill writes it
    unsigned int AbortMissionCount;     // AbortMission
    unsigned int Reserved1;             // always 0
    unsigned int Reserved2;             // always 0
    unsigned int Reserved3;             // always 0
};

// ChatID: a chat identifier, passed by value.
// Low 16 bits = player/session ID, upper bits = flags/channel info.
struct ChatID {  // retail: CHAT_ID
    unsigned int ID;

    ChatID() : ID(0) {}
    ChatID(unsigned int inID) : ID(inID) {}
    unsigned short GetPlayerID() const { return (unsigned short)(ID & 0xFFFF); }
};

// DamageEntry is defined in DamageList.h.
