// The argument structures that Server.dll hands to the IClient methods.
//
// The structures here are what IClient's struct arguments refer to. Server.dll builds them on
// its stack and rpclocal.dll's senders read them field by field, so each is declared once,
// here.
//
// Retail: rpclocal.dll.

#pragma once

#include "Common/Reputation.h"

// ---------------------------------------------------------------------------
// IClient::SendServerSetReputation, FLPACKET_SERVER_SETREPUTATION (channel 2, opcode 0x29).
//
// Server.dll's IServerImpl::CharacterSelect builds it on its stack: zeroes, VibeHandle = the
// player's rep vibe, Relations = operator new(Reputation::GroupCount() * 8), then
// Reputation::Vibe::Get with VibeHandle and the other fields as its out-params, and a wcscpy
// of the name into DisplayName.
//
// rpclocal's sender serializes VibeHandle, Attitude and Affiliation; Rank is filled by Get and
// read by nothing. CharacterSelect never writes Attitude, so it ships whatever its stack held
// there.
// ---------------------------------------------------------------------------
struct ServerSetReputationInfo {
    int VibeHandle;
    float Attitude;                         // Reputation::Vibe::AttitudeTowards out-param
    unsigned int Affiliation;                // Reputation::Vibe::Get out-param 2
    unsigned int Rank;                // Get out-param 3 -- never reaches the wire
    ::Reputation::Relation* Relations;      // Get out-param 5
    unsigned char RelationCount;            // Get out-param 4 (a byte on both sides)
    unsigned char Pad_0x15[3];
    FmtStr NameA;                           // Get out-param 6
    FmtStr NameB;                           // Get out-param 7
    wchar_t DisplayName[24];                // Get out-param 8, wcscpy'd in by the caller
};

// ---------------------------------------------------------------------------
// IClient::SendServerCharSelectVerified, FLPACKET_SERVER_CHARSELECTVERIFIED (channel 2,
// opcode 0x08).
//
// IServerImpl::CharacterSelect builds it: +0x00 = the SETREPUTATION struct's vibe handle,
// +0x08 = the server clock. +0x04 is never written. rpclocal's sender reads dwords 0, 2 and 3
// (PayloadChannel2.cpp, MarshalCharSelectVerified).
// ---------------------------------------------------------------------------
struct ServerCharSelectVerifiedInfo {
    int VibeHandle;                         // +0x00
    unsigned int Unused_0x04;               // +0x04  not written by the sender's caller
    double ServerTime;                      // +0x08
};
static_assert(sizeof(ServerCharSelectVerifiedInfo) == 0x10,
              "CHARSELECTVERIFIED argument struct 0x10");

// ---------------------------------------------------------------------------
// IClient::SendServerActivateObject, FLPACKET_SERVER_ACTIVATEOBJECT (channel 2, opcode 0x0a).
//
// The argument is the wire payload: rpclocal's sender copies the three fields into the packet
// and its receiver rebuilds them. Server.dll's StarSystem::AddPlayer builds one per set entry
// of CObject::GetActivateState in its multiplayer solar walk: {object id, 1, entry index}.
// ---------------------------------------------------------------------------
struct PayloadServerActivateObject {
    unsigned int ObjectID;
    unsigned char Activate;
    unsigned char Pad_0x05[3];
    unsigned int ActivateParam;    // index into CObject::GetActivateState's vector
};

// ---------------------------------------------------------------------------
// IClient::SendServerSystemSwitchIn, FLPACKET_SERVER_SYSTEM_SWITCH_IN (channel 2, opcode
// 0x22). The sender writes the fields in struct order; the receiver copies all nine dwords
// into a file-static block and passes its address.
//
// Its only builder is Server.dll's StarSystem::ArriveShip: the ship's id, the jump object's
// GetTypeBits() (0 when there is none), *Pos, and MatrixToQuaternion(*Orient).
// ---------------------------------------------------------------------------
struct PayloadServerSystemSwitchIn {
    unsigned int ShipID;     // object id
    unsigned int JumpObjTypeBits;     // jump object type bits
    Vector Position;
    Quaternion Orientation;
};

// ---------------------------------------------------------------------------
// IClient::SendServerItemTractored, FLPACKET_SERVER_ITEMTRACTORED (channel 2, opcode 0x38).
// The sender and the receiver copy it straight. Server.dll's only builder is
// StarSystem::TractorLoot; UnitsTaken is the low word of the count.
// ---------------------------------------------------------------------------
struct PayloadServerItemTractored {
    unsigned int LootID;     // +0x00  loot object id
    unsigned int ShipID;     // +0x04  tractoring ship id
    unsigned short TractorEquipID;   // +0x08  tractor equipment id
    unsigned short UnitsTaken;   // +0x0a  units taken
};
static_assert(sizeof(PayloadServerItemTractored) == 0x0c, "ITEMTRACTORED payload 0x0c");

// ---------------------------------------------------------------------------
// IClient::SendServerUseItem, FLPACKET_SERVER_USE_ITEM (channel 2, opcode 0x51). The sender and
// the receiver copy it straight. Server.dll's only builder is StarSystem::UseItem; Count is the
// low word.
// ---------------------------------------------------------------------------
struct PayloadServerUseItem {
    unsigned int ObjectID;     // +0x00  object id
    unsigned short EquipID;   // +0x04  equipment id
    unsigned short Count;   // +0x06  count
};
static_assert(sizeof(PayloadServerUseItem) == 0x08, "USE_ITEM payload 0x08");

// ---------------------------------------------------------------------------
// IClient::SendServerLaunch, FLPACKET_SERVER_LAUNCH (channel 2, opcode 0x07): the argument
// struct. rpclocal's sender reorders it into PayloadServerLaunch (Payloads.h) and the
// receiver puts every dword back. Server.dll's IServerImpl::PlayerLaunch builds it: the ship
// id, the object launched from and its LaunchPos index (Server_GetLaunchPosition's outputs, -1
// without one), the request's orientation as is, and the launch position minus the rotated
// HpMount offset.
// ---------------------------------------------------------------------------
struct ServerLaunchInfo {
    unsigned int ShipID;        // ship id
    unsigned int LaunchObjID;   // launch object id
    unsigned int LaunchPosIndex; // LaunchPos index (-1: none)
    Quaternion Orientation;
    Vector Position;
};

// ---------------------------------------------------------------------------
// IClient::SendCommonUpdateObject, FLPACKET_COMMON_UPDATEOBJECT (channel 1, opcode 0x01). The
// argument struct; the wire payload PayloadCommonUpdateObject (rpclocal) holds the same fields
// in another order. Server.dll's only builder is StarSystem::SPObjUpdate, copying the player's
// SPObjUpdateInfo: Timestamp is its double timestamp narrowed to float, Throttle a raw bit
// copy of its throttle (the wire and the client read it as a float), State its state byte.
// ---------------------------------------------------------------------------
struct CommonUpdateObjectInfo {
    unsigned int ObjectID;
    Quaternion Orientation;
    Vector Position;
    float Timestamp;            // timestamp
    float Throttle;             // SPObjUpdateInfo's throttle bits, bit copy
    unsigned char State;        // SPObjUpdateInfo::State (the ship's BehaviorIndex)
    unsigned char Pad_0x29[3];
};

// ---------------------------------------------------------------------------
// IClient::SendServerSetDirective, FLPACKET_SERVER_SETDIRECTIVE (channel 2, opcode 0x4e).
//
// The argument is the wire payload: rpclocal's sender writes the same offsets and its
// receiver copies 0x25 dwords from the packet. Server.dll's pub::AI::SubmitDirective fills
// one when the target ship belongs to a player and calls
// SendServerSetDirective(&OwnerPlayer, &Info).
//
// Default construction is inlined at every one of SubmitDirective's six case entries (rpclocal
// has it as a function): +0x18 = -1, +0x40 = 3, every other field 0, +0x00 unseeded.
// +0x00 is the directive kind SubmitDirective stores last, and each kind fills only its own
// fields from the op (the op offsets are PubAI.h's):
//   0 CDirectiveCancelOp  nothing
//   1 CDirectiveDelayOp   +0x0c = op+0x0c
//   2 CDirectiveDockOp    +0x10 = op+0x0c, +0x14 = op+0x10, byte +0x08 = op+0x14,
//                         +0x18 = op+0x18, +0x1c = op+0x1c, +0x20 = op+0x20, +0x24 = op+0x24
//   3 CDirectiveFollowOp  +0x28 = op+0x0c, +0x2c = op+0x10, +0x30 = op+0x14..0x1c,
//                         +0x3c = op+0x20
//   4 CDirectiveGotoOp    +0x40 = op+0x0c, +0x44 = op+0x10..0x18, +0x50 = op+0x1c,
//                         +0x54/+0x60/+0x6c/+0x78 = op+0x20/+0x2c/+0x38/+0x44 (3 dwords each),
//                         +0x84 = op+0x50, +0x88 = op+0x54, bytes +0x8c..+0x8f = op+0x58..0x5b,
//                         +0x1c = op+0x5c, +0x20 = op+0x60, +0x24 = op+0x64, byte +0x90 = op+0x6c
//   5 CDirectiveIdleOp    nothing
// The types below are the ones those source fields carry. The four 3-dword blocks at +0x54..
// +0x78 are seeded by Server's 3-dword setter and filled from twelve uint32 CDirectiveGotoOp
// fields whose meaning is not known, so they stay three dwords.
// ---------------------------------------------------------------------------
// The three dwords are one point (a vector) in use, declared as dwords because every copy in and
// out of them (PubAI.cpp, IClientS.cpp, the codecs) moves them from or to the
// uint32 fields of CDirectiveGotoOp unchanged; as floats those copies would turn into float
// moves and conversions.
struct RPCDirectiveBlock {
    unsigned int XBits;             // +0x00  spline control point x (float bits)
    unsigned int YBits;             // +0x04  spline control point y (float bits)
    unsigned int ZBits;             // +0x08  spline control point z (float bits)
};
static_assert(sizeof(RPCDirectiveBlock) == 0x0c, "FUN_06d8f510 moves exactly three dwords");

// The values of PayloadServerSetDirective::DirectiveKind.
enum ServerDirectiveKind {
    DIRECTIVE_KIND_CANCEL = 0,
    DIRECTIVE_KIND_DELAY = 1,
    DIRECTIVE_KIND_DOCK = 2,
    DIRECTIVE_KIND_FOLLOW = 3,
    DIRECTIVE_KIND_GOTO = 4,
    DIRECTIVE_KIND_IDLE = 5,
};

struct PayloadServerSetDirective {
    unsigned int DirectiveKind;        // +0x00  ServerDirectiveKind (see above); never seeded
    // +0x04  0 from the ctor seed (SubmitDirective never sets it); the client receiver never
    // reads it
    unsigned int Field_0x04;
    unsigned char DockApproachCleared;       // +0x08  a byte on both sides; dock op+0x14
    unsigned char Pad_0x09[3];      // +0x09  the original leaves these three bytes untouched
    float DelaySeconds;               // +0x0c  delay op+0x0c (DelaySeconds)
    unsigned int DockObjectID;        // +0x10  dock op+0x0c (DockObjectID)
    int DockSecondaryObjectID;                 // +0x14  dock op+0x10
    int DockPortIndex;                 // +0x18  ctor seed -1; dock op+0x18 (DockPortIndex)
    unsigned int ProxTargetID;        // +0x1c  dock op+0x1c / goto op+0x5c
    float ProxNearDist;               // +0x20  dock op+0x20 / goto op+0x60
    float ProxFarDist;               // +0x24  dock op+0x24 / goto op+0x64
    unsigned int FollowTargetID;        // +0x28  follow op+0x0c (TargetID)
    float FollowDistance;               // +0x2c  follow op+0x10 (FollowDistance)
    Vector FollowOffset;              // +0x30  follow op+0x14..0x1c
    float FollowEngageRange;        // +0x3c  follow op+0x20 (EngageRange)
    int GotoMode;                 // +0x40  GotoKind, ctor seed GOTO_KIND_NONE; goto op+0x0c
    Vector GotoDestination;              // +0x44  goto op+0x10 (Destination)
    int GotoTargetID;                 // +0x50  goto op+0x1c
    RPCDirectiveBlock SplineP1;  // +0x54  goto op+0x20..0x28
    RPCDirectiveBlock SplineP2;  // +0x60  goto op+0x2c..0x34
    RPCDirectiveBlock SplineP0;  // +0x6c  goto op+0x38..0x40
    RPCDirectiveBlock SplineP3;  // +0x78  goto op+0x44..0x4c
    float GotoRange;               // +0x84  goto op+0x50
    float GotoSpeed;               // +0x88  goto op+0x54
    unsigned char GotoFlyThrough;  // +0x8c  goto op+0x58 (FlyThrough)
    // +0x8d  goto op+0x59: relayed into the client's CDirectiveGotoOp, where no common.dll
    // code reads it
    unsigned char Field_0x8d;
    unsigned char GotoCruise;       // +0x8e  goto op+0x5a
    unsigned char GotoNoCruise;       // +0x8f  goto op+0x5b
    unsigned char GotoDisableAvoidance; // +0x90  goto op+0x6c (DisableAvoidance)
    unsigned char Pad_0x91[3];      // +0x91  copied along by the receiver's dword copy
};
static_assert(offsetof(PayloadServerSetDirective, FollowOffset) == 0x30, "SETDIRECTIVE +0x30");
static_assert(offsetof(PayloadServerSetDirective, GotoDestination) == 0x44, "SETDIRECTIVE +0x44");
static_assert(offsetof(PayloadServerSetDirective, SplineP3) == 0x78, "SETDIRECTIVE +0x78");
static_assert(offsetof(PayloadServerSetDirective, GotoDisableAvoidance) == 0x90, "SETDIRECTIVE +0x90");
static_assert(sizeof(PayloadServerSetDirective) == 0x94, "SETDIRECTIVE payload 0x94");

// ---------------------------------------------------------------------------
// IClient::SendServerSetMissionMessage, FLPACKET_SERVER_SET_MISSION_MESSAGE (channel 2,
// opcode 0x45).
//
// The original's own name (Server.dll exports CPlayerGroup::SetMissionMessage taking it).
// pub::Player::DisplayMissionMessage builds it: the FmtStr default-constructed inline then
// assigned from the caller's text, Type = the MissionMessageType. rpclocal's sender flattens
// Text and ships Type; rpclocal keeps its own spelling through the typedef below.
// ---------------------------------------------------------------------------
struct SetMissionMessageInfo {  // retail: CSetMissionMessage
    FmtStr Text;
    unsigned int Type;              // MissionMessageType
};
typedef SetMissionMessageInfo ServerSetMissionMessageInfo;

// ---------------------------------------------------------------------------
// IClient::SendServerReplaceMissionObjective, FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
// (channel 2, opcode 0x34).
//
// pub::Player::ReplaceMissionObjective builds it: *MissionId, the objective's Description,
// its Type and the third argument as a byte. rpclocal's sender ships MissionID,
// ObjectiveIndex and the flattened Text; it never reads ObjectiveType.
// ---------------------------------------------------------------------------
struct ServerReplaceMissionObjectiveInfo {
    unsigned int MissionID;        // mission id
    FmtStr Text;                    // MissionObjective::Description
    unsigned int ObjectiveType;     // MissionObjective::Type (Server writes it, rpclocal never reads it)
    unsigned char ObjectiveIndex;            // ReplaceMissionObjective's third argument, as a byte
    unsigned char Pad_0x21[3];
};

// ---------------------------------------------------------------------------
// IClient::SendServerSetMissionObjectiveState, FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
// (channel 2, opcode 0x33).
//
// pub::Player::SetMissionObjectiveState builds it: *MissionId, the third argument truncated
// to a byte, the fourth argument. rpclocal's sender reads the dword, the byte and the low
// word of State.
// ---------------------------------------------------------------------------
struct ServerMissionObjectiveStateInfo {
    unsigned int MissionID;    // mission id
    unsigned char ObjectiveIndex;   // objective index (third argument, as a byte)
    unsigned char Pad_0x05[3];
    unsigned int State;    // the fourth argument; receiver zero-extends the word
};

// ---------------------------------------------------------------------------
// IClient::SendServerBurnFuse, FLPACKET_SERVER_BURNFUSE (channel 2, opcode 0x41).
//
// EqObj::LightFuse builds it: the igniting source id, the object's own id, the fuse's
// IDString value, the sub-object, the ignition time, the lifetime and Lit = 1;
// EqObj::UnlightFuse builds the same with Lit = 0. StarSystem reads ObjectID for its
// visibility test and hands the record to IClient::SendServerBurnFuse; rpclocal's sender
// (MarshalBurnFuse) copies every field up to Lit.
// ---------------------------------------------------------------------------
struct ServerBurnFuseInfo {
    unsigned int SourceID;
    unsigned int ObjectID;
    unsigned int FuseID;        // IDString value
    unsigned short SubObjID;
    unsigned short Pad_0x0e;
    float AtT;
    float Lifetime;
    unsigned char Lit;
    unsigned char Pad_0x19[3];
};

// ---------------------------------------------------------------------------
// IClient::SendServerSetMissionObjectives, FLPACKET_SERVER_SETMISSIONOBJECTIVES (channel 2,
// opcode 0x35). The sender takes the client id by reference and reads every field of this
// record. Built by pub::Player::SetMissionObjectives, CPlayerGroup::SetMissionObjectives and,
// empty, CPlayerGroup::DelMember.
// ---------------------------------------------------------------------------
// The original's receiver rebuilds the element array with an array new (count in the first
// dword); here it is a plain array plus the struct's Count.
struct ServerMissionObjectiveEntry {
    FmtStr Text;
    unsigned int State;             // a BYTE on the wire, widened to a dword here
};

struct ServerSetMissionObjectivesInfo {
    unsigned int MissionID;                // +0x00
    ServerMissionObjectiveEntry* Entries;  // +0x04
    unsigned int Count;                     // +0x08
    FmtStr Title;                           // +0x0c
    FmtStr Description;                           // +0x24
    unsigned char MissionType;               // +0x3c
    unsigned char Pad_0x3d[3];              // +0x3d
};
static_assert(sizeof(ServerSetMissionObjectivesInfo) == 0x40,
              "SETMISSIONOBJECTIVES argument struct 0x40");

// ---------------------------------------------------------------------------
// IClient::SendServerRequestSpaceScript, FLPACKET_SERVER_REQUESTSPACESCRIPT (channel 2,
// opcode 0x32).
//
// Built by Server.dll's pub::SpaceObj::RequestSpaceScript: the object id, the name
// (SafeStrcpy, 0x104), the position and the camera mode; then sent to the client given as its
// fourth argument. rpclocal's sender reads the same fields; the client's handler reads
// CameraMode as 1 = keep the camera transform, 2 = identity orientation at the position.
// ---------------------------------------------------------------------------
// ServerRequestSpaceScriptInfo::CameraMode, as the client's handler reads it.
enum RequestSpaceScriptCameraMode : unsigned int
{
    REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM = 1,   // keep the camera transform
    REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY = 2,        // identity orientation at the position
};
// 0x104: Server.dll's SafeStrcpy bound and the rpclocal receiver's string local.
const unsigned int REQUEST_SPACE_SCRIPT_NAME_SIZE = 0x104;

struct ServerRequestSpaceScriptInfo {
    unsigned int ObjectID;                       // object id
    char Name[REQUEST_SPACE_SCRIPT_NAME_SIZE];         // script name
    unsigned int PosXBits;                       // position x (float bits)
    unsigned int PosYBits;                       // position y (float bits)
    unsigned int PosZBits;                       // position z (float bits)
    unsigned int CameraMode;                       // 1 or 2; see Payloads.h remap
};

// ---------------------------------------------------------------------------
// IClient::SendServerSetGroupFeelings, FLPACKET_SERVER_SETGROUPFEELINGS (channel 2, opcode
// 0x2b).
//
// rpclocal's receiver strncpy()s the name to Name and stores the relation array and its
// count (a byte); its sender reads the same three fields. freelancer.exe copies the name into
// a TString<16> and passes the relations to Reputation::Set.
// ---------------------------------------------------------------------------
struct ServerSetGroupFeelingsInfo {
    char Name[0x10];
    ::Reputation::Relation* Relations;
    unsigned char RelationCount;
    unsigned char Pad_0x15[3];
};

// ---------------------------------------------------------------------------
// IClient::SendServerSystemSwitchOut, FLPACKET_SERVER_SYSTEM_SWITCH_OUT (channel 2, opcode
// 0x21).
//
// rpclocal's sender copies the two dwords into the packet and its receiver spills them into a
// file-static pair. Server.dll's builder puts the object id at +0x00 and the destination at +0x04;
// freelancer.exe reads them as the ship and the gate. The payload is this struct as it
// stands.
// ---------------------------------------------------------------------------
struct ServerSystemSwitchOutInfo {
    unsigned int ShipID;        // +0x00
    unsigned int GateID;        // +0x04  the jump object the ship leaves through
};
static_assert(sizeof(ServerSystemSwitchOutInfo) == 0x08, "SYSTEM_SWITCH_OUT argument struct 0x08");

// ---------------------------------------------------------------------------
// IClient::SendServerLand, FLPACKET_SERVER_LAND (channel 2, opcode 0x0b).
//
// rpclocal's sender copies the three dwords into the packet in order. Server.dll's builder
// fills {object id, second argument, third argument}; freelancer.exe looks +0x00 up as the ship, +0x04 as the dock
// object (whose docking base it reads) and passes +0x08 on as the base id. The payload is
// this struct as it stands.
// ---------------------------------------------------------------------------
struct ServerLandInfo {
    unsigned int ShipID;        // +0x00
    unsigned int DockID;        // +0x04  the object docked with
    unsigned int BaseID;        // +0x08
};
static_assert(sizeof(ServerLandInfo) == 0x0c, "LAND argument struct 0x0c");

// ===========================================================================
// Argument structs Server.dll builds and freelancer.exe / RemoteClient.dll read. The ones
// whose layout is the wire payload keep their Payload* name; rpclocal's codecs use them
// for both.
// ===========================================================================

// ---------------------------------------------------------------------------
// IClient::SendServerDestroyObject, FLPACKET_SERVER_DESTROYOBJECT (channel 2, opcode 0x06).
// The sender reads the dword at +0x00 and the byte at +0x04 through its second argument; the
// receiver stores them in a file-static record and passes its address. The wire shape is
// PayloadServerDestroyObject (Payloads.h).
// ---------------------------------------------------------------------------
struct ServerDestroyObjectInfo {
    unsigned int ObjectID;      // +0x00
    unsigned char DestroyType;  // +0x04  0 = vanish / out-of-range, 1 = destroyed (explosion/death camera)
    unsigned char Pad_0x05[3];
};
static_assert(sizeof(ServerDestroyObjectInfo) == 0x08, "DESTROYOBJECT arg struct 0x08");

// ---------------------------------------------------------------------------
// IClient::SendServerRepairObject, FLPACKET_SERVER_REPAIROBJECT (channel 2, opcode 0x3c).
// The sender reads ObjectID, the word EquipID and Points; the receiver writes EquipID back as
// a word and leaves the padding after it untouched. The wire shape is
// PayloadServerRepairObject (Payloads.h).
// ---------------------------------------------------------------------------
struct ServerRepairObjectInfo {
    unsigned int ObjectID;
    unsigned short EquipID;
    unsigned short Pad_0x06;    // the receiver never writes this half
    unsigned int Points;
};

// ---------------------------------------------------------------------------
// IClient::SendServerCfgInterfaceNotification, FLPACKET_SERVER_CFGINTERFACENOTIFICATION
// (channel 2, opcode 0x47). The receiver normalises Enable to 0 or 1 before storing it. The
// argument is the wire payload. Server.dll's builder pub::Player::CfgInterfaceNotification
// writes an int into Param; freelancer.exe reads Param as float bits. Which type is meant is
// not known.
// ---------------------------------------------------------------------------
struct PayloadServerCfgInterfaceNotification {
    unsigned int NotifType;
    unsigned int Param;
    unsigned char Enable;
    unsigned char Pad_0x09[3];
};

// ---------------------------------------------------------------------------
// IClient::SendServerSetCamera, FLPACKET_SERVER_SET_CAMERA (channel 2, opcode 0x4b). Nine
// dwords copied straight through; the receiver moves the four of Orient as floats. The
// argument IS the wire payload. Server.dll's builder is pub::Player::SetCamera: Position =
// transform.Translation, Orient = CI3DMathEngine::MatrixToQuaternion(transform.Rotation) in
// (W,X,Y,Z) order, then fov and aspect; the field names below are that builder's.
// ---------------------------------------------------------------------------
struct PayloadServerSetCamera {
    Vector Position;
    Quaternion Orient;
    float Fov;
    float Aspect;
};

// ---------------------------------------------------------------------------
// IClient::SendServerAdjustAttitude, FLPACKET_SERVER_ADJUSTATTITUDE (channel 2, opcode 0x2a).
// The second field is a float on both sides. The argument IS the wire payload; no Server.dll
// caller.
// ---------------------------------------------------------------------------
struct PayloadServerAdjustAttitude {
    unsigned int VibeHandle;    // +0x00
    float Attitude;           // +0x04
};
static_assert(sizeof(PayloadServerAdjustAttitude) == 0x08, "ADJUSTATTITUDE payload 0x08");

// ---------------------------------------------------------------------------
// FLPACKET_SERVER_PLAYERLIST (channel 2, opcode 0x52): one opcode for the three
// IClient::SendServerPlayerList* methods, told apart by the Kind dword the packet carries
// (rpclocal's receiver compares it against 0, 1 and 2). Both packet constructors (rpclocal
// and RemoteClient) seed 3, which no receiver delivers. Shared by rpclocal
// (PayloadServerPlayerList) and RemoteClient / RemoteServer (CServerPlayerListPacket) so the
// senders and receivers cannot drift apart.
// ---------------------------------------------------------------------------
const unsigned int PLAYER_LIST_KIND_CLEAR = 0;   // SendServerPlayerListClear
const unsigned int PLAYER_LIST_KIND_ENTRY = 1;   // SendServerPlayerListAdd
const unsigned int PLAYER_LIST_KIND_DROP  = 2;   // SendServerPlayerListRemove
const unsigned int PLAYER_LIST_KIND_NONE  = 3;   // the constructors' seed

// FLPACKET_SERVER_LOADHINT: the receivers (rpclocal and RemoteServer) build a hint only for
// the CBaseHint::Kind that CCostumeHint's constructor seeds.
enum LoadHintKind : unsigned int
{
    LOAD_HINT_KIND_COSTUME = 1,
};

// The record StarSystem::SendMineExplosion fans out and Observer::SendMineExplosion hands to
// IClient::SendServerExplodeAsteroidMine (FLPACKET_SERVER_EXPLODEASTEROIDMINE, whose payload
// is these four dwords). Built by CSrvMedMine::Update: the mine's own id, then Direction
// scaled by m_ExplosionOffset.
struct MineExplosion {
    unsigned int MineID;              // Observer::SendMineExplosion resolves it
    Vector Offset;
};
