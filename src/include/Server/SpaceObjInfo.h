// The Server.dll space-object structures: the pub::SpaceObj info records (ShipInfo, SolarInfo,
// LootInfo, EQInfo, TerminalInfo, CargoDesc) that Create, CreateSolar, CreateLoot and their
// neighbours take.
//
// Retail: Server.dll, pub::SpaceObj.

#pragma once

#include "Math/Math3D.h"
#include "Common/MetaList.h"
#include "Exports.h"

// ===========================================================================
// pub::SpaceObj info structures — input to Create / CreateSolar / CreateLoot
// ===========================================================================

// DestroyType: a global enum in the original, not pub::SpaceObj's.
//   DESTROY_VANISH: the object just goes away (expired countermeasure / mine / loot, out of
//   range);
//   DESTROY_FUSE: it is killed: the controller gets the death-fuse event, the explosion plays,
//   loot drops;
//   DESTROY_TRACTORED: a loot crate tractored in (the client explodes it with the
//   tractored_explosion).
enum DestroyType {
    DESTROY_VANISH = 0,
    DESTROY_FUSE = 1,
    DESTROY_TRACTORED = 2,
};

// EquipmentRtype: the return type of ActivateEquipment, also a global enum. (EQInfo, by
// contrast, is pub::SpaceObj's.)
enum EquipmentRtype {  // retail: EQUIPMENT_RTYPE
    EQUIPMENT_RTYPE_OK = 0,
    EQUIPMENT_RTYPE_INVALID = -1,
    EQUIPMENT_RTYPE_NOT_FOUND = -2,
    EQUIPMENT_RTYPE_ERROR = -4,
    EQUIPMENT_RTYPE_BAD_TYPE = -5,
};

namespace pub {
namespace SpaceObj {

// CargoDesc: one element of ShipInfo's cargo list (forward-declared in Pub.h for the
// COwnerList<CargoDesc> exports). Only the two dwords the cargo loader reads are known;
// the original's full size is not known, and nothing in the port allocates one.
struct CargoDesc {
    unsigned int GoodID;   // GoodList::FindByID, Good2Arch
    // Loaded as unsigned, so the division reads it unsigned; SetCount takes it raw.
    unsigned int Count;
};

// ShipInfo: pub::SpaceObj::Create's argument. Create copies the members into its
// CShipCreateInfo request (CreateInfo.h), which is copied again and fills
// CShip::CreateParms. Members Create never reads are placeholders.
struct ShipInfo {
    // Server_ControllerExists (Dlls.cpp) reads it as the controller's id; the same value
    // is stored in the new controller-map entry.
    unsigned int ControllerID;
    unsigned int SystemID;
    unsigned int ShipArchID;         // Archetype::GetShip
    Vector Position;
    Vector AngularVelocity;
    Vector Velocity;
    // Turned into a quaternion for the request and back into a matrix for
    // CShip::CreateParms.
    Matrix Orientation;
    // CShip::GetGroupName returns it when nonzero, else the affiliation's name.
    unsigned int GroupNameID;
    unsigned int LoadoutID;          // Loadout::Get
    // The cargo loader walks this list's nodes; Server.dll exports the members of
    // COwnerList<CargoDesc>.
    COwnerList<CargoDesc> Cargo;
    // A pub::Costume, copied member by member and then a counted loop:
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[8];// CostumeAccessoryCount entries are copied
    int CostumeAccessoryCount;
    int VibeGroupID;
    unsigned int VoiceID;
    unsigned int DockingBaseID;
    // An integer, converted to the float CShip::CreateParms::HitPts.
    int HitPts;
    // Not read by Create; Content's NPC ship spawn (ContentNpcShip.cpp) writes 0.
    unsigned int Field_0xb4;
    // The player the ship is marked for: when `& 0x3fffffff` is nonzero, the ship goes on
    // that player's mark list, the one pub::Player::MarkObj adds to.
    unsigned int MarkPlayerID;
    unsigned int ReputationRank;     // CShip::CreateParms::Rank
};

// SolarInfo: pub::SpaceObj::CreateSolar's argument, copied into its CSolarCreateInfo
// request (CreateInfo.h) and from there into CSolar::CreateParms.
struct SolarInfo {
    // Not read by CreateSolar. Both Content writers store the creating mission's
    // controller id (MissionObjectSpawn.cpp solar spawn, RandomMissionMachine.cpp), as
    // ShipInfo::ControllerID holds the controller id pub::SpaceObj::Create checks.
    unsigned int ControllerID;
    unsigned int SolarArchID;        // Archetype::GetSolar
    unsigned int SystemID;
    Vector Position;
    // Turned into a quaternion for the request and back into a matrix for
    // CSolar::CreateParms.
    Matrix Orientation;
    unsigned int LoadoutID;          // Loadout::Get
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[8];// CostumeAccessoryCount entries are copied
    int CostumeAccessoryCount;
    int VibeGroupID;
    unsigned int VoiceID;
    unsigned int DockingBaseID;
    unsigned char VisitValue;
    // An integer, converted to float for CSolar::CreateParms.
    int HitPts;
    // Inline, not a pointer: CreateSolar fails with -4 when it is empty and passes it to
    // CreateID. Nothing bounds it; 0x44 is the gap up to the next member the original
    // reads.
    char Nickname[0x44];
    // When `value & 0x3fffffff` is nonzero, the solar goes on that player's mark list,
    // the one pub::Player::MarkObj adds to.
    unsigned int MarkPlayerID;
};

// LootInfo: passed to pub::SpaceObj::CreateLoot, which copies it member by member into
// one FLootRecord (GameObjectEvents.h) and hands that to CStarSystem::CreateLoot in mode 4.
// The names follow the FLootRecord member each lands in.
struct LootInfo {
    unsigned int SystemID;          // system lookup (missing -> -4)
    unsigned int EquipArchID;       // Archetype::GetEquipment -> FLootRecord::ContentsArch
    unsigned int NameID;
    unsigned int OwnerObjID;        // CreateLoot's SourceObjID (the loot's owner)
    Vector Velocity;
    Vector Position;
    Matrix Orientation;
    Vector AngularVelocity;
    unsigned int Units;             // -> FLootRecord::Count
    float HitPtsScale;              // times the loot appearance's hit points -> FLootRecord::HitPts
    unsigned char CanAITractor;
    unsigned char Mission;
    unsigned int MarkForPlayer;     // copied when non-zero
};

// DestroyType and EquipmentRtype are global enums -- declared above, before
// namespace pub.

// EQInfo: equipment activation descriptor passed to ActivateEquipment.
// pub::SpaceObj::ActivateEquipment and pub::SpaceObj::Dock between them read +0x00, +0x04
// (a single byte, the on/off flag Dock derives from DockHostResponse), +0x08, +0x0c and
// +0x10. +0x10 is an EquipDescVector-sized block (see CargoOut).
// Type values, from ActivateEquipment's switch; the names are the port's.
enum EQInfoType {
    EQINFO_TYPE_CRUISE = 0,          // IObjAffect::ToggleCruise
    EQINFO_TYPE_SCAN_CARGO = 1,      // IObjInspect::ScanCargo
    EQINFO_TYPE_CLOAK = 2,           // ToggleItem on FindFirst(EQUIP_TYPE_CLOAK)
    EQINFO_TYPE_DOCKING_LIGHTS = 3,  // ToggleItem on every light whose archetype is a docking light
};
struct EQInfo {
    unsigned int Type;              // +0x00: EQInfoType
    unsigned short EquipID;         // +0x04: low byte is the on/off flag Dock writes
    unsigned int Count;             // +0x08: EQINFO_TYPE_CRUISE requires this to be exactly 1
    // +0x0c: EQINFO_TYPE_SCAN_CARGO only: the object whose cargo is scanned. 0 skips the
    // case; otherwise the object is looked up (missing -> -5) and IObjInspect::ScanCargo
    // gets it.
    unsigned int TargetObjID;
    // +0x10: EQINFO_TYPE_SCAN_CARGO hands &CargoOut to the object's IObjInspect::ScanCargo
    // as its EquipDescVector& out-parameter, so the member is 0x10 bytes
    // (sizeof(EquipDescVector)). It is raw storage rather than an EquipDescVector member
    // because the original EQInfo is trivial: pub::SpaceObj::Dock builds one on its stack
    // with no constructor or destructor call.
    unsigned int CargoOut[4];       // +0x10 .. +0x1f
};
static_assert(sizeof(EQInfo) == 0x20, "EQInfo: +0x10 carries a 0x10-byte EquipDescVector");

SERVER_API EquipmentRtype __cdecl ActivateEquipment(unsigned int const& objID, EQInfo* info);

// GetTerminalInfo's output.
struct TerminalInfo {
    char Name[0x20];                // terminal name string (max 31 chars + null)
    unsigned int Type;              // the docking sphere's type (TERM_*)
};

// Fills the docking sphere's name and type.
SERVER_API int __cdecl GetTerminalInfo(const unsigned int& objID, int index, TerminalInfo& outInfo);

// PosSelectionType — position selection algorithm for GetEmptyPos: the offset is placed on a
// circle of the radius in the plane (0 XY: (cos, sin, 0), 1 YZ: (0, cos, sin), 2 XZ:
// (cos, 0, sin)) or inside the box of that edge (3), then transformed by the base transform.
enum PosSelectionType {
    POS_SEL_XY_PLANE = 0,
    POS_SEL_YZ_PLANE = 1,
    POS_SEL_XZ_PLANE = 2,
    POS_SEL_3D_VOLUME = 3,
};

SERVER_API int __cdecl GetEmptyPos(const unsigned int& systemIDRef, const Transform& baseTransform,
                                   const float& startRadius, const float& clearance,
                                   const PosSelectionType& selectionType, Vector& outPos);

SERVER_API int __cdecl IsPosEmpty(const unsigned int& systemIDRef, const Vector& pos,
                                  const float& radius, bool& outEmpty);

SERVER_API int __cdecl Create(unsigned int& outID, ShipInfo const& info);

SERVER_API int __cdecl CreateSolar(unsigned int& outID, SolarInfo const& info);

SERVER_API int __cdecl CreateLoot(unsigned int& outID, LootInfo const& info);

SERVER_API int __cdecl GetHealth(const unsigned int& objIDRef, float& outCurrent, float& outMax);

SERVER_API int __cdecl Destroy(unsigned int objID, DestroyType type);

} // namespace SpaceObj
} // namespace pub
