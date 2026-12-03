// The create-info record builders that Observer::update sends (ship, solar, loot and guided
// create records), plus the math-engine helpers of StarSys.cpp (matrix and quaternion
// conversion), and ServerLootDesc::Init, the loot record's constructor.
//
// The create-info constructors, destructor and clear() are inline in server_createinfo.h, which
// also documents the records.
//
// Retail: Server.dll.

#include "Server/CreateInfo.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"       // Matrix
#include "DACOM/DACOM.h"             // DACOM_Acquire, ICOManager, AGGDESC (FUN_06d5ff70)
#include "Common/IObjInspectImpl.h"      // IObjRW
#include "Common/CmnMisc.h"       // DamageList, SUBOBJ_ID_NONE
#include "Common/Reputation.h" // Reputation::Vibe::GetRank
#include "X86Math/X86Math.h"           // CI3DMathEngine::MatrixToQuaternion

// Ghidra loses the register-held quaternion dwords in FUN_06d07690 (`unaff_EBX` /
// `unaff_ESI` are the math engine's out-parameter); trust the disassembly.
// FUN_06d5ff70. See server_createinfo.h. Neither the manager nor the result is tested.
// Retail never initialises the out slot; the port seeds it with null rather than stack
// residue (every caller dereferences the result either way).
CI3DMathEngine* Server_Acquire3DMathEngine()
{
    struct Faggdesc12
    {
        unsigned long size;       // +0x00
        const char* name;         // +0x04
        void* outerUnknown;         // +0x08
    };
    Faggdesc12 desc;
    desc.size = sizeof(Faggdesc12);
    desc.name = "3DMathEngine";
    desc.outerUnknown = nullptr;

    void* engine = nullptr;
    DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &engine);
    return static_cast<CI3DMathEngine*>(engine);
}

// Deviation from retail (docs/deviations.md): retail keeps one lazily filled engine pointer
// per source file -- twelve in Server.dll, each filled by its own FUN_06d5ff70 call the first
// time that file needs it -- and every user inlines the fetch. The port keeps one.
CI3DMathEngine* Server_MathEngine()
{
    static CI3DMathEngine* engine = nullptr;
    if (engine == nullptr)
        engine = Server_Acquire3DMathEngine();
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
// in server_createinfo.h: retail compiled them from a shared header into both Server.dll
// and rpclocal.dll.

// FUN_06d07690 -- CShipCreateInfo fill (cdecl).
void __cdecl CShipCreateInfoFill(CShipCreateInfo* info, CShip* ship)
{
    // No null test on either argument or on the archetype.
    info->m_UsingTradelane =
        (unsigned char)(ship->IsUsingTradelane() ? 1 : 0);

    Archetype::CRootArchetype const* const arch = ship->GetArchetype();
    info->m_ArchetypeNickname = arch->GetID();

    // Position and orientation read as FIELDS, not through get_position().
    info->m_Position = ship->m_WorldPosition;

    Server_MatrixToQuat(info->m_Orientation, ship->m_Orientation);

    info->m_Velocity = ship->GetVelocity();

    info->m_AngularVelocity = ship->GetAngularVelocity();

    info->m_ObjID = ship->m_ID;
    info->m_LoadoutID = 0;

    ship->GetEquipDescList(info->m_Equipment);

    ship->GetCollisionGroupDescription(info->m_CollisionGroups);

    // Moved as a dword in retail; the field is a float (rpclocal's encoder quantizes it).
    info->m_Throttle = ship->GetThrottle();

    // The costume: four part ids, the count, then exactly `count` accessories.
    info->m_VibeGroupID = (int)ship->m_VibeID;
    info->m_CostumeHead = ship->m_SpaceCostume.m_PartIDs[0];
    info->m_CostumeBody = ship->m_SpaceCostume.m_PartIDs[1];
    info->m_CostumeLeftHand = ship->m_SpaceCostume.m_PartIDs[2];
    info->m_CostumeRightHand = ship->m_SpaceCostume.m_PartIDs[3];
    info->m_CostumeAccessoryCount = ship->m_SpaceCostume.m_AccessoryCount;
    // Unbounded, as retail: a count <= 0 copies nothing, and the bound is re-read each pass.
    for (int index = 0; index < info->m_CostumeAccessoryCount; ++index)
        info->m_CostumeAccessory[index] = ship->m_SpaceCostume.m_AccessoryIDs[index];

    info->m_VoiceID = ship->m_VoiceID;
    info->m_GroupNameID = ship->GetGroupNameID();
    info->m_OwnerPlayer = ship->m_OwnerPlayer;
    info->m_DockingBaseID = ship->m_DockingBaseID;
    // The multiplayer group id.
    info->m_GroupID = ship->GetGroupID();

    // ftol: truncated toward zero.
    info->m_HitPts = (int)ship->GetHitPts();

    // GetRank takes the vibe id BY REFERENCE, not a Vibe object.
    {
        unsigned int rank = 0;
        int const groupID = (int)ship->m_VibeID;
        Reputation::Vibe::GetRank(groupID, rank);
        info->m_ReputationRank = rank;
    }

    // Not a misread: retail builds a COMPLETE DamageList on the STACK, one entry per
    // equipment item (CEquipTraverser(0x100), a different overload and mask from the
    // damage-list slot's), and destroys it unread. The record's own DamageList (+0x8c)
    // stays empty. Ghidra agrees (`aDStack_40` is a local). Reproduced because
    // CEquip::GetHitPoints is virtual and an override could have a side effect.
    {
        DamageList discarded;
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        for (;;) {
            CEquip* const equip = ship->m_EquipManager.Traverse(walk);
            if (equip == nullptr)
                break;
            // Retail passes the id as a word with stale high bits; the callee reads only
            // the low word.
            discarded.AddDamageEntry(equip->m_ID, equip->GetHitPoints(),
                                       DamageEntry::SubObjFate::NONE);
        }
    }
}

// FUN_06d07950 -- CSolarCreateInfo fill (cdecl); only caller StarSystem::AddPlayer's
// multiplayer solar walk. The ship fill minus everything ship-specific, plus two solar
// bytes. Nothing is null-tested; the caller passes only solars.
void __cdecl CSolarCreateInfoFill(CSolarCreateInfo* info, CSolar* solar)
{
    info->m_ArchetypeNickname = solar->GetArchetype()->GetID();

    info->m_Position = solar->m_WorldPosition;

    Server_MatrixToQuat(info->m_Orientation, solar->m_Orientation);

    info->m_ObjID = solar->m_ID;
    info->m_LoadoutID = 0;

    solar->GetEquipDescList(info->m_Equipment);

    solar->GetCollisionGroupDescription(info->m_CollisionGroups);

    // As in the ship fill; the accessory loop is not clamped.
    info->m_VibeGroupID = (int)solar->m_VibeID;
    info->m_CostumeHead = solar->m_SpaceCostume.m_PartIDs[0];
    info->m_CostumeBody = solar->m_SpaceCostume.m_PartIDs[1];
    info->m_CostumeLeftHand = solar->m_SpaceCostume.m_PartIDs[2];
    info->m_CostumeRightHand = solar->m_SpaceCostume.m_PartIDs[3];
    info->m_CostumeAccessoryCount = solar->m_SpaceCostume.m_AccessoryCount;
    for (int index = 0; index < info->m_CostumeAccessoryCount; ++index)
        info->m_CostumeAccessory[index] = solar->m_SpaceCostume.m_AccessoryIDs[index];

    info->m_VoiceID = solar->m_VoiceID;
    info->m_DockingBaseID = solar->m_DockingBaseID;

    info->m_Destructible = (unsigned char)(solar->m_Destructible ? 1 : 0);
    info->m_Dynamic = (unsigned char)(solar->m_Dynamic ? 1 : 0);

    // ftol.
    info->m_HitPts = (int)solar->GetHitPts();

    // The same dead stack DamageList the ship fill builds; nothing reads it.
    {
        DamageList discarded;
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        for (;;) {
            CEquip* const equip = solar->m_EquipManager.Traverse(walk);
            if (equip == nullptr)
                break;
            discarded.AddDamageEntry(equip->m_ID, equip->GetHitPoints(),
                                       DamageEntry::SubObjFate::NONE);
        }
    }
}

// FUN_06d07b90 -- the 0x48-byte LootDesc (cdecl). No null test on Desc, Loot, ContentsArch
// or the archetype.
void __cdecl ServerLootDescFill(ServerLootDesc* desc, CLoot* loot)
{
    desc->m_LootID = loot->m_ID;

    Archetype::CEquipmentArchetype const* const contents = loot->m_ContentsArch;
    desc->m_ContentsNickname = contents->GetID();

    desc->m_ContentsHitPts = loot->m_ContentsHitPts;
    desc->m_Units = loot->m_Units;

    Archetype::CRootArchetype const* const container = loot->GetArchetype();
    desc->m_ContainerNickname = container->GetID();

    // Kept as a FLOAT here, unlike CShipCreateInfo::HitPts, which ftol's it.
    desc->m_HitPts = loot->GetHitPts();

    // The name travels only as an OVERRIDE of the contents' own ids_name; otherwise the
    // field keeps what the caller left (zeroed).
    unsigned int const name = loot->GetName();
    if (name != (unsigned int)contents->m_IDsName)
        desc->m_NameOverride = name;

    desc->m_Position = loot->m_WorldPosition;
    Server_MatrixToQuat(desc->m_Orientation, loot->m_Orientation);
    desc->m_Velocity = loot->GetVelocity();
    desc->m_Temporary = (unsigned char)(loot->m_Temporary ? 1 : 0);
}

// FUN_06d07c80 -- the shared CREATECOUNTER / CREATEMINE builder (cdecl). Its parameters sit
// in the opposite registers from the loot builder's. No null tests.
void __cdecl ServerCreateProjectileInfoFill(ServerCreateProjectileInfo* info,
                                             CProjectile* projectile)
{
    info->objID = projectile->m_ID;

    Archetype::CRootArchetype const* const arch = projectile->GetArchetype();
    info->archetypeNickname = arch->GetID();

    info->subObjID = SUBOBJ_ID_NONE;

    Server_MatrixToQuat(info->orientation, projectile->m_Orientation);
    info->ownerID = projectile->m_OwnerID;
    info->position = projectile->m_WorldPosition;
    info->ownerPlayer = 0;
    info->velocity = projectile->GetVelocity();
}

// FUN_06d07d40 -- CREATEGUIDED (cdecl). No null test on Info, Guided or the archetype.
void __cdecl ServerCreateGuidedInfoFill(ServerCreateGuidedInfo* info, CGuided* guided)
{
    Archetype::CRootArchetype const* const arch = guided->GetArchetype();
    info->archetypeNickname = arch->GetID();
    info->ownerPlayer = 0;
    info->objID = guided->m_ID;
    info->position = guided->m_WorldPosition;
    Server_MatrixToQuat(info->orientation, guided->m_Orientation);
    info->ownerID = guided->m_OwnerID;

    // get_target() inlined. Retail re-loads the watcher for the call and has an arm that
    // dereferences null, reachable only if the field changed between the loads, which it
    // cannot; the port evaluates get_target() once.
    IObjRW* const target = static_cast<IObjRW*>(guided->GetTarget());
    info->targetID = (target != nullptr) ? target->GetID() : 0;

    info->targetSubObjID = guided->m_SubTarget;
    info->subObjID = SUBOBJ_ID_NONE;
}

// FUN_06d08e80 -- ServerLootDesc's constructor. Position, orientation, velocity and +0x47
// are left alone.
void ServerLootDesc::Init()
{
    m_LootID = 0;
    m_ContentsNickname = 0;
    m_ContentsHitPts = 0.0f;
    m_Units = 0;
    m_ContainerNickname = 0;
    m_HitPts = 0.0f;
    m_NameOverride = 0;
    Field_0x44 = 1;
    m_Temporary = 0;
    m_MarkedBy = 0;
}
