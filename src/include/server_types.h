// Parameter structures and enums of the IServer interface: login info, fire-weapon, activate,
// set-target, trade-lane, cargo and goods records, object and collision updates, CHARACTER_ID,
// CHAT_ID, ServerStats and the result codes.
//
// Shared by Server.dll, rpclocal.dll and freelancer.exe.
// RetailVector is the VC6 vector layout that some unmigrated records still use.
//
// Retail: Server.dll, the IServer interface.

#pragma once

#include "common_pubai.h"
#include "common_physys.h"   // Quaternion (SSPObjUpdateInfo::Orientation)

#include <cfloat>
#include <cstring>
#include <list>
#include <vector>

// ---------------------------------------------------------------------------
// Legacy representation retained by unmigrated records and rpclocal's internal
// packet storage: allocator padding followed by three pointers. New public
// owning payloads, including XFireWeaponInfo and XTractorObjects, use std::vector.
// ---------------------------------------------------------------------------
template<typename T>
struct RetailVector {
    // +0x00: the VC6 vector's allocator<T> member, an empty class: one byte, then three
    // alignment bytes. Retail's FIREWEAPON / TRACTOROBJECTS packet ctors (rpclocal) store
    // this one byte; nothing reads it.
    unsigned char m_AllocPad;
    unsigned char Pad_0x01[3]; // +0x01
    T* m_Begin;                // +0x04  _First
    T* m_End;                  // +0x08  _Last
    T* m_Cap;                  // +0x0c  _End

    unsigned int Count() const {
        return m_Begin != nullptr ? (unsigned int)(m_End - m_Begin) : 0;
    }
};
static_assert(sizeof(RetailVector<unsigned int>) == 0x10, "FRetailVector: VC6 vector, 0x10 bytes");

// ---------------------------------------------------------------------------
// SStartupInfo — 0x214 bytes. Layout from Server.dll IServerImpl::Startup (0x64b70: PlayerDB
// ::init, LoadLibrary(modulePath), DataConfig::startup(IniPath), IClient slot 10) and
// rpclocal's IServerImpl::Startup (0x06d8f1e0), which strncpy's the first 0x104 bytes.
// ---------------------------------------------------------------------------
#pragma pack(push, 1)
struct StartupInfo {  // retail: SStartupInfo
    // +0x000: path of the module that owns GetClientInterface (the caller's own
    //         module; rpclocal overwrites this with its own path before forwarding).
    char modulePath[0x104];

    // +0x104: path of freelancer.ini (DataConfig::startup / initial_world reader).
    char iniPath[0x104];

    // +0x208: max player count (PlayerDB::init, IClient slot 10 arg 0).
    unsigned int maxPlayers;

    // +0x20c: the DirectPlay host port. Forwarded to IClient slot 10; RemoteClient passes it
    //         to CDPServer::BeginHosting, which adds it as the address's "port" component
    //         when non-zero. FLServer's -P switch sets it.
    unsigned int port;

    // +0x210: players may damage other players. Stored in g_AllowPvp by FUN_06cfffd0; the
    //         damage paths drop player-on-player hits while it is 0. FLServer: "Allow
    //         Players to Harm Other Players"; single player sets 1.
    unsigned char allowPvp;

    // +0x211: new accounts may be created (PlayerDB::init -> PlayerDB+0x0c, which gates
    //         account creation at login). FLServer: "Allow New Players"; single player 1.
    unsigned char allowNewPlayers;

    // +0x212..0x213: padding
    unsigned char Pad_0x212[2];
};
#pragma pack(pop)

static_assert(sizeof(StartupInfo) == 0x214, "SStartupInfo size mismatch");

// SLoginInfo — passed to IServer::Login and PlayerDB::login; 0xC8 bytes. The flag at +0xC0
// is checked in load_user_data before create_account.
#pragma pack(push, 1)
struct LoginInfo {  // retail: SLoginInfo
    // rpclocal's IServerImpl::Login (0x06d8cc70) copies a wide string from +0x00 and one
    // from +0xA0, then reads +0xC0; the receiver caps them at 0x28 and 0x10 characters.
    wchar_t accountName[40];    // +0x00: account/character name (wide), 0x50 bytes
    // +0x50: not written by rpclocal's Login sender (0x06d8cc70, which copies only +0x00,
    // +0xA0 and +0xC0); no reader identified.
    unsigned char Field_0x50[0x50]; // +0x50: never written by the client (CLoginMgr::Login 005aa510 leaves it
                                    // uninitialised) nor copied by rpclocal
    // +0xA0: the second wide string; only its 16-character width is confirmed (the name is
    // the port's).
    wchar_t password[16];     // +0xA0: second wide string, 0x20 bytes
    unsigned int createFlag;    // +0xC0: nonzero = allow account creation
    unsigned int Pad_C4;        // +0xC4: padding
};
#pragma pack(pop)
static_assert(sizeof(LoginInfo) == 0xC8, "SLoginInfo size mismatch");

// ===========================================================================
// IServer payload structures.
//
// Each layout is read off both the rpclocal.dll serializer (writes the fields into a
// CDAPacket from +0x20 on) and the Server.dll consumer. A static_assert is present only
// where the total size is proven. Fields whose semantics are not proven keep a Field_0xNN
// name and a TODO; their primitive type is proven.
// ===========================================================================

// XFireWeaponInfo — retail 0x20 bytes. Slot 0.
// Retail +0x10 is a VC6 std::vector<unsigned short> owned by the record; the port holds a
// modern std::vector (no retail ABI here), so no size assert. Retail inlines the special
// members everywhere: the ctor sets ObjectId 0, TargetPos to FLT_MAX x3 and an empty
// vector; copy is a deep element copy; the dtor frees the vector -- what the implicit
// members do.
struct FireWeaponInfo {  // retail: XFireWeaponInfo
    FireWeaponInfo()
        : objectID(0)
    {
        targetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
    }

    unsigned int objectID;                     // +0x00
    Vector targetPos;                          // +0x04  3 floats (rpclocal FUN_06d8f510)
    std::vector<unsigned short> hardpoints;    // +0x10  element stride 2 ((last-first) >> 1)
};

// XActivateEquip — 8 bytes. Slot 1.
struct ActivateEquipInfo {  // retail: XActivateEquip
    unsigned int objectID;   // +0x00
    unsigned short equipID;  // +0x04
    bool activate;          // +0x06
    unsigned char Pad_0x07;  // +0x07
};
static_assert(sizeof(ActivateEquipInfo) == 0x8, "ActivateEquipInfo sizeof 0x8");

// XActivateCruise — 8 bytes. Slot 2.
struct ActivateCruiseInfo {  // retail: XActivateCruise
    unsigned int objectID;      // +0x00
    bool activate;             // +0x04
    unsigned char disruptCruise; // +0x05  2nd arg of IObjAffect::slot_50 (ToggleCruise)
    unsigned char Pad_0x06[2];  // +0x06
};
static_assert(sizeof(ActivateCruiseInfo) == 0x8, "ActivateCruiseInfo sizeof 0x8");

// XActivateThrusters — 8 bytes. Slot 3.
struct ActivateThrustersInfo {  // retail: XActivateThrusters
    unsigned int objectID;      // +0x00
    bool activate;             // +0x04
    unsigned char Pad_0x05[3];  // +0x05
};
static_assert(sizeof(ActivateThrustersInfo) == 0x8, "ActivateThrustersInfo sizeof 0x8");

// XSetTarget — 0x10 bytes. Slot 4.
struct SetTargetInfo {  // retail: XSetTarget
    unsigned int objectID;          // +0x00
    unsigned short subObjID;        // +0x04  compared against the SUBOBJ_ID_NONE export
    unsigned short Pad_0x06;        // +0x06
    unsigned int targetObjectID;    // +0x08
    unsigned short targetSubObjID;  // +0x0c
    unsigned short Pad_0x0e;        // +0x0e
};
static_assert(sizeof(SetTargetInfo) == 0x10, "SetTargetInfo sizeof 0x10");

// XTractorObjects — IServer slot 5. Retail's VC6 vector at +0x08 owns its ids; the port
// uses a modern std::vector.
struct TractorObjectsInfo {  // retail: XTractorObjects
    unsigned int objectID;                  // +0x00
    unsigned short tractorEquipID;          // +0x04
    unsigned short Pad_0x06;                // +0x06
    std::vector<unsigned int> targetIDs;
};

// XGoTradelane — 0x10 bytes. Slot 6.
struct GoTradelaneInfo {  // retail: XGoTradelane
    unsigned int objectID;        // +0x00  compared against the player's ship id (player+0x3e4)
    unsigned int tradelaneRing1;  // +0x04
    unsigned int tradelaneRing2;  // +0x08
    // One byte, Server.dll FUN_06d0df40's 5th argument: copied unread into the type-4 message
    // it hands the other ships' IBehaviorManager and into the IClient +0x18 notification to
    // the observing players. Nothing in Server.dll tests it; the name is the port's.
    bool midLane;              // +0x0c
    unsigned char Pad_0x0d[3];    // +0x0d
};
static_assert(sizeof(GoTradelaneInfo) == 0x10, "GoTradelaneInfo sizeof 0x10");

// XJettisonCargo — 0x0c bytes. Slot 8.
struct JettisonCargoInfo {  // retail: XJettisonCargo
    unsigned int objectID;    // +0x00
    unsigned short itemID;    // +0x04
    unsigned short Pad_0x06;  // +0x06
    unsigned int count;       // +0x08
};
static_assert(sizeof(JettisonCargoInfo) == 0xc, "JettisonCargoInfo sizeof 0xc");

// SSPUseItem — 8 bytes. Slot 56.
struct SPUseItem {  // retail: SSPUseItem
    unsigned int objectID;   // +0x00
    unsigned short itemID;   // +0x04
    unsigned short count;    // +0x06
};
static_assert(sizeof(SPUseItem) == 0x8, "SSPUseItem sizeof 0x8");

// SGFGoodBuyInfo — 0x10 bytes (rpclocal 0x06d8d5a0, Server 0x06d17bb0, ClientMarketRequestBuy).
struct GFGoodBuyInfo {  // retail: SGFGoodBuyInfo
    unsigned int baseID;   // +0x00
    unsigned int null04;   // +0x04  always 0 from client
    unsigned int goodID;   // +0x08
    unsigned int count;    // +0x0c
};
static_assert(sizeof(GFGoodBuyInfo) == 0x10, "SGFGoodBuyInfo sizeof 0x10");

// SGFGoodSellInfo — size unproven. Three dwords are serialized (rpclocal 0x06d8d600 /
// Server 0x06d17bf0 / ClientMarketRequestSell); no reader touches past +0x08.
struct GFGoodSellInfo {  // retail: SGFGoodSellInfo
    unsigned int baseID;   // +0x00
    unsigned int goodID;   // +0x04
    unsigned int count;    // +0x08
};

// SGFGoodVaporizedInfo — as SGFGoodSellInfo (rpclocal 0x06d8d650 / Server 0x06d17c30).
// Size not proven.
// Server.dll copies the three dwords unread, with the session id, into controller message
// 0x1e (GFGoodVaporized); no reader of them identified.
struct GFGoodVaporizedInfo {  // retail: SGFGoodVaporizedInfo
    unsigned int Field_0x00; // +0x00 relayed unread into controller message 0x1e; no client sender of IServer slot 42
                             // found
    unsigned int Field_0x04; // +0x04 relayed unread into controller message 0x1e; no client sender of IServer slot 42
                             // found
    unsigned int Field_0x08; // +0x08 relayed unread into controller message 0x1e; no client sender of IServer slot 42
                             // found
};

// SSPObjUpdateInfo — 0x30 bytes. Slot 52.
struct SPObjUpdateInfo {  // retail: SSPObjUpdateInfo
    unsigned int objectID;       // +0x00
    Quaternion orientation;      // +0x04  4 floats (rpclocal FUN_06d8f4f0)
    Vector position;             // +0x14  3 floats (rpclocal FUN_06d8f510)
    double timestamp;            // +0x20  read as an 8-byte double, narrowed to float on the wire
    unsigned int throttleBits;   // +0x28  throttle float bits (serialized to packet+0x48)
    unsigned char state;         // +0x2c  ship state/behavior byte (serialized to packet+0x20)
    unsigned char Pad_0x2d[3];   // +0x2d
};
static_assert(sizeof(SPObjUpdateInfo) == 0x30, "SSPObjUpdateInfo sizeof 0x30");

// SSPMunitionCollisionInfo — 0x1c bytes. Slot 53. Semantics from the consumer, Server.dll
// StarSystem::MunitionCollision (FUN_06d0d500); the hit position stays raw float bits
// because rpclocal's wire marshalling copies dwords.
struct SPMunitionCollisionInfo {  // retail: SSPMunitionCollisionInfo
    unsigned int projectileArchID; // +0x00  munition archetype id (Archetype::GetEquipment)
    unsigned int attackerID;       // +0x04  shooter object id (MunitionImpact::ShooterId, DamageList inflictor)
    unsigned int objectID;         // +0x08  Server.dll looks the object up by THIS field
    unsigned short subObjID;       // +0x0c  sub-object hit (MunitionImpact +0x08)
    unsigned short Pad_0x0e;       // +0x0e
    unsigned int hitPosX;          // +0x10  hit position x (float bits, MunitionImpact +0x0c)
    unsigned int hitPosY;          // +0x14  hit position y (float bits)
    unsigned int hitPosZ;          // +0x18  hit position z (float bits)
};
static_assert(sizeof(SPMunitionCollisionInfo) == 0x1c, "SSPMunitionCollisionInfo sizeof 0x1c");

// SSPObjCollisionInfo — 0x14 bytes. Slot 55.
struct SPObjCollisionInfo {  // retail: SSPObjCollisionInfo
    unsigned int targetObjectID;    // +0x00
    unsigned short targetSubObjID;  // +0x04
    unsigned short Pad_0x06;        // +0x06
    unsigned int objectID;          // +0x08  Server.dll looks the object up by THIS field
    unsigned short subObjID;        // +0x0c
    unsigned short Pad_0x0e;        // +0x0e
    unsigned int damageBits;        // +0x10  collision damage float bits (CollisionDamageInfo::Damage; packet+0x30)
};
static_assert(sizeof(SPObjCollisionInfo) == 0x14, "SSPObjCollisionInfo sizeof 0x14");

// SSPBadLandsObjCollisionInfo — 0x0c bytes. Slot 54.
struct SPBadLandsObjCollisionInfo {  // retail: SSPBadLandsObjCollisionInfo
    // +0x00: StarSystem::BadlandsCollision (FUN_06d0d6e0) passes it as the killer of
    // destroy(1, Id) on the object; the name is the port's.
    unsigned int badLandsObjID;
    unsigned int objectID;      // +0x04  the object destroyed (FindObject)
    unsigned short subObjID;  // +0x08  serialized by rpclocal; Server.dll does not read it
    unsigned short Pad_0x0a;    // +0x0a
};
static_assert(sizeof(SPBadLandsObjCollisionInfo) == 0xc, "SSPBadLandsObjCollisionInfo sizeof 0xc");

// CollisionGroupDesc — 8 bytes ({ushort Id; ushort Pad; float Health}); ReqCollisionGroups
// takes a std::list of them. Defined once, in common_archetype.h.
struct CollisionGroupDesc;

// The status byte PlayerDB::login returns and IServerImpl::Login sends in
// FLPACKET_SERVER_LOGINRESPONSE (SendServerLoginResponse's Status); the client's LoginMgr
// keeps it. The others the login path produces (2, 6) are not named.
enum LoginStatus : unsigned char
{
    LOGIN_BANNED = 0,           // PlayerData::LoginAccount: the account is banned (FUN_06d48e80)
    LOGIN_ALREADY_LOGGED_IN = 1,  // PlayerDB::login: the account name is already in a slot
    LOGIN_ACCEPTED = 3,
    LOGIN_ACCOUNT_LOCKED = 7,    // PlayerData::LoginAccount: CAccount::m_Locked
};

// InvincibilityReason — SPRequestInvincibility's 3rd argument. rpclocal writes it as one
// byte; the ABI passes a dword. Server.dll's SPRequestInvincibility (0x11380) honours
// turning it on for 2 (the ship is in a dockable solar's dock queue: the client sends it while
// a docking is pending) and 5 (the client's script / static camera scenes) only. The other
// values are unrecovered. The fixed underlying type admits every byte value decoded from the
// wire.
enum InvincibilityReason : int {
    INVINCIBILITY_DOCKING = 2,
    INVINCIBILITY_CAMERA = 5,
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

// XSetManeuver — 0x0c bytes. HUD_Maneuvers::RequestManeuver fills
// {shipFrom (watched player ship), ObjectId (target), Flag (behavior id)}.
struct SetManeuverInfo {  // retail: XSetManeuver
    unsigned int shipFrom;    // +0x00  player ship id (packet+0x20)
    unsigned int objectID;    // +0x04  target object id (FUN_06d006c0)
    unsigned int flag;        // +0x08  behavior/maneuver id (packet+0x28)
};
static_assert(sizeof(SetManeuverInfo) == 0xc, "SetManeuverInfo sizeof 0xc");

// ---------------------------------------------------------------------------
// CDAPacket — the RPC packet base, 0x20 bytes, defined in src/include/rpc_packet.h. The
// IServer / IClient interfaces only pass pointers to it. Registry:
// src/rpclocal/rpc_packet_registry.cpp (protocol: docs/re/rpclocal.md).
// A class in retail (`PAV` in ?PushToServer@IServerImpl@@UAEXPAVCDAPacket@@@Z).
// ---------------------------------------------------------------------------
class CDAPacket;

// Defined in common_goods.h; EquipDescList is a class in retail.
class EquipDescList;
struct EquipDesc;

// CHARACTER_ID — a 0x200-byte NUL-terminated, case-insensitive character/account identifier
// (freelancer.exe FUN_005aa9c0 places flag bytes right after it at +0x200). Retail Common.dll
// exports exactly seven members (no dtor, copy ctor or operator>):
//   ctor 0x1030 (writes Buffer[0] = 0), is_valid 0x1040 (Buffer[0] != 0), invalidate 0x1050,
//   operator= 0xce720 (strcpy), operator< / == / != 0xce740 / 0xce760 / 0xce780 (stricmp).
// Server.dll imports operator= by name, so all seven are COMMON_API and defined out of line
// in src/Common/common_id.cpp.
struct CharacterID {  // retail: CHARACTER_ID
    char m_Buffer[0x200];

    // Deviation: retail only zeroes Buffer[0]; the port zeroes the whole buffer.
    COMMON_API CharacterID();

    COMMON_API bool IsValid() const;  // retail: is_valid
    COMMON_API void Invalidate();  // retail: invalidate

    // Retail returns a const reference.
    COMMON_API CharacterID const& operator=(CharacterID const& other);
};

static_assert(sizeof(CharacterID) == 0x200, "CharacterID must match the retail 512-byte buffer");

COMMON_API bool operator<(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator==(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator!=(CharacterID const& lhs, CharacterID const& rhs);

// ---------------------------------------------------------------------------
// SCreateCharacterInfo — CreateNewCharacter's first argument; size unproven.
//   +0x00  wide, NUL-terminated character name (rpclocal 0x06d8cdf0 wcsncpy's up to 0x40
//          characters; PlayerDB::create_new_character 0x06d53fd0 wcslen's it).
//   +0x30..+0x3f  four dwords, read individually by rpclocal's serializer.
// The dword read at +0x30 bounds Name to 24 characters, against rpclocal's wcsncpy count of
// 0x40 (safe only because of the terminator). TODO: the exact Name capacity is unproven, so
// there is no size assert. (The serialized payload is 0x90 bytes, the packet's size.)
// ---------------------------------------------------------------------------
struct CreateCharacterInfo {  // retail: SCreateCharacterInfo
    wchar_t name[24];         // +0x00 .. +0x2f
    // Server.dll FUN_06d4b790 looks each one up in NewChar::TheDB:
    unsigned int factionID;  // [Faction] nickname id -- slot 0, faction tree +0x04
    unsigned int baseID;  // home base id (a [Faction] `base`) -- slot 3, tree +0x40
    unsigned int packageID;  // [Package] nickname id -- slot 1, tree +0x18
    unsigned int pilotID;  // [Pilot] nickname id -- slot 2, tree +0x2c
};

// ServerStats — 0x2c bytes (11 dwords). GetServerStats copies Server.dll's global
// GServerStats (.data:06d8f998), overriding +0x00 with the active player count and
// +0x20..+0x28 with 0. rpclocal's body is a bare RET 4. Startup zero-fills it; the
// counters below are the only other writers.
struct ServerStats {
    unsigned int playerCount;           // +0x00: active player count (overridden)
    unsigned int loginSuccessCount;     // +0x04: Login, result 3
    unsigned int logoutCount;           // +0x08: PlayerDB::logout
    unsigned int loginFailCount;        // +0x0c: Login, other results
    // +0x10: multiplayer player-ship deaths, incremented by EqObj's destroy override
    // (FUN_06ce8080) for a player-owned object with destroy kind 1, after the 0x14
    // group-control broadcast.
    unsigned int playerDeathCount;
    unsigned int Field_0x14;            // +0x14: only the Startup zero-fill writes it
    unsigned int Field_0x18;            // +0x18: only the Startup zero-fill writes it
    unsigned int abortMissionCount;     // +0x1c: AbortMission
    unsigned int Reserved1;             // +0x20: always 0
    unsigned int Reserved2;             // +0x24: always 0
    unsigned int Reserved3;             // +0x28: always 0
};
static_assert(sizeof(ServerStats) == 0x2c, "ServerStats sizeof 0x2c");

// CHAT_ID — 4-byte chat identifier, passed by value (?SubmitChat@IServerImpl@@UAEXUCHAT_ID@@...).
// Low 16 bits = player/session ID, upper bits = flags/channel info.
struct ChatID {  // retail: CHAT_ID
    unsigned int m_ID;

    ChatID() : m_ID(0) {}
    ChatID(unsigned int inID) : m_ID(inID) {}
    unsigned short GetPlayerID() const { return (unsigned short)(m_ID & 0xFFFF); }
};

// DamageEntry is defined in common_misc.h.
