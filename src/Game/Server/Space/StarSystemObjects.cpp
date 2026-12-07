// StarSystem's object members: removing a solar, creating loot, mines, countermeasures,
// guided missiles, bullets, asteroids, solars and ships, object destruction, explosions,
// collisions and damage, and the IObjDB object walk (GetNext).
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem (within 06d08940..06d0df32, and
// ResolveCollisionSide / ProcessCollisions at 06ce3360..06ce36ee).

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Common/Hierarchy.h"
#include "Common/Loadout.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/Equip.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"     // IClient, IChatClient (ServerInternal.h)
#include "../ServerInternal.h"
#include <cstring>
#include <cmath>
#include <vector>
#include <list>
#include <new>          // placement new: the loadout's EquipDescs (CreateSolar / CreateShip)
#include <algorithm>
#include "Server/Controller.h"
#include "Common/EShield.h"  // CEShield (ResolveCollisionSide)
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Ship.h"
#include "Common/Solar.h"

// FUN_06d08940. See StarSystem.h.
bool CStarSystem::RemoveSolar(CSrvGameObject* obj)
{
    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Solars.m_Head : node->Next;
        if (node == nullptr)
            return false;
        if (node->Data == obj)
            break;
    }

    m_Solars.Remove(node);

    // Out of the BSP the load pass bulk-added it to.
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket != nullptr)
    {
        bucket->Remove(static_cast<IObjRW*>(obj));
    }

    // Onto the Deferred list (+0xe8).
    m_Deferred.Append(obj);
    return true;
}

// StarSystem::CreateLoot -- retail FUN_06d08a40.
void CStarSystem::CreateLoot(unsigned int sourceObjID, int mode, FLootRecord const* records, int count)
{
    ServerLootDesc* const items =
        static_cast<ServerLootDesc*>(operator new((size_t)count * sizeof(ServerLootDesc)));
    for (int index = 0; index < count; ++index)
        items[index].Init();

    // The CREATELOOT request every player view gets at the end.
    ServerCreateLootRequest request = {};
    request.OwnerID = sourceObjID;
    request.Kind = (unsigned int)mode;
    request.MarkedBy = 0;
    request.Temporary = 0;
    request.Items = items;
    request.Count = (unsigned char)count;

    std::vector<CSrvGameObject*> spawned;

    // An unsigned test: nothing to spawn skips straight to the player walk (which still
    // runs).
    if ((unsigned int)count != 0) {
        spawned.reserve((size_t)(count >= 0 ? count : 0));

        FLootRecord const* record = records;
        ServerLootDesc* item = items;
        for (unsigned int left = (unsigned int)count; left != 0; --left) {
            ::CSrvLoot* const obj = new ::CSrvLoot();

            // The result is not tested.
            obj->Create(const_cast<Archetype::CEquipmentArchetype*>(record->Arch));

            CLoot* const lootObject = obj->Cloot();

            // FUN_06d08e20's defaults come from the member initialisers.
            CLoot::CreateParms parms;
            parms.MarkedByPlayerID = 0;
            parms.ID = record->ID;
            parms.ObjDB = this;
            parms.HitPts = record->HitPts;
            parms.Pos = record->Position;
            parms.OwnerPlayer = 0;
            parms.Orient = record->Orientation;
            parms.Velocity = record->Velocity;
            parms.AngularVelocity = record->AngularVelocity;
            parms.OwnerID = sourceObjID;
            parms.Units = (unsigned int)record->Count;
            parms.NameID = (int)record->NameID;
            parms.ContentsArch = record->ContentsArch;
            parms.Temporary = record->Mission != 0;
            parms.ContentsHitPts = record->ContentsHitPts;
            parms.CanAITractor = record->CanAITractor != 0;

            lootObject->Init(parms);

            if ((record->MarkForPlayer & 0x3fffffff) != 0)
                obj->MarkForPlayer(record->MarkForPlayer, 1);

            obj->EnterSystem(this, nullptr);

            m_Loot.Append(obj);

            spawned.push_back(obj);

            pub::Controller::LootSpawnedMessage msg;
            msg.LootID = parms.ID;
            msg.SourceObjID = sourceObjID;
            msg.GoodID = Arch2Good(record->ContentsArch->GetID());
            msg.Count = record->Count;
            Server_ControllerDispatch(0, pub::Controller::Message::LOOT_SPAWNED, &msg);

            ServerLootDescFill(item, lootObject);                  // FUN_06d07b90

            ++item;
            ++record;
        }
    }

    SystemPlayerNode* node = m_PlayerListHead->Next;
    while (node != m_PlayerListHead) {
        CSrvGameObject* const* const first = spawned.empty() ? nullptr : &spawned[0];
        CSrvGameObject* const* const last = first + spawned.size();
        node->View.CreateLootForPlayer(&request, first, last);
        node = node->Next;
    }

    operator delete(items);
}

// StarSystem::CreateMine -- retail FUN_06d08ef0. One mine per launch record, from
// SrvMineDropper::launch.
void CStarSystem::CreateMine(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x3aa,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvMine* const obj = new ::CSrvMine();                               // FUN_06cf3330

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CMine* const mineObject = obj->Cmine();

    // FUN_06d08e20's defaults are the member initialisers.
    CMine::CreateParms parms;

    parms.ID = maker->AllocateObjectID();
    if ((parms.ID & 0x3fffffff) == 0)
    {
        // The mine wrapper built above is neither entered nor freed (retail).
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x3c2,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.ObjDB = this;
    parms.OwnerPlayer = 0;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;

    // random_inside_sphere(|Velocity|). x87: (x*x + y*y) + z*z at double precision, the
    // root passed as a float.
    double lengthSq = (double)rec.Velocity.x * (double)rec.Velocity.x +
                      (double)rec.Velocity.y * (double)rec.Velocity.y;
    lengthSq += (double)rec.Velocity.z * (double)rec.Velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.AngularVelocity = RandomInsideSphere(speed);
    parms.OwnerID = rec.OwnerID;

    mineObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->Arm();                                                     // FUN_06cf3560

    m_Mines.Append(obj);

    // The CREATEMINE record; every default of retail's inlined ctor but +0x44 is
    // overwritten.
    ServerCreateProjectileInfo info;
    info.ObjID = parms.ID;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;
    info.Pad0e = 0;
    info.Position = parms.Pos;
    Server_MatrixToQuat(info.Orientation, parms.Orient);
    info.Velocity = parms.Velocity;
    info.AngularVelocity = parms.AngularVelocity;
    info.OwnerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->Next; player != head; player = player->Next)
        player->View.CreateMineForPlayer(&info, obj);
}

SrvAsteroid::CSrvMedMine* CStarSystem::CreateMedMine(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedMine* const obj = new SrvAsteroid::CSrvMedMine();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// StarSystem::CreateCounterMeasure -- retail FUN_06d092c0, from
// SrvCounterMeasureDropper::launch. CreateMine's body with different FDUMP lines (the id
// text still says "new mine", retail's string), the (& 0x17) narrowing, DivertMissiles
// after EnterSystem, m_CounterMeasures, and the countermeasure notifier.
void CStarSystem::CreateCounterMeasure(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x401,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    ::CSrvCounterMeasure* const obj = new ::CSrvCounterMeasure();          // FUN_06ce6170

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CCounterMeasure* const cmObject = obj->Ccountermeasure();

    CCounterMeasure::CreateParms parms;

    parms.ID = maker->AllocateObjectID();
    if ((parms.ID & 0x3fffffff) == 0)
    {
        // The wrapper built above is neither entered nor freed.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x419,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.ObjDB = this;
    parms.OwnerPlayer = 0;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;

    // As in CreateMine (x87, double precision).
    double lengthSq = (double)rec.Velocity.x * (double)rec.Velocity.x +
                      (double)rec.Velocity.y * (double)rec.Velocity.y;
    lengthSq += (double)rec.Velocity.z * (double)rec.Velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.AngularVelocity = RandomInsideSphere(speed);
    parms.OwnerID = rec.OwnerID;

    cmObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->DivertMissiles();                                         // FUN_06ce6300

    m_CounterMeasures.Append(obj);

    ServerCreateProjectileInfo info;
    info.ObjID = parms.ID;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;
    info.Pad0e = 0;
    info.Position = parms.Pos;
    Server_MatrixToQuat(info.Orientation, parms.Orient);
    info.Velocity = parms.Velocity;
    info.AngularVelocity = parms.AngularVelocity;
    info.OwnerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->Next; player != head; player = player->Next)
        player->View.CreateCounterForPlayer(&info, obj);
}

// StarSystem::CreateGuided -- retail FUN_06d09640, from SrvGun::LaunchGuided. Unlike
// CreateMine, the id is allocated and the target looked up BEFORE the wrapper is built.
void CStarSystem::CreateGuided(ServerLaunchRecord const& rec)
{
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    if (maker == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x446,
              "Failed to get instance of global ID maker.\n");
        return;
    }

    unsigned int const id = maker->AllocateObjectID();
    if ((id & 0x3fffffff) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x44d,
              "Failed to allocate valid, dynamic ID for guided object.\n");
        return;
    }

    // The lock target.
    CSrvGameObject* const target = FindObject(rec.TargetID);

    CSrvGuided* const obj = new CSrvGuided();                           // FUN_06cf3ce0

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CGuided* const guidedObject = obj->Cguided();

    CGuided::CreateParms parms;
    parms.ID = id;
    parms.ObjDB = this;
    parms.OwnerPlayer = 0;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;
    parms.OwnerID = rec.OwnerID;
    parms.Target = static_cast<IObjRW*>(target);
    parms.SubTarget = rec.TargetSubID;

    guidedObject->Init(parms);

    m_GuidedMunitions.Append(obj);

    obj->EnterSystem(this, nullptr);
    obj->Arm();

    std::vector<CSrvGameObject*> spawned;
    spawned.push_back(obj);

    ServerCreateGuidedInfo info;
    info.ObjID = parms.ID;
    info.Position = parms.Pos;
    Server_MatrixToQuat(info.Orientation, parms.Orient);
    info.TargetID = rec.TargetID;
    info.TargetSubObjID = rec.TargetSubID;
    info.Pad26 = 0;
    info.ArchetypeNickname = arch->GetID();
    info.OwnerPlayer = 0;
    info.OwnerID = rec.OwnerID;
    info.SubObjID = rec.EquipID;
    info.Pad36 = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->Next; player != head; player = player->Next)
    {
        CSrvGameObject* const* const first = &spawned[0];
        player->View.CreateGuidedForPlayer(&info, first, first + spawned.size());
    }

    // A live CEqObj target with a behavior interface hears of the incoming missile (event 6,
    // {owner id, missile id}).
    if (target == nullptr || target->IsDestroyed())
        return;

    CObject* const raw = target->GetCObject();
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return;

    IBehaviorManager* const behavior = static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorMissileLaunchedEvent missileBlock;
    missileBlock.OwnerID = rec.OwnerID;
    missileBlock.MissileID = id;
    BehaviorManagerEvent missileEvent;
    missileEvent.EventType = BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED;
    missileEvent.Data = &missileBlock;
    behavior->OnEvent(&missileEvent);
}

// StarSystem::CreateBullet -- retail FUN_06d099e0, one gun round from
// SrvGun::LaunchBullets. No player view or controller hears of it here: the client builds
// its own rounds from the FIREWEAPON notify (FUN_06d0e2e0).
void CStarSystem::CreateBullet(ServerBulletRecord const& rec)
{
    CSrvBullet* const obj = new CSrvBullet();

    Archetype::CMunitionArchetype* const arch = const_cast<Archetype::CMunitionArchetype*>(rec.Arch);
    arch->Load();
    obj->Create(arch);                                              // FUN_06cf4d40
    arch->Release();

    CBeam* const beam = obj->Cbeam();

    // Every field is written here; retail inlines the ctor away.
    CProjectile::CreateParms parms;
    parms.ID = 0;
    parms.ObjDB = this;
    parms.OwnerPlayer = 0;
    parms.HitPts = -1.0f;
    parms.Pos = rec.Position;
    parms.Orient = rec.Orientation;
    parms.Velocity = rec.Velocity;
    parms.AngularVelocity = Vector{0.0f, 0.0f, 0.0f};
    parms.MarkedByPlayerID = 0;
    parms.OwnerID = rec.OwnerID;
    // Rec.EquipId is not read.

    beam->Init(parms);
    obj->EnterSystem(this, nullptr);

    m_Beams.Append(obj);
}

// StarSystem::CreateMedAsteroid / CreateMedMine -- retail FUN_06d09bb0 / FUN_06d09c80.
// See StarSystem.h. No test of find()'s answer: the object is entered either way.
SrvAsteroid::CSrvMedAsteroid* CStarSystem::CreateMedAsteroid(unsigned int const& objID)
{
    SrvAsteroid::CSrvMedAsteroid* const obj = new SrvAsteroid::CSrvMedAsteroid();
    m_MedAsteroids.Append(obj);
    obj->Find(objID);
    obj->EnterSystem(this, nullptr);
    return obj;
}

// Helpers local to this file.
namespace
{
    // The loadout's items into the still-empty Equipment of CreateSolar's and CreateShip's
    // parms: VC6's vector operator=, of which only the reallocating branch for a non-empty
    // source can run (an exactly-sized new block, End = Cap). Loadout::Get's result is not
    // tested; a zero id leaves Equipment empty.
    void CopyLoadout(EquipDescVector& equipment, unsigned int loadoutID)
    {
        if (loadoutID == 0)
            return;
        Loadout::Map const* const map = Loadout::Get(loadoutID);
        int const count = (int)map->Items.size();
        if (count <= 0)
            return;
        EquipDesc* const block =
            static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
        EquipDesc* dest = block;
        for (int index = 0; index < count; ++index)
        {
            new (dest) EquipDesc(map->Items[(size_t)index]);
            ++dest;
        }
        equipment.SetBegin(block);
        equipment.SetEnd(dest);
        equipment.SetCap(dest);
    }
} // namespace

// StarSystem::LoadObject -- retail FUN_06d09d60. See StarSystem.h.
// Retail inlines the CreateParms ctor and dtor. Fields the inlined ctor leaves alone are
// zeroed here (retail leaves stack garbage for CSolar::ReadObj to overwrite).
// ContinualAnims (+0xe4) is filled by ReadObj, one name per "anim" key, and freed by the
// parms' destructor after CSolar::init.
CSrvGameObject* CStarSystem::LoadObject(INIReader& reader)
{
    CSolar::CreateParms parms;
    parms.MarkedByPlayerID = 0;
    parms.DockingBaseID = 0;
    parms.VibeID = 0;
    parms.SpaceCostume.PartIDs[0] = 0;                             // FUN_06d0a060
    parms.SpaceCostume.PartIDs[1] = 0;
    parms.SpaceCostume.PartIDs[2] = 0;
    parms.SpaceCostume.PartIDs[3] = 0;
    for (int index = 0; index < 8; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = 0;
    parms.SpaceCostume.AccessoryCount = 0;
    parms.VoiceID = 0;
    parms.NicknameSrc.ID = 0;                                      // ID_String::clear
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;                                    // ID_String::clear
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;                                          // ID_String::clear
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    // The bool result is not read.
    Archetype::CSolarArchetype* arch = nullptr;
    CSolar::ReadObj(reader, arch, parms);
    // Set after ReadObj and before the archetype test; CSolar::init's connect() hands it to
    // init_physics.
    parms.ObjDB = this;

    ::CSrvSolar* wrapper = nullptr;
    if (arch == nullptr)
        return wrapper;

    arch->Load();
    wrapper = new ::CSrvSolar();                                   // FUN_06d02b70
    wrapper->Create(arch);
    wrapper->Csolar()->Init(parms);

    m_Solars.Append(wrapper);

    arch->Release();
    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    return wrapper;
}

// StarSystem::CreateSolar -- retail FUN_06d0a200. See StarSystem.h.
::CSrvSolar* CStarSystem::CreateSolar(CSolarCreateInfo& req)
{
    ::CSrvSolar* const wrapper = new ::CSrvSolar();

    // No null test on the archetype.
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(req.ArchetypeNickname);
    arch->Load();
    wrapper->Create(arch);
    arch->Release();

    CObject* const raw = wrapper->GetCObject();
    CSolar* const cs = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

    // FUN_06d0a770's values: VibeId -1, the accessory ids (+0x74..+0x93) not written.
    CSolar::CreateParms parms;
    parms.SetEqObjDefaults();

    parms.NicknameSrc.Clear();
    parms.VisitValue = 0;
    reinterpret_cast<IDString&>(parms.ParentNicknameID).Clear();
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    reinterpret_cast<IDString&>(parms.DestGateID).Clear();
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    parms.HitPts = (float)req.HitPts;
    parms.ID = req.ObjID;
    parms.ObjDB = this;
    parms.Pos = req.Position;
    parms.OwnerPlayer = 0;
    Server_QuatToMatrix(parms.Orient, req.Orientation);            // DAT_06d8da08 vt +0x54

    // Req.DockingBaseId feeds both DockingBaseId and dockWithBaseID.
    parms.VisitValue = req.VisitValue;
    parms.DockingBaseID = req.DockingBaseID;
    parms.DockWithBaseID = req.DockingBaseID;
    parms.VibeID = (unsigned int)req.VibeGroupID;
    parms.SpaceCostume.PartIDs[0] = req.CostumeHead;
    parms.VoiceID = req.VoiceID;
    parms.SpaceCostume.PartIDs[1] = req.CostumeBody;
    parms.SpaceCostume.PartIDs[2] = req.CostumeLeftHand;
    parms.SpaceCostume.PartIDs[3] = req.CostumeRightHand;
    parms.SpaceCostume.AccessoryCount = req.CostumeAccessoryCount;
    // Signed loop, no clamp to the 8 slots.
    for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = req.CostumeAccessory[index];

    CopyLoadout(parms.Equipment, req.LoadoutID);
    parms.Equipment.Append(req.Equipment);

    parms.ArchGroupDescs = req.CollisionGroups;

    parms.NicknameSrc = req.NicknameSrc;
    parms.Destructible = 1;
    parms.Dynamic = req.Dynamic;
    cs->Init(parms);

    if ((req.MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    m_Solars.Append(wrapper);

    // The spatial partition's single add, with the record load() bulk-adds.
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket != nullptr)
    {
        CObject* const bucketRaw = wrapper->GetCObject();
        CSolar* const bucketSolar = ObjectCast<CSolar>(bucketRaw, CObject::CLASS_SOLAR);
        float const radius = bucketSolar->GetRadius();
        Vector const& position = wrapper->GetPosition();
        SpatialEntry entry;
        entry.Position = position;
        entry.Radius = radius;
        entry.Object = static_cast<IObjRW*>(wrapper);
        bucket->Add(&entry);
    }

    cs->EnableCollisionsR(true);

    // Every player of this system; the request is patched per player.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->Next; player != head; player = player->Next)
    {
        req.MarkedBy = wrapper->IsMarkedBy(player->View.GetPlayerID()) ? 1u : 0u;
        req.VibeOtherGroupID = g_Players[player->View.GetPlayerID()].GetRepVibe();
        player->View.CreateSolarForPlayer(&req, wrapper);
    }

    return wrapper;
}

// StarSystem::CreateShip -- retail FUN_06d0a880. See StarSystem.h.
::CSrvShip* CStarSystem::CreateShip(CShipCreateRequest const& req)
{
    ::CSrvShip* const wrapper = new ::CSrvShip();                           // FUN_06d00e80

    CShipCreateInfo copy(static_cast<CShipCreateInfo const&>(req));

    CShip* cs = nullptr;
    if (copy.OwnerPlayer != 0 && SinglePlayer())
    {
        // Single player: the client's own ship already exists; find it by the request's id
        // (not the copy's).
        wrapper->Find(req.ObjID);
        CObject* const raw = wrapper->GetCObject();
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    }
    else
    {
        // No null test on the archetype.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(copy.ArchetypeNickname);
        arch->Load();
        wrapper->Create(arch);
        arch->Release();

        CObject* const raw = wrapper->GetCObject();
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        // FUN_06d0a770's values (see CreateSolar), then the CShip tail. The CEqObj tail
        // +0xb8 .. +0xe4 is stack garbage in retail; CShip::init does not read it.
        CShip::CreateParms parms;
        parms.SetEqObjDefaults();
        parms.FieldE8 = 0;
        parms.GroupNameID = 0;
        parms.Rank = 0;
        parms.UsingTradelane = 0;

        parms.HitPts = (float)copy.HitPts;
        parms.OwnerPlayer = copy.OwnerPlayer;
        parms.ID = copy.ObjID;
        parms.Pos = copy.Position;
        parms.ObjDB = this;
        Server_QuatToMatrix(parms.Orient, copy.Orientation);
        parms.Velocity = copy.Velocity;
        parms.AngularVelocity = copy.AngularVelocity;
        parms.VibeID = (unsigned int)copy.VibeGroupID;
        parms.UsingTradelane = copy.UsingTradelane;
        parms.SpaceCostume.PartIDs[0] = copy.CostumeHead;
        parms.VoiceID = copy.VoiceID;
        parms.SpaceCostume.PartIDs[3] = copy.CostumeRightHand;
        parms.Rank = copy.ReputationRank;
        parms.SpaceCostume.PartIDs[2] = copy.CostumeLeftHand;
        parms.SpaceCostume.PartIDs[1] = copy.CostumeBody;
        parms.SpaceCostume.AccessoryCount = copy.CostumeAccessoryCount;
        // Signed loop, no clamp to the 8 slots.
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
            parms.SpaceCostume.AccessoryIDs[index] = copy.CostumeAccessory[index];

        CopyLoadout(parms.Equipment, copy.LoadoutID);
        parms.Equipment.Append(copy.Equipment);

        parms.ArchGroupDescs = copy.CollisionGroups;

        parms.GroupNameID = copy.GroupNameID;
        parms.DockingBaseID = copy.DockingBaseID;
        cs->Init(parms);

        // The owner's player group id into CShip::GroupId.
        if (copy.OwnerPlayer != 0)
        {
            CPlayerGroup* const group =
                g_Players[copy.OwnerPlayer].GetGroup();
            if (group != nullptr)
            {
                unsigned int const groupID = group->GetID();
                cs->SetGroupID(groupID);
            }
        }
    }

    ::CSrvShip::EquipState state;
    state.EquipIDs = req.EquipIDs;
    state.Data = req.EquipStateData;

    if ((req.MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->SetEquipState(state);                               // FUN_06d010e0

    m_Ships.Append(wrapper);

    if (!SinglePlayer() || copy.OwnerPlayer == 0)
        cs->EnableCollisionsR(true);

    // Every player of this system but the owner.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->Next; player != head; player = player->Next)
    {
        if (player->View.GetPlayerID() == copy.OwnerPlayer)
            continue;
        copy.MarkedBy = wrapper->IsMarkedBy(player->View.GetPlayerID()) ? 1u : 0u;
        player->View.CreateShipForPlayer(&copy, wrapper);
    }

    return wrapper;
}

// StarSystem::OnObjectDestroyed -- retail FUN_06d0b160. See StarSystem.h.
void CStarSystem::OnObjectDestroyed(CSrvGameObject* obj, int kind)
{
    // No null test on Obj; OwnerPlayer read through the (& 3) narrowing unguarded.
    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();

    if (sessionID != 0)
    {
        // Computed BEFORE the slot lookup.
        unsigned int const objID = obj->GetID();

        PlayerSlot* const slot = PlayerDB_GetPlayer(sessionID);

        // Only when the destroyed object IS the session's current ship.
        if (slot != nullptr && slot->GetShipObjectID() == objID)
        {
            slot->TerminateTrade();
            // Retail passes true: the partner's inbound
            // entry is dropped too.
            slot->CancelTradeRequest(/*bDropPartnerEntry*/true);
            // Only Kind == 1 zeroes the health.
            if (kind == DESTROY_FUSE)
                slot->SetRelativeHealth(0.0f, /*bNotify*/false);
            slot->SetShipObjectID(0);
            pub::Controller::SpaceExitMessage payload;
            payload.SystemID = slot->GetSystemID();
            payload.PlayerID = sessionID;
            Server_ControllerDispatch(0, pub::Controller::Message::SPACE_EXIT, &payload);
        }
    }

    // Unconditionally, every player in this system is told. No null test on the sentinel
    // or a node.
    {
        for (SystemPlayerNode* node = m_PlayerListHead->Next;
             node != m_PlayerListHead; node = node->Next) {
            node->View.OnObjectDestroyed(obj, kind);
        }
    }
}

// StarSystem::explode -- retail FUN_06d0b260. See StarSystem.h for the outline.
void CStarSystem::Explode(ExplosionDamageEvent const& blast)
{
    CSrvGameObject* const inflictor = FindObject(blast.InflictorID);

    // Up to 0x3c parts in the blast sphere.
    CObject* parts[0x3c];
    int const count = PhySys::FindSphereCollisions(m_SystemInfo->NicknameID, blast.Position,
                                                   blast.ExplosionArch->Radius, parts, 0x3c);

    // Reserve only for a non-zero count; a negative count clamps to 0.
    std::vector<CObject*> roots;
    if (count != 0)
        roots.reserve(count < 0 ? 0 : (size_t)count);

    // Parts of the skipped collision group are left out; the rest go in by root.
    for (int index = 0; index < count; ++index) {
        char const* const group = PhySys::GetCollisionGroup(parts[index]);
        if (blast.SkipCollisionGroup != nullptr && group != nullptr &&
            _stricmp(blast.SkipCollisionGroup, group) == 0)
            continue;
        roots.push_back(GetRoot(parts[index]));
    }

    Archetype::Explosion const* const explosion = blast.ExplosionArch;

    // The damage pass, when there is hull or energy damage.
    if (explosion->HullDamage > 0.0f || explosion->EnergyDamage > 0.0f) {
        // The ids already damaged.
        std::vector<unsigned int> damaged;

        for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
            CObject* const root = *it;
            if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
                continue;
            unsigned int const id = static_cast<CSimple*>(root)->GetID();
            // Not the exploding object itself.
            if (id == blast.ExplodingObjID)
                continue;
            // Each object once.
            if (std::find(damaged.begin(), damaged.end(), id) != damaged.end())
                continue;
            damaged.push_back(id);

            CSrvGameObject* const obj = FindObject(id);
            if (obj == nullptr)
                continue;
            if (obj->IsDestroyed())
                continue;
            // Player-on-player damage is skipped unless DAT_06d88a80 is set.
            if (g_AllowPvp == 0 && inflictor != nullptr && inflictor->IsPlayer() &&
                obj->IsPlayer())
                continue;

            DamageList damage;
            damage.SetCause(blast.Cause);
            damage.SetInflictorID(blast.InflictorID);
            // Read through the (& 3) narrowing with no null test, as retail does.
            if (inflictor != nullptr)
                damage.SetInflictorOwnerPlayer(inflictor->Csimple()->GetOwnerPlayer());

            obj->ExplosionHit(blast, damage);
            obj->ApplyDamageList(damage);
        }
    }

    // The impulse pass; skipped only when the impulse is exactly 0.
    if (explosion->Impulse == 0.0f)
        return;
    std::vector<unsigned int> pushed;

    for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
        CObject* const root = *it;
        if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        // Players' objects are not pushed.
        if (simple->GetOwnerPlayer() != 0)
            continue;
        // Unlike the damage pass the insert's answer is NOT tested, so an object whose
        // several parts were in range is pushed once per part (retail).
        if (std::find(pushed.begin(), pushed.end(), simple->GetID()) == pushed.end())
            pushed.push_back(simple->GetID());

        Vector const center = root->GetCenterOfMass();
        Vector dir;
        dir.x = center.x - blast.Position.x;
        dir.y = center.y - blast.Position.y;
        dir.z = center.z - blast.Position.z;

        // Retail's order: y*y + z*z, then + x*x. A zero length gets a random direction.
        float const lengthSq = (dir.y * dir.y + dir.z * dir.z) + dir.x * dir.x;
        if (!(lengthSq == 0.0f)) {
            float const inverse = 1.0f / sqrtf(lengthSq);
            dir.x = dir.x * inverse;
            dir.y = dir.y * inverse;
            dir.z = dir.z * inverse;
        } else {
            dir = RandomOnUnitSphere();
        }

        float const impulse = blast.ExplosionArch->Impulse;
        dir.x = dir.x * impulse;
        dir.y = dir.y * impulse;
        dir.z = dir.z * impulse;

        // Only with a physics body.
        if (root->GetBodyPtr() != nullptr)
            PhySys::AddImpulseAtPoint(root, dir, blast.Position);
    }
}

// ===========================================================================
// FUN_06d0b800 -- StarSystem::DamageObject(IObjRW*, DamageList&). Three callers,
// all thiscall on a StarSystem: .text:06ceb4bf, .text:06ceef18, .text:06cf28bb.
// Retail reuses the incoming param_1 stack slot as scratch for the owner id it hands
// to PlayerDB::is_valid, and the allocator byte read from the param_2 slot is an
// MSVC6 allocator<> temporary with no value.
// ===========================================================================
void CStarSystem::DamageObject(CSrvGameObject* obj, DamageList* damage)
{
    // No null test on the system, the object or the damage list.

    if (damage->Entries.empty())
        return;

    unsigned int const objID = obj->GetID();

    // -----------------------------------------------------------------------
    // Part 1 -- mirror the damage into the owning player's PlayerData, only when
    // the damaged object is that player's current ship.
    // -----------------------------------------------------------------------
    // Read through the CSimple narrowing with no null test.
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    CObject* const raw = obj->Cobj();
    // 0x103 is common to CLASS_SOLAR, CLASS_SHIP and CLASS_LOOT and absent from
    // CLASS_ASTEROID: "is a CEqObj".
    CEqObj* const eqObj = ObjectCast<CEqObj>(raw, CObject::CLASS_EQ_OBJ);

    bool const mirror =
        g_Players.IsValid(ownerPlayer) &&
        g_Players[ownerPlayer].GetShipObjectID() == objID &&
        eqObj != nullptr;

    if (mirror) {
        PlayerSlot& slot = g_Players[ownerPlayer];
        for (std::list<DamageEntry>::const_iterator it = damage->Entries.begin();
             it != damage->Entries.end(); ++it) {
            DamageEntry const& entry = *it;

            if (SubObjectID::IsEquipID(entry.SubObjID)) {
                // DamageEntry::Fate (entry +0x08): still there, or gone.
                if (entry.Fate == DamageEntry::SubObjFate::NONE) {
                    // The live equip describes itself into the player's own list.
                    EquipDesc desc;
                    CEquip* const equip =
                        eqObj->GetEquipManager().FindByID(entry.SubObjID);
                    if (equip == nullptr)
                        continue;
                    // CEquip::GetEquipDesc (vt+0x28).
                    if (!equip->GetEquipDesc(desc))
                        continue;
                    // The fifth argument is Desc+0x0c (equipped), so damage keeps the
                    // mount state; retail's sixth argument is an unused zero, omitted.
                    slot.ModifyEquipment(desc.GetID(), desc.GetHardpoint(), desc.GetCount(),
                                          desc.GetStatus(), desc.IsEquipped());
                } else {
                    slot.RemoveEquipment(entry.SubObjID, -1,
                                          /*bNotify*/false);
                }
            } else if (SubObjectID::IsArchGroupID(entry.SubObjID)) {
                // A collision group stores the group's current relative health
                // (CArchGroup::GetRelativeHealth, rounded to float), not the entry's
                // hit points.
                ArchGroup* const group =
                    eqObj->GetArchGroups().FindByID(entry.SubObjID);
                if (group == nullptr)
                    continue;
                slot.SetCollisionGroupHealth(entry.SubObjID,
                                                (float)group->GetRelativeHealth());
            } else if (entry.SubObjID == SUBOBJ_ID_ROOT) {
                // The hull lands in m_RelativeHealth.
                slot.SetRelativeHealth(eqObj->GetRelativeHealth(),
                                         /*bNotify*/false);
            }
        }
    }

    // -----------------------------------------------------------------------
    // Part 2 -- build the reduced list and tell every player in this system.
    // -----------------------------------------------------------------------

    // Empty; the cause (+0x10) stays 0 here, unlike the 0x19 the observer update writes.
    DamageList reduced;

    // Only a solar (CLASS_SOLAR, 0x303) gets a reduced list: the entries whose
    // sub-object was actually destroyed or separated.
    bool const isSolar =
        raw != nullptr && IsObjectClass(raw, CObject::CLASS_SOLAR);
    if (isSolar) {
        for (std::list<DamageEntry>::const_iterator it = damage->Entries.begin();
             it != damage->Entries.end(); ++it) {
            if (it->Fate != DamageEntry::SubObjFate::NONE)
                reduced.Entries.push_back(*it);
        }
        reduced.Count = (int)reduced.Entries.size();
    }

    // Fan out over StarSystem::m_PlayerListHead (+0xc); each node's Observer is
    // embedded at node+0x08 (an address, not a load). No null test on the head or a
    // node; the walk stops only at the sentinel.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->Next; node != head; node = node->Next) {
        node->View.DamageObject(objID, damage, &reduced);
    }
}

// FUN_06d0d500 -- StarSystem::MunitionCollision. See StarSystem.h for the record.
void CStarSystem::MunitionCollision(SPMunitionCollisionInfo const& info)
{
    CSrvGameObject* const target = FindObject(info.ObjectID);
    CSrvGameObject* const shooter = FindObject(info.AttackerID);

    // Without PvP (DAT_06d88a80), a player's shot at a missing or player target ends here.
    if (g_AllowPvp == 0 && shooter != nullptr && shooter->IsPlayer())
    {
        if (target == nullptr)
            return;
        if (target->IsPlayer())
            return;
    }

    if (target == nullptr)
        return;
    if (target->IsDestroyed())
        return;

    // GetEquipment's result is not tested in retail.
    MunitionImpact impact;
    impact.ShooterID = 0;
    impact.Munition = nullptr;
    impact.SubObjID = SUBOBJ_ID_NONE;
    Archetype::CEquipmentArchetype* const munitionArch = Archetype::GetEquipment(info.ProjectileArchID);
    // Retail (06d0d5a4) uses the lookup as a Munition without a test; the port ignores a
    // report whose projectile archetype is not a munition.
    if (munitionArch == nullptr || munitionArch->GetClassType() != Archetype::A_CLASS_MUNITION)
        return;
    impact.Munition = static_cast<Archetype::CMunitionArchetype const*>(munitionArch);
    impact.ShooterID = info.AttackerID;
    impact.SubObjID = info.SubObjID;
    std::memcpy(&impact.HitPos, &info.HitPosX, sizeof(Vector));

    DamageList damage;

    // The cause from the munition's type: BULLET (0x2000000) -> 2, GUIDED (0x1000000) -> 3,
    // anything else -> 1.
    unsigned int const objectType = munitionArch->ObjectType;
    if (objectType == OBJ_BULLET)
        damage.SetCause(DamageCause::GUN);
    else
        damage.SetCause((objectType == OBJ_GUIDED) ? DamageCause::GUIDED_HIT : DamageCause::COLLISION);

    damage.SetInflictorID(info.AttackerID);

    // Not null-tested after the (& 3) narrowing.
    if (shooter != nullptr)
        damage.SetInflictorOwnerPlayer(shooter->Csimple()->GetOwnerPlayer());

    target->MunitionHit(impact, damage);
    target->ApplyDamageList(damage);
}

// FUN_06d0d6e0.
void CStarSystem::BadlandsCollision(SPBadLandsObjCollisionInfo const& info)
{
    CSrvGameObject* const obj = FindObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (obj->IsInvincible())
        return;
    obj->Destroy(DESTROY_FUSE, info.BadLandsObjID);
}

// FUN_06d0d730.
void CStarSystem::CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target)
{
    CSrvGameObject* const source = FindObject(rec.SourceID);

    // Without PvP (DAT_06d88a80), a player source never damages a player target.
    if (g_AllowPvp == 0 && source != nullptr && source->IsPlayer())
    {
        if (target == nullptr)
            return;
        if (target->IsPlayer())
            return;
    }
    if (target == nullptr)
        return;
    if (target->IsDestroyed())
        return;

    // Byte +0x0c is the low byte of this function's own first argument slot, i.e. of the
    // Rec POINTER; retail never writes a value of its own there. Reproduced as read.
    SubObjDamage hit;
    hit.InflictorID = rec.SourceID;
    hit.SubObjID = rec.TargetSubObjID;
    hit.Damage = rec.Damage;
    hit.Field_0x0c = (unsigned char)(reinterpret_cast<uintptr_t>(&rec) & 0xff);

    // Collision; the owner player read through the narrowing without a null test.
    DamageList damage;
    damage.Cause = DamageCause::COLLISION;
    damage.InflictorID = rec.SourceID;
    damage.InflictorOwner = 0;
    if (source != nullptr)
        damage.InflictorOwner = source->Csimple()->GetOwnerPlayer();

    target->DamageSubObj(hit, damage);
    target->ApplyDamageList(damage);
}

// FUN_06ce3360 (thiscall on the StarSystem; the name is the port's). One side of a PhySys
// collision -> the GameObject wrapper and the sub-object it was hit on. Only caller:
// StarSystem::ProcessCollisions.
void CStarSystem::ResolveCollisionSide(CObject* part, unsigned int partID, CSrvGameObject** outObj,
                                        unsigned short* outSubObjID)
{
    *outObj = nullptr;
    *outSubObjID = SUBOBJ_ID_NONE;

    // The wrapper of the part's root object.
    CSrvGameObject* found = nullptr;
    CObject* const root = GetRoot(part);
    if (root != nullptr)
    {
        unsigned int const classValue = (unsigned int)root->GetObjectClass();
        if ((classValue & CObject::CLASS_SIMPLE) == CObject::CLASS_SIMPLE)
        {
            if ((classValue & CObject::CLASS_BEAM) != CObject::CLASS_BEAM)
            {
                found = FindObject(static_cast<CSimple*>(root)->GetID());   // FUN_06d0c840
            }
            else
            {
                // A beam: node->Data read without a null test, the first whose cobject()
                // is the collided part itself (not the root).
                SystemListNode* node = nullptr;
                while (m_Beams.Traverse(node, true))
                {
                    CSrvGameObject* const data = node->Data;
                    if (data->Cobject() == part)
                    {
                        found = data;
                        break;
                    }
                }
            }
        }
    }

    *outObj = found;
    if (found == nullptr)
        return;

    // Anything but a CEqObj was hit on its root.
    CObject* const obj = found->GetCObject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        *outSubObjID = SUBOBJ_ID_ROOT;
        return;
    }

    // CObject::part_to_inst inlined on the PART; -1 falls back to its own engine instance.
    long inst = part->PartToInst(partID);
    if (inst == -1)
        inst = part->GetIndex();

    CEqObj* const eq = static_cast<CEqObj*>(obj);
    unsigned short const subObjID = eq->InstToSubobjID(inst);
    *outSubObjID = subObjID;

    if (SubObjectID::IsShieldEquipID(subObjID))
        return;

    // A functioning shield takes the hit instead.
    CEShield* const shield = CEShield::Cast(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
    if (shield == nullptr)
        return;
    if (!shield->IsFunctioning())
        return;
    *outSubObjID = shield->GetID();
}

// FUN_06ce34d0 (thiscall on the StarSystem; the name is the port's). The system's collision
// pass: PhySys::GenerateCollisions once per beam, then every event PhySys::GetCollisions
// returns for this system is resolved on both sides and delivered to both wrappers'
// OnCollision. Only caller: the multiplayer tail of StarSystem::update.
void CStarSystem::ProcessCollisions()
{
    // A node that does not make a CBeam passes null.
    SystemListNode* node = nullptr;
    while (m_Beams.Traverse(node, true))
    {
        CBeam* beam = nullptr;
        CSrvGameObject* const data = node->Data;
        if (data != nullptr)
        {
            CObject* const beamObject = data->GetCObject();
            if (beamObject != nullptr && IsObjectClass(beamObject, CObject::CLASS_BEAM))
                beam = static_cast<CBeam*>(beamObject);
        }
        PhySys::GenerateCollisions(beam);
    }

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(m_SystemInfo->NicknameID, begin, end);

    // Retail takes the next element before the dispatch and compares the end after it.
    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        CSrvGameObject* objA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->ObjectA, event->PartIDA, &objA, &subA);
        if (objA == nullptr)
            continue;

        CSrvGameObject* objB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->ObjectB, event->PartIDB, &objB, &subB);
        if (objB == nullptr)
            continue;

        CollisionEvent hitA;
        hitA.SubObjID = subA;
        hitA.Other = objB;
        hitA.OtherSubObjID = subB;
        hitA.Point = event->Point;
        hitA.SurfaceNormal = event->SurfaceNormal;
        hitA.RelativeVelocity = event->RelativeVelocity;
        objA->OnCollision(hitA);

        // Side B: the partners swapped, the point shared, both vectors negated.
        CollisionEvent hitB;
        hitB.SubObjID = subB;
        hitB.Other = objA;
        hitB.OtherSubObjID = subA;
        hitB.Point = event->Point;
        hitB.SurfaceNormal.x = -event->SurfaceNormal.x;
        hitB.SurfaceNormal.y = -event->SurfaceNormal.y;
        hitB.SurfaceNormal.z = -event->SurfaceNormal.z;
        hitB.RelativeVelocity.x = -event->RelativeVelocity.x;
        hitB.RelativeVelocity.y = -event->RelativeVelocity.y;
        hitB.RelativeVelocity.z = -event->RelativeVelocity.z;
        objB->OnCollision(hitB);
    }
}

// FUN_06d0d9b0. See StarSystem.h for the map.
void CStarSystem::SpawnMinedLoot(Vector const& pos, unsigned int containerArchID,
                                  unsigned int contentsArchID, int count)
{
    // Bytes +0x6a/+0x6b of the record are never written.
    FLootRecord rec;
    rec.Arch = nullptr;
    rec.HitPts = 0.0f;
    rec.ContentsHitPts = 0.0f;
    rec.Count = 0;
    rec.MarkForPlayer = 0;
    rec.NameID = 0;
    rec.CanAITractor = 1;
    rec.Mission = 0;

    // Allocated before any archetype is looked up, so spent even on the early outs.
    rec.ID = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(contentsArchID);
    if (contents == nullptr)
        return;
    rec.ContentsArch = contents;
    rec.ContentsHitPts = contents->HitPts;
    rec.Count = count;

    // A zero or unknown container falls back to the contents' loot appearance.
    Archetype::CEquipmentArchetype* container = nullptr;
    if (containerArchID != 0)
        container = Archetype::GetEquipment(containerArchID);
    if (container == nullptr)
    {
        container = contents->GetLootAppearance();
        if (container == nullptr)
            return;
    }
    rec.Arch = container;
    rec.HitPts = container->HitPts;

    rec.Position = pos;

    rec.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                             0.0f, 1.0f, 0.0f,
                             0.0f, 0.0f, 1.0f);

    rec.Velocity = RandomInsideSphere(20.0f);

    rec.AngularVelocity = RandomInsideSphere(3.0f);

    CreateLoot(0, 3, &rec, 1);                                    // FUN_06d08a40
}

// ===========================================================================
// StarSystem as IObjDB -- the four slots of .rdata:06d67cd0.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // FUN_06d0dd50 (cdecl), on the two pointers of slot 0's ObjDBCursor: the node last returned
    // (a SystemListNode) and its list (a CObjectList). A walk already running in ANOTHER list
    // returns null at once, cursor untouched. With filter, a non-zero get_type result or no
    // common bit skips the node (retail uses the filter stack slot as get_type's out
    // parameter). A null Data ends this list's walk like running off its end.
    CSrvGameObject* StarSystem_ObjDBStep(unsigned int mask, CObjectList* list,
                                            void** cursorNode,
                                            void** cursorList, bool filter)
    {
        if (*cursorList != nullptr && *cursorList != list)
            return nullptr;

        SystemListNode* node = static_cast<SystemListNode*>(*cursorNode);
        CSrvGameObject* data = nullptr;
        for (;;) {
            node = (node == nullptr) ? list->m_Head : node->Next;
            if (node == nullptr) {
                data = nullptr;
                break;
            }
            data = node->Data;
            if (filter) {
                unsigned int bits = 0;
                if (data->GetType(bits) != 0)
                    continue;
                if ((bits & mask) == 0)
                    continue;
            }
            if (data == nullptr)
                break;
            *cursorNode = node;
            *cursorList = list;
            return data;
        }
        *cursorNode = nullptr;
        *cursorList = nullptr;
        return data;
    }
} // namespace

// Slot 0 -- FUN_06d0dde0. Each list is tried when its mask test passes, in this order; the
// first object found wins. Ships and solars are filtered unless the mask covers their
// whole group; the rest are unfiltered.
IObjRW* __thiscall CStarSystem::GetNext(ObjDBCursor* cursor)
{
    CSrvGameObject* found = nullptr;

    unsigned int mask = cursor->Mask;
    if ((mask & OBJ_SHIP_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Ships, &cursor->Node, &cursor->List,
                                     (mask & OBJ_SHIP_MASK) != OBJ_SHIP_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Solars, &cursor->Node, &cursor->List,
                                     (mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_LOOT) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Loot, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_GUIDED) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_GuidedMunitions, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_BULLET) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Beams, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_MINE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Mines, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_COUNTERMEASURE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_CounterMeasures, &cursor->Node, &cursor->List, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->Mask;
    if ((mask & OBJ_ASTEROID) != 0)
        found = StarSystem_ObjDBStep(mask, &m_MedAsteroids, &cursor->Node, &cursor->List, false);
    return found;
}
