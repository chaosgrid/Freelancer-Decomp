// The CREATE* record types that Server.dll hands to IClient (CShipCreateInfo, CSolarCreateInfo and
// the loot, projectile and guided records) and the builders that fill them, declared once for
// rpclocal.dll and freelancer.exe as well.
//
// Retail: Server.dll, class CShipCreateInfo and its siblings.

#pragma once

// ===========================================================================
// One type, three modules. Observer hands a ship or solar record by reference
// to IClient::SendServerCreateShip (CREATESHIP) / SendServerCreateSolar
// (CREATESOLAR), rpclocal's marshaller reads it back field by field, and
// rpclocal's receiver delivers its own static copy to the client's IClient.
// The original compiles the same struct into both DLLs from a shared header
// with inline members, and so does the port: every module that constructs one
// gets its own copy. Nothing is exported, and nothing here is a binary
// interface of the original: the two std::list members and the DamageList are
// this toolchain's containers on both sides of the call, which is why both
// sides must see this one declaration and no private mirror of it.
//
// The members typed by Common.dll's classes (DamageList, EquipDescVector,
// CollisionGroupDesc, IDString) are Common.dll's published types, included,
// never redeclared.
// ===========================================================================

#include <list>

#include "Common/Object.h"
#include "Common/DamageList.h"
#include "Common/EquipDesc.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"

// The objects the fill functions below read, by pointer.
struct CLoot;        // Loot.h
struct CProjectile;  // Projectile.h
struct CGuided;      // Projectile.h
struct CShip;        // Ship.h

// ---------------------------------------------------------------------------
// Shared helper: the matrix -> quaternion conversion every builder does through
// the module's lazily created CI3DMathEngine (MatrixToQuaternion).
// Server.dll-only; defined in src/Game/Server/CreateInfo.cpp.
// ---------------------------------------------------------------------------
void Server_MatrixToQuat(Quaternion& out, Matrix const& in);

// The inverse, through the same engine: QuaternionToMatrix. The two object
// builders, StarSystem::CreateSolar and StarSystem::CreateShip, call it on their
// request's orientation to rebuild CreateParms' 3x3 matrix. No null test on the
// engine in either. Defined in CreateInfo.cpp.
void Server_QuatToMatrix(Matrix& out, Quaternion const& in);

// ---------------------------------------------------------------------------
// Server.dll's Create3DMathEngine (X86Math.h) does not cache and checks nothing.
// The original caches the engine at the call sites, one file-static per source
// file.
// ---------------------------------------------------------------------------
struct CI3DMathEngine;
// The module's one lazily created engine (the original has one per source file); defined
// in src/Game/Server/CreateInfo.cpp.
CI3DMathEngine* Server_MathEngine();

// ===========================================================================
// CEqObjCreateInfo -- the part of the ship and solar create records the two
// share: identity, costume, position and orientation, hit points, equipment,
// collision groups, damage and the marked-by flag.
// ===========================================================================
struct CEqObjCreateInfo
{
    // The original leaves the accessory array, position and orientation as they
    // lie; every fill overwrites them. Here they start at zero so that no reader
    // ever sees indeterminate bytes; no branch depends on it.
    CEqObjCreateInfo()
        : ObjID(0)
        , ArchetypeNickname(0)
        , DockingBaseID(0)
        , VibeGroupID(-1)
        , CostumeHead(0)
        , CostumeBody(0)
        , CostumeLeftHand(0)
        , CostumeRightHand(0)
        , CostumeAccessoryCount(0)
        , VoiceID(0)
        , HitPts(-1)
        , LoadoutID(0)
        , MarkedBy(0)
    {
        for (int index = 0; index < 8; ++index)
            CostumeAccessory[index] = 0;
        Position = {0.0f, 0.0f, 0.0f};
        Orientation = {0.0f, 0.0f, 0.0f, 0.0f};
    }

    // Not virtual: Clear() is the only virtual member. In rpclocal it also tears
    // down the two receiver statics at exit. The lists, the DamageList and the
    // EquipDescVector members destroy themselves here.
    ~CEqObjCreateInfo()
    {
    }

    // Copy constructor. Its only caller is the CShipCreateInfo copy
    // StarSystem::CreateShip makes of its request, which then copies the derived
    // tail. The equipment vector is copied as in the original: a negative count
    // is clamped to zero, the block is allocated even for zero elements, and
    // each destination is null-tested before EquipDesc's copy constructor runs.
    // The two lists and the DamageList are those members' own copies.
    CEqObjCreateInfo(CEqObjCreateInfo const& other)
        : ObjID(other.ObjID)
        , ArchetypeNickname(other.ArchetypeNickname)
        , DockingBaseID(other.DockingBaseID)
        , VibeGroupID(other.VibeGroupID)
        , CostumeHead(other.CostumeHead)
        , CostumeBody(other.CostumeBody)
        , CostumeLeftHand(other.CostumeLeftHand)
        , CostumeRightHand(other.CostumeRightHand)
        , CostumeAccessoryCount(other.CostumeAccessoryCount)
        , VoiceID(other.VoiceID)
        , Position(other.Position)
        , Orientation(other.Orientation)
        , HitPts(other.HitPts)
        , LoadoutID(other.LoadoutID)
        , CollisionGroups(other.CollisionGroups)
        , Damage(other.Damage)
        , MarkedBy(other.MarkedBy)
    {
        for (int index = 0; index < 8; ++index)
            CostumeAccessory[index] = other.CostumeAccessory[index];

        Equipment.AllocPad = other.Equipment.AllocPad;
        int count = (other.Equipment.begin() != nullptr)
            ? (int)(other.Equipment.End - other.Equipment.begin())
            : 0;
        if (count < 0)
            count = 0;
        EquipDesc* const block =
            static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
        EquipDesc* dest = block;
        for (EquipDesc const* source = other.Equipment.begin(); source != other.Equipment.End; ++source)
        {
            if (dest != nullptr)
                new (dest) EquipDesc(*source);
            ++dest;
        }
        Equipment.Begin = block;
        Equipment.End = dest;
        Equipment.Cap = dest;
    }
    CEqObjCreateInfo& operator=(CEqObjCreateInfo const&) = delete;

    // The only virtual member. Zeroes the ids, VoiceID, LoadoutID and MarkedBy,
    // sets VibeGroupID to -1, empties the equipment vector (its buffer is kept)
    // and both lists. It does not touch HitPts, the costume, position,
    // orientation, or the DamageList's four tail members.
    virtual void Clear()
    {
        ObjID = 0;
        ArchetypeNickname = 0;
        DockingBaseID = 0;
        VoiceID = 0;
        LoadoutID = 0;
        MarkedBy = 0;
        VibeGroupID = -1;
        Equipment.End = Equipment.begin();
        CollisionGroups.clear();
        // The original's list erase decrements the list's own size. The port's
        // DamageList keeps that count a second time in Count, so both go to zero
        // together; the tail members are left alone as in the original.
        Damage.Entries.clear();
        Damage.Count = 0;
    }

    unsigned int ObjID;                 // the object's GetID()
    unsigned int ArchetypeNickname;     // GetArchetype()->GetID()
    unsigned int DockingBaseID;         // GetBase()
    int VibeGroupID;                    // GetVibe(); constructor seeds -1
    // The object's space costume: the four part ids, then the accessories. The
    // fill copies exactly CostumeAccessoryCount accessory ids.
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    unsigned int CostumeAccessory[8];
    int CostumeAccessoryCount;
    unsigned int VoiceID;
    Vector Position;
    // Wire order is x,y,z,w; rpclocal's header codec reads all four as floats
    // and quantizes them against 127.0 (a unit quaternion).
    Quaternion Orientation;
    // An integer: rpclocal's codec converts it to float on the way out and
    // truncates it back on the way in.
    int HitPts;                         // (int)GetHitPts(); constructor seeds -1
    unsigned int LoadoutID;            // always stored 0
    EquipDescVector Equipment;          // GetEquipDescList()
    std::list<CollisionGroupDesc> CollisionGroups;
    // One Common.dll DamageList: the entry list and then its four tail members
    // (Destroyed, Cause, InflictorID, InflictorOwner). Destroyed travels as a
    // byte on the wire.
    DamageList Damage;
    // CSrvGameObject::IsMarkedBy for the receiving player.
    unsigned char MarkedBy;
};

// ===========================================================================
// CShipCreateInfo -- the FLPACKET_SERVER_CREATESHIP record that
// IClient::SendServerCreateShip takes.
//
// Neither the constructor nor Clear() in the original touches Velocity and
// AngularVelocity; the fill always overwrites them.
// ===========================================================================
struct CShipCreateInfo : CEqObjCreateInfo
{
    // Here Velocity and AngularVelocity start at zero as well (see the base
    // constructor).
    CShipCreateInfo()
        : OwnerPlayer(0)
        , GroupNameID(0)
        , ReputationRank(0)
        , Throttle(0.0f)
        , VibeOtherGroupID(-1)
        , GroupID(0)
        , UsingTradelane(0)
    {
        Velocity = {0.0f, 0.0f, 0.0f};
        AngularVelocity = {0.0f, 0.0f, 0.0f};
    }

    // The base Clear(), then the ship fields; Velocity and AngularVelocity keep
    // their values. rpclocal's CREATESHIP receiver runs the same body after
    // delivering the record.
    virtual void Clear() override
    {
        CEqObjCreateInfo::Clear();
        OwnerPlayer = 0;
        GroupNameID = 0;
        ReputationRank = 0;
        Throttle = 0.0f;
        GroupID = 0;
        VibeOtherGroupID = -1;
        UsingTradelane = 0;
    }

    // Wire: a full dword; the encoder's flag bit 0x04 is set when it is nonzero.
    unsigned int OwnerPlayer;      // GetOwnerPlayer()
    // Wire: only the low word travels and the receiver zero-extends it back.
    unsigned int GroupNameID;       // GetGroupNameID()
    // Wire: only the low byte travels and the receiver zero-extends it back.
    unsigned int ReputationRank;   // Reputation::Vibe::GetRank out-parameter
    Vector Velocity;               // GetVelocity()
    Vector AngularVelocity;        // GetAngularVelocity()
    // Quantized against 127.0 on the wire.
    float Throttle;                // GetThrottle()
    // Sender-only: the second group of Reputation::Vibe::AttitudeTowards.
    // Server.dll stores PlayerData::RepVibe here.
    int VibeOtherGroupID;          // constructor seeds -1
    // Wire: only the low word travels and the receiver zero-extends it back.
    unsigned int GroupID;       // the multiplayer group id
    unsigned char UsingTradelane; // CShip::IsUsingTradelane()
};

// ===========================================================================
// CShipCreateRequest -- the argument of StarSystem::CreateShip. Its callers
// (pub::SpaceObj::Create, IServerImpl::PlayerLaunch) build a CShipCreateInfo
// and three more members right after it; CreateShip copies only the
// CShipCreateInfo part and reads the rest straight from the request: the
// EquipIDMaker state, the Ship::EquipState data, and the player id that,
// when set (ID_VALUE_MASK), it marks the ship for. The original's name for this
// struct is not known.
// ===========================================================================
struct CShipCreateRequest : CShipCreateInfo
{
    SubObjectID::EquipIDMaker EquipIDs;   // a word
    void const* EquipStateData;
    unsigned int MarkPlayerID;
};

// ===========================================================================
// CSolarCreateInfo -- the FLPACKET_SERVER_CREATESOLAR record that
// IClient::SendServerCreateSolar takes. It has no Clear() of its own.
//
// The last three members are written by pub::SpaceObj::CreateSolar and read
// only by StarSystem::CreateSolar: the visit value (from the SolarInfo), the
// nickname, and the player id that is tested with ID_VALUE_MASK. The constructor
// leaves these three as they lie, as in the original.
// ===========================================================================
struct CSolarCreateInfo : CEqObjCreateInfo
{
    CSolarCreateInfo()
        : Dynamic(0)
        , Destructible(0)
        , VibeOtherGroupID(-1)
    {
    }

    // pub::SpaceObj::CreateSolar stores 1; StarSystem::CreateSolar hands it to
    // the CSolar initialization parameter block.
    unsigned char Dynamic;
    // pub::SpaceObj::CreateSolar stores 1. Travels on the wire.
    unsigned char Destructible;
    // The second group of Reputation::Vibe::AttitudeTowards.
    // StarSystem::CreateSolar stores PlayerData::RepVibe here per player, as the
    // ship path does for its VibeOtherGroupID.
    int VibeOtherGroupID;           // constructor seeds -1
    unsigned char VisitValue;
    IDString NicknameSrc;
    unsigned int MarkPlayerID;
};

// ===========================================================================
// The four flat records: plain POD, one named member per store. rpclocal's codecs
// (PayloadChannel2.cpp) read and rebuild these types for IClient::SendServerCreateLoot /
// CreateCounter / CreateMine / CreateGuided.
// ===========================================================================

// The loot description that ServerLootDescFill fills. It is NOT the SendServerCreateLoot
// argument -- it hangs off ServerCreateLootRequest::Items below.
struct ServerLootDesc
{
    unsigned int LootID;
    unsigned int ContentsNickname;    // the contents archetype's id
    float ContentsHitPts;
    unsigned int Units;
    unsigned int ContainerNickname;   // GetArchetype()->GetID()
    float HitPts;
    // Set only when the loot's GetName() differs from the contents' IDsName.
    unsigned int NameOverride;
    Vector Position;
    Quaternion Orientation;
    Vector Velocity;
    // The three tail bytes are written by three different places, which is why
    // they are three separate members and not one dword:
    // Always 1 (the CREATELOOT caller, Init and rpclocal's receiver set it); never read,
    // does not travel.
    unsigned char Field_0x44;
    unsigned char Temporary;         // set by the builder: IsLootTemporary()
    unsigned char MarkedBy;          // set by the caller: IsMarkedBy for the player
    unsigned char Pad47;

    // The original's constructor. Its only caller in the original runs it over raw storage
    // (StarSystem::CreateLoot), and the other places that make one do not call it, so it
    // is an explicit member here rather than a C++ constructor. Defined in CreateInfo.cpp.
    void Init();
};

// The SendServerCreateLoot argument block, built on the stack by the CREATELOOT branch.
struct ServerCreateLootRequest
{
    unsigned int OwnerID;             // the loot's owner id
    unsigned int Kind;                // always 5
    unsigned char MarkedBy;
    unsigned char Temporary;         // whether the loot is temporary
    unsigned char Pad0a[2];
    ServerLootDesc* Items;
    unsigned char Count;              // always 1
    unsigned char Pad11[3];
};

// The record ServerCreateProjectileInfoFill fills, sent through
// IClient::SendServerCreateCounter (CREATECOUNTER) and SendServerCreateMine (CREATEMINE).
// One builder, two packets.
struct ServerCreateProjectileInfo
{
    unsigned int ObjID;
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;             // CProjectile::GetOwner()
    unsigned short SubObjID;          // SUBOBJ_ID_NONE
    unsigned short Pad0e;
    Vector Position;
    Quaternion Orientation;
    Vector Velocity;
    // A third Vector, not padding. Neither builder ever writes it, but both call
    // sites (the countermeasure and the mine branch) construct it with three
    // zeroes.
    Vector AngularVelocity;
    unsigned int OwnerPlayer;          // always 0
};

// The 0x38-byte record ServerCreateGuidedInfoFill fills, sent through
// IClient::SendServerCreateGuided.
struct ServerCreateGuidedInfo
{
    unsigned int ObjID;               // +0x00
    Vector Position;                  // +0x04
    Quaternion Orientation;           // +0x10
    unsigned int TargetID;            // +0x20  target->GetID() or 0
    unsigned short TargetSubObjID;    // +0x24  CGuided::GetSubTarget()
    unsigned short Pad26;
    unsigned int ArchetypeNickname;   // +0x28
    unsigned int OwnerPlayer;          // +0x2c  always 0
    unsigned int OwnerID;             // +0x30  CProjectile::GetOwner()
    unsigned short SubObjID;          // +0x34  SUBOBJ_ID_NONE
    unsigned short Pad36;
};
// rpclocal's sender reads up to the word at +0x34 and its receiver rebuilds 0x38 bytes.
static_assert(sizeof(ServerCreateGuidedInfo) == 0x38, "CREATEGUIDED argument struct 0x38");

// ---------------------------------------------------------------------------
// The builders, named for the record they fill.
// ---------------------------------------------------------------------------

void __cdecl CShipCreateInfoFill(CShipCreateInfo* info, CShip* ship);

// Its only caller is StarSystem::AddPlayer's multiplayer solar walk.
void __cdecl CSolarCreateInfoFill(CSolarCreateInfo* info, CSolar* solar);

void __cdecl ServerLootDescFill(ServerLootDesc* desc, CLoot* loot);

// CProjectile covers both CMine and CCounterMeasure; the original's parameter is
// a CObject* and it only ever reads CObject/CProjectile fields.
void __cdecl ServerCreateProjectileInfoFill(ServerCreateProjectileInfo* info,
                                             CProjectile* projectile);

void __cdecl ServerCreateGuidedInfoFill(ServerCreateGuidedInfo* info, CGuided* guided);
