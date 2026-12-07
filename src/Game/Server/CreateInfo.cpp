// The create-info record builders that Observer::update sends (ship, solar, loot and guided
// create records), plus the math-engine helpers of StarSys.cpp (matrix and quaternion
// conversion), and ServerLootDesc::Init, the loot record's constructor.
//
// The create-info constructors, destructor and clear() are inline in CreateInfo.h, which
// also documents the records.
//
// Retail: Server.dll.

#include "Server/CreateInfo.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"       // Matrix
#include "DACOM/DACOM.h"             // DACOM_Acquire, ICOManager, AGGDESC (FUN_06d5ff70)
#include "Common/IObjInspectImpl.h"      // IObjRW
#include "Common/CmnMisc.h"       // SUBOBJ_ID_NONE
#include "Common/Reputation.h" // Reputation::Vibe::GetRank
#include "X86Math/X86Math.h"           // CI3DMathEngine::MatrixToQuaternion
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"

// FUN_06d07690 keeps the quaternion dwords of the math engine's out-parameter in registers
// (EBX / ESI).
// Deviation from retail (docs/deviations.md): retail keeps one lazily filled engine pointer
// per source file -- twelve in Server.dll, each filled by its own FUN_06d5ff70 call the first
// time that file needs it -- and every user inlines the fetch. The port keeps one.
CI3DMathEngine* Server_MathEngine()
{
    static CI3DMathEngine* engine = nullptr;
    if (engine == nullptr)
        engine = Create3DMathEngine();
    return engine;
}

// The inlined lazy fetch plus MatrixToQuaternion (CI3DMathEngine +0x50). No null test on
// the engine.
void Server_MatrixToQuat(Quaternion& out, Matrix const& in)
{
    Server_MathEngine()->MatrixToQuaternion(out, in);
}

// QuaternionToMatrix (+0x54) through the same engine, as inlined in CreateSolar /
// CreateShip. No null test on the engine.
void Server_QuatToMatrix(Matrix& out, Quaternion const& in)
{
    Server_MathEngine()->QuaternionToMatrix(out, in);
}

// CEqObjCreateInfo / CShipCreateInfo / CSolarCreateInfo's ctor, dtor and clear() are INLINE
// in CreateInfo.h: retail compiled them from a shared header into both Server.dll
// and rpclocal.dll.

// FUN_06d07690 -- CShipCreateInfo fill (cdecl).
void __cdecl CShipCreateInfoFill(CShipCreateInfo* info, CShip* ship)
{
    // No null test on either argument or on the archetype.
    info->UsingTradelane =
        (unsigned char)(ship->IsUsingTradelane() ? 1 : 0);

    Archetype::CRootArchetype const* const arch = ship->GetArchetype();
    info->ArchetypeNickname = arch->GetID();

    // Position and orientation read as FIELDS, not through get_position().
    info->Position = ship->GetPosition();

    Server_MatrixToQuat(info->Orientation, ship->GetOrientation());

    info->Velocity = ship->GetVelocity();

    info->AngularVelocity = ship->GetAngularVelocity();

    info->ObjID = ship->GetID();
    info->LoadoutID = 0;

    ship->GetEquipDescList(info->Equipment);

    ship->GetCollisionGroupDescription(info->CollisionGroups);

    // Moved as a dword in retail; the field is a float (rpclocal's encoder quantizes it).
    info->Throttle = ship->GetThrottle();

    // The costume: four part ids, the count, then exactly `count` accessories.
    info->VibeGroupID = (int)ship->GetVibe();
    info->CostumeHead = ship->GetSpaceCostume().PartIDs[0];
    info->CostumeBody = ship->GetSpaceCostume().PartIDs[1];
    info->CostumeLeftHand = ship->GetSpaceCostume().PartIDs[2];
    info->CostumeRightHand = ship->GetSpaceCostume().PartIDs[3];
    info->CostumeAccessoryCount = ship->GetSpaceCostume().AccessoryCount;
    // Unbounded, as retail: a count <= 0 copies nothing, and the bound is re-read each pass.
    for (int index = 0; index < info->CostumeAccessoryCount; ++index)
        info->CostumeAccessory[index] = ship->GetSpaceCostume().AccessoryIDs[index];

    info->VoiceID = ship->GetVoiceID();
    info->GroupNameID = ship->GetGroupNameID();
    info->OwnerPlayer = ship->GetOwnerPlayer();
    info->DockingBaseID = ship->GetBase();
    // The multiplayer group id.
    info->GroupID = ship->GetGroupID();

    // ftol: truncated toward zero.
    info->HitPts = (int)ship->GetHitPts();

    // GetRank takes the vibe id BY REFERENCE, not a Vibe object.
    {
        unsigned int rank = 0;
        int const groupID = (int)ship->GetVibe();
        Reputation::Vibe::GetRank(groupID, rank);
        info->ReputationRank = rank;
    }

    // Not a misread: retail builds a COMPLETE DamageList on the STACK, one entry per
    // equipment item (CEquipTraverser(0x100), a different overload and mask from the
    // damage-list slot's), and destroys it unread. The record's own DamageList (+0x8c)
    // stays empty (the list is a stack local). Reproduced because
    // CEquip::GetHitPoints is virtual and an override could have a side effect.
    {
        DamageList discarded;
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        for (;;) {
            CEquip* const equip = ship->GetEquipManager().Traverse(walk);
            if (equip == nullptr)
                break;
            // Retail passes the id as a word with stale high bits; the callee reads only
            // the low word.
            discarded.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                                       DamageEntry::SubObjFate::NONE);
        }
    }
}

// FUN_06d07950 -- CSolarCreateInfo fill (cdecl); only caller StarSystem::AddPlayer's
// multiplayer solar walk. The ship fill minus everything ship-specific, plus two solar
// bytes. Nothing is null-tested; the caller passes only solars.
void __cdecl CSolarCreateInfoFill(CSolarCreateInfo* info, CSolar* solar)
{
    info->ArchetypeNickname = solar->GetArchetype()->GetID();

    info->Position = solar->GetPosition();

    Server_MatrixToQuat(info->Orientation, solar->GetOrientation());

    info->ObjID = solar->GetID();
    info->LoadoutID = 0;

    solar->GetEquipDescList(info->Equipment);

    solar->GetCollisionGroupDescription(info->CollisionGroups);

    // As in the ship fill; the accessory loop is not clamped.
    info->VibeGroupID = (int)solar->GetVibe();
    info->CostumeHead = solar->GetSpaceCostume().PartIDs[0];
    info->CostumeBody = solar->GetSpaceCostume().PartIDs[1];
    info->CostumeLeftHand = solar->GetSpaceCostume().PartIDs[2];
    info->CostumeRightHand = solar->GetSpaceCostume().PartIDs[3];
    info->CostumeAccessoryCount = solar->GetSpaceCostume().AccessoryCount;
    for (int index = 0; index < info->CostumeAccessoryCount; ++index)
        info->CostumeAccessory[index] = solar->GetSpaceCostume().AccessoryIDs[index];

    info->VoiceID = solar->GetVoiceID();
    info->DockingBaseID = solar->GetBase();

    info->Destructible = (unsigned char)(solar->IsDestructible() ? 1 : 0);
    info->Dynamic = (unsigned char)(solar->IsDynamic() ? 1 : 0);

    // ftol.
    info->HitPts = (int)solar->GetHitPts();

    // The same dead stack DamageList the ship fill builds; nothing reads it.
    {
        DamageList discarded;
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        for (;;) {
            CEquip* const equip = solar->GetEquipManager().Traverse(walk);
            if (equip == nullptr)
                break;
            discarded.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                                       DamageEntry::SubObjFate::NONE);
        }
    }
}

// FUN_06d07b90 -- the 0x48-byte LootDesc (cdecl). No null test on Desc, Loot, ContentsArch
// or the archetype.
void __cdecl ServerLootDescFill(ServerLootDesc* desc, CLoot* loot)
{
    desc->LootID = loot->GetID();

    Archetype::CEquipmentArchetype const* const contents = loot->ContentsArch();
    desc->ContentsNickname = contents->GetID();

    desc->ContentsHitPts = loot->GetContentsHitPts();
    desc->Units = loot->GetUnits();

    Archetype::CRootArchetype const* const container = loot->GetArchetype();
    desc->ContainerNickname = container->GetID();

    // Kept as a FLOAT here, unlike CShipCreateInfo::HitPts, which ftol's it.
    desc->HitPts = loot->GetHitPts();

    // The name travels only as an OVERRIDE of the contents' own ids_name; otherwise the
    // field keeps what the caller left (zeroed).
    unsigned int const name = loot->GetName();
    if (name != (unsigned int)contents->IDsName)
        desc->NameOverride = name;

    desc->Position = loot->GetPosition();
    Server_MatrixToQuat(desc->Orientation, loot->GetOrientation());
    desc->Velocity = loot->GetVelocity();
    desc->Temporary = (unsigned char)(loot->IsLootTemporary() ? 1 : 0);
}

// FUN_06d07c80 -- the shared CREATECOUNTER / CREATEMINE builder (cdecl). Its parameters sit
// in the opposite registers from the loot builder's. No null tests.
void __cdecl ServerCreateProjectileInfoFill(ServerCreateProjectileInfo* info,
                                             CProjectile* projectile)
{
    info->ObjID = projectile->GetID();

    Archetype::CRootArchetype const* const arch = projectile->GetArchetype();
    info->ArchetypeNickname = arch->GetID();

    info->SubObjID = SUBOBJ_ID_NONE;

    Server_MatrixToQuat(info->Orientation, projectile->GetOrientation());
    info->OwnerID = projectile->GetOwner();
    info->Position = projectile->GetPosition();
    info->OwnerPlayer = 0;
    info->Velocity = projectile->GetVelocity();
}

// FUN_06d07d40 -- CREATEGUIDED (cdecl). No null test on Info, Guided or the archetype.
void __cdecl ServerCreateGuidedInfoFill(ServerCreateGuidedInfo* info, CGuided* guided)
{
    Archetype::CRootArchetype const* const arch = guided->GetArchetype();
    info->ArchetypeNickname = arch->GetID();
    info->OwnerPlayer = 0;
    info->ObjID = guided->GetID();
    info->Position = guided->GetPosition();
    Server_MatrixToQuat(info->Orientation, guided->GetOrientation());
    info->OwnerID = guided->GetOwner();

    // get_target() inlined. Retail re-loads the watcher for the call and has an arm that
    // dereferences null, reachable only if the field changed between the loads, which it
    // cannot; the port evaluates get_target() once.
    IObjRW* const target = static_cast<IObjRW*>(guided->GetTarget());
    info->TargetID = (target != nullptr) ? target->GetID() : 0;

    info->TargetSubObjID = guided->GetSubTarget();
    info->SubObjID = SUBOBJ_ID_NONE;
}

// FUN_06d08e80 -- ServerLootDesc's constructor. Position, orientation, velocity and +0x47
// are left alone.
void ServerLootDesc::Init()
{
    LootID = 0;
    ContentsNickname = 0;
    ContentsHitPts = 0.0f;
    Units = 0;
    ContainerNickname = 0;
    HitPts = 0.0f;
    NameOverride = 0;
    Field_0x44 = 1;
    Temporary = 0;
    MarkedBy = 0;
}
