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
        node = (node == nullptr) ? m_Solars.m_Head : node->next;
        if (node == nullptr)
            return false;
        if (node->data == obj)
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
    request.ownerID = sourceObjID;
    request.kind = (unsigned int)mode;
    request.markedBy = 0;
    request.temporary = 0;
    request.items = items;
    request.count = (unsigned char)count;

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
            obj->Create(const_cast<Archetype::CEquipmentArchetype*>(record->arch));

            CLoot* const lootObject = obj->Cloot();

            // FUN_06d08e20's defaults come from the member initialisers.
            CLoot::CreateParms parms;
            parms.markedByPlayerID = 0;
            parms.id = record->id;
            parms.objDB = this;
            parms.hitPts = record->hitPts;
            parms.pos = record->position;
            parms.ownerPlayer = 0;
            parms.orient = record->orientation;
            parms.velocity = record->velocity;
            parms.angularVelocity = record->angularVelocity;
            parms.ownerID = sourceObjID;
            parms.units = (unsigned int)record->count;
            parms.nameID = (int)record->nameID;
            parms.contentsArch = record->contentsArch;
            parms.temporary = record->mission != 0;
            parms.contentsHitPts = record->contentsHitPts;
            parms.canAITractor = record->canAITractor != 0;

            lootObject->Init(parms);

            if ((record->markForPlayer & 0x3fffffff) != 0)
                obj->MarkForPlayer(record->markForPlayer, 1);

            obj->EnterSystem(this, nullptr);

            m_Loot.Append(obj);

            spawned.push_back(obj);

            // Controller message 0x2b. The field names are what the stores say; retail
            // names none.
            struct ControllerMsg2B {
                unsigned int lootID;
                unsigned int sourceObjID;
                unsigned int goodID;
                int count;
            } msg;
            msg.lootID = parms.id;
            msg.sourceObjID = sourceObjID;
            msg.goodID = Arch2Good(record->contentsArch->GetID());
            msg.count = record->count;
            Server_ControllerDispatch(0, pub::Controller::Message::LOOT_SPAWNED, &msg);

            ServerLootDescFill(item, lootObject);                  // FUN_06d07b90

            ++item;
            ++record;
        }
    }

    SystemPlayerNode* node = m_PlayerListHead->next;
    while (node != m_PlayerListHead) {
        CSrvGameObject* const* const first = spawned.empty() ? nullptr : &spawned[0];
        CSrvGameObject* const* const last = first + spawned.size();
        node->view.CreateLootForPlayer(&request, first, last);
        node = node->next;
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

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CMine* const mineObject = obj->Cmine();

    // FUN_06d08e20's defaults are the member initialisers.
    CMine::CreateParms parms;

    parms.id = maker->AllocateObjectID();
    if ((parms.id & 0x3fffffff) == 0)
    {
        // The mine wrapper built above is neither entered nor freed (retail).
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x3c2,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;

    // random_inside_sphere(|Velocity|). x87: (x*x + y*y) + z*z at double precision, the
    // root passed as a float.
    double lengthSq = (double)rec.velocity.x * (double)rec.velocity.x +
                      (double)rec.velocity.y * (double)rec.velocity.y;
    lengthSq += (double)rec.velocity.z * (double)rec.velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.angularVelocity = RandomInsideSphere(speed);
    parms.ownerID = rec.ownerID;

    mineObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->Arm();                                                     // FUN_06cf3560

    m_Mines.Append(obj);

    // The CREATEMINE record; every default of retail's inlined ctor but +0x44 is
    // overwritten.
    ServerCreateProjectileInfo info;
    info.objID = parms.id;
    info.archetypeNickname = arch->GetID();
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad0e = 0;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.velocity = parms.velocity;
    info.angularVelocity = parms.angularVelocity;
    info.ownerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
        player->view.CreateMineForPlayer(&info, obj);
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

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CCounterMeasure* const cmObject = obj->Ccountermeasure();

    CCounterMeasure::CreateParms parms;

    parms.id = maker->AllocateObjectID();
    if ((parms.id & 0x3fffffff) == 0)
    {
        // The wrapper built above is neither entered nor freed.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x419,
              "Failed to allocate valid ID for new mine.\n");
        return;
    }

    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;

    // As in CreateMine (x87, double precision).
    double lengthSq = (double)rec.velocity.x * (double)rec.velocity.x +
                      (double)rec.velocity.y * (double)rec.velocity.y;
    lengthSq += (double)rec.velocity.z * (double)rec.velocity.z;
    float const speed = (float)std::sqrt(lengthSq);
    parms.angularVelocity = RandomInsideSphere(speed);
    parms.ownerID = rec.ownerID;

    cmObject->Init(parms);
    obj->EnterSystem(this, nullptr);
    obj->DivertMissiles();                                         // FUN_06ce6300

    m_CounterMeasures.Append(obj);

    ServerCreateProjectileInfo info;
    info.objID = parms.id;
    info.archetypeNickname = arch->GetID();
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad0e = 0;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.velocity = parms.velocity;
    info.angularVelocity = parms.angularVelocity;
    info.ownerPlayer = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
        player->view.CreateCounterForPlayer(&info, obj);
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
    CSrvGameObject* const target = FindObject(rec.targetID);

    CSrvGuided* const obj = new CSrvGuided();                           // FUN_06cf3ce0

    Archetype::CEquipmentArchetype* const arch = const_cast<Archetype::CEquipmentArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);
    arch->Release();

    CGuided* const guidedObject = obj->Cguided();

    CGuided::CreateParms parms;
    parms.id = id;
    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;
    parms.ownerID = rec.ownerID;
    parms.target = static_cast<IObjRW*>(target);
    parms.subTarget = rec.targetSubID;

    guidedObject->Init(parms);

    m_GuidedMunitions.Append(obj);

    obj->EnterSystem(this, nullptr);
    obj->Arm();

    std::vector<CSrvGameObject*> spawned;
    spawned.push_back(obj);

    ServerCreateGuidedInfo info;
    info.objID = parms.id;
    info.position = parms.pos;
    Server_MatrixToQuat(info.orientation, parms.orient);
    info.targetID = rec.targetID;
    info.targetSubObjID = rec.targetSubID;
    info.Pad26 = 0;
    info.archetypeNickname = arch->GetID();
    info.ownerPlayer = 0;
    info.ownerID = rec.ownerID;
    info.subObjID = rec.equipID;
    info.Pad36 = 0;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        CSrvGameObject* const* const first = &spawned[0];
        player->view.CreateGuidedForPlayer(&info, first, first + spawned.size());
    }

    // A live CEqObj target with a behavior interface hears of the incoming missile (event 6,
    // {owner id, missile id}).
    if (target == nullptr || target->IsDestroyed())
        return;

    CObject* const raw = target->m_Object;
    if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_EQ_OBJ))
        return;

    IBehaviorManager* const behavior = static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorMissileLaunchedEvent missileBlock;
    missileBlock.ownerID = rec.ownerID;
    missileBlock.missileID = id;
    BehaviorManagerEvent missileEvent;
    missileEvent.type = BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED;
    missileEvent.data = &missileBlock;
    behavior->OnEvent(&missileEvent);
}

// StarSystem::CreateBullet -- retail FUN_06d099e0, one gun round from
// SrvGun::LaunchBullets. No player view or controller hears of it here: the client builds
// its own rounds from the FIREWEAPON notify (FUN_06d0e2e0).
void CStarSystem::CreateBullet(ServerBulletRecord const& rec)
{
    CSrvBullet* const obj = new CSrvBullet();

    Archetype::CMunitionArchetype* const arch = const_cast<Archetype::CMunitionArchetype*>(rec.arch);
    arch->Load();
    obj->Create(arch);                                              // FUN_06cf4d40
    arch->Release();

    CBeam* const beam = obj->Cbeam();

    // Every field is written here; retail inlines the ctor away.
    CProjectile::CreateParms parms;
    parms.id = 0;
    parms.objDB = this;
    parms.ownerPlayer = 0;
    parms.hitPts = -1.0f;
    parms.pos = rec.position;
    parms.orient = rec.orientation;
    parms.velocity = rec.velocity;
    parms.angularVelocity = Vector{0.0f, 0.0f, 0.0f};
    parms.markedByPlayerID = 0;
    parms.ownerID = rec.ownerID;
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

// StarSystem::LoadObject -- retail FUN_06d09d60. See StarSystem.h.
// Retail inlines the CreateParms ctor and dtor. Fields the inlined ctor leaves alone are
// zeroed here (retail leaves stack garbage for CSolar::ReadObj to overwrite).
// ContinualAnims (+0xe4) is filled by ReadObj, one name per "anim" key, and freed by the
// parms' destructor after CSolar::init.
CSrvGameObject* CStarSystem::LoadObject(INIReader& reader)
{
    CSolar::CreateParms parms;
    parms.markedByPlayerID = 0;
    parms.dockingBaseID = 0;
    parms.vibeID = 0;
    parms.spaceCostume.m_PartIDs[0] = 0;                             // FUN_06d0a060
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    for (int index = 0; index < 8; ++index)
        parms.spaceCostume.m_AccessoryIDs[index] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;
    parms.voiceID = 0;
    parms.nicknameSrc.m_ID = 0;                                      // ID_String::clear
    parms.visitValue = 0;
    parms.parentNicknameID = 0;                                    // ID_String::clear
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    parms.destGateID = 0;                                          // ID_String::clear
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    // The bool result is not read.
    Archetype::CSolarArchetype* arch = nullptr;
    CSolar::ReadObj(reader, arch, parms);
    // Set after ReadObj and before the archetype test; CSolar::init's connect() hands it to
    // init_physics.
    parms.objDB = this;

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
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(req.m_ArchetypeNickname);
    arch->Load();
    wrapper->Create(arch);
    arch->Release();

    CObject* const raw = wrapper->m_Object;
    CSolar* const cs = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

    // FUN_06d0a770's values: VibeId -1, the accessory ids (+0x74..+0x93) not written.
    CSolar::CreateParms parms;
    parms.markedByPlayerID = 0;
    parms.dockingBaseID = 0;
    parms.vibeID = 0xffffffff;
    parms.spaceCostume.m_PartIDs[0] = 0;
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;
    parms.voiceID = 0;

    parms.nicknameSrc.Clear();
    parms.visitValue = 0;
    reinterpret_cast<IDString&>(parms.parentNicknameID).Clear();
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    reinterpret_cast<IDString&>(parms.destGateID).Clear();
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    parms.hitPts = (float)req.m_HitPts;
    parms.id = req.m_ObjID;
    parms.objDB = this;
    parms.pos = req.m_Position;
    parms.ownerPlayer = 0;
    Server_QuatToMatrix(parms.orient, req.m_Orientation);            // DAT_06d8da08 vt +0x54

    // Req.DockingBaseId feeds both DockingBaseId and dockWithBaseID.
    parms.visitValue = req.m_VisitValue;
    parms.dockingBaseID = req.m_DockingBaseID;
    parms.dockWithBaseID = req.m_DockingBaseID;
    parms.vibeID = (unsigned int)req.m_VibeGroupID;
    parms.spaceCostume.m_PartIDs[0] = req.m_CostumeHead;
    parms.voiceID = req.m_VoiceID;
    parms.spaceCostume.m_PartIDs[1] = req.m_CostumeBody;
    parms.spaceCostume.m_PartIDs[2] = req.m_CostumeLeftHand;
    parms.spaceCostume.m_PartIDs[3] = req.m_CostumeRightHand;
    parms.spaceCostume.m_AccessoryCount = req.m_CostumeAccessoryCount;
    // Signed loop, no clamp to the 8 slots.
    for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
        parms.spaceCostume.m_AccessoryIDs[index] = req.m_CostumeAccessory[index];

    // VC6's vector operator= into the still-empty Equipment: the reallocating branch for a
    // non-empty source. Loadout::Get's result is not tested.
    if (req.m_LoadoutID != 0)
    {
        Loadout::Map const* const map = Loadout::Get(req.m_LoadoutID);
        int const count = (int)map->items.size();
        if (count > 0)
        {
            EquipDesc* const block =
                static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
            EquipDesc* dest = block;
            for (int index = 0; index < count; ++index)
            {
                new (dest) EquipDesc(map->items[(size_t)index]);
                ++dest;
            }
            parms.equipment.m_Begin = block;
            parms.equipment.m_End = dest;
            parms.equipment.m_Cap = dest;
        }
    }
    parms.equipment.Append(req.m_Equipment);

    parms.archGroupDescs = req.m_CollisionGroups;

    parms.nicknameSrc = req.m_NicknameSrc;
    parms.destructible = 1;
    parms.dynamic = req.m_Dynamic;
    cs->Init(parms);

    if ((req.m_MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.m_MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->CheckFuses();

    m_Solars.Append(wrapper);

    // The spatial partition's single add, with the record load() bulk-adds.
    ISpatialPartition* const bucket = GetBucket(0xfdff);
    if (bucket != nullptr)
    {
        CObject* const bucketRaw = wrapper->m_Object;
        CSolar* const bucketSolar = ObjectCast<CSolar>(bucketRaw, CObject::CLASS_SOLAR);
        float const radius = bucketSolar->m_Radius;
        Vector const& position = wrapper->GetPosition();
        SpatialEntry entry;
        entry.position = position;
        entry.radius = radius;
        entry.object = static_cast<IObjRW*>(wrapper);
        bucket->Add(&entry);
    }

    cs->EnableCollisionsR(true);

    // Every player of this system; the request is patched per player.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        req.m_MarkedBy = wrapper->IsMarkedBy(player->view.m_PlayerID) ? 1u : 0u;
        req.m_VibeOtherGroupID = g_Players[player->view.m_PlayerID].GetRepVibe();
        player->view.CreateSolarForPlayer(&req, wrapper);
    }

    return wrapper;
}

// StarSystem::CreateShip -- retail FUN_06d0a880. See StarSystem.h.
::CSrvShip* CStarSystem::CreateShip(CShipCreateRequest const& req)
{
    ::CSrvShip* const wrapper = new ::CSrvShip();                           // FUN_06d00e80

    CShipCreateInfo copy(static_cast<CShipCreateInfo const&>(req));

    CShip* cs = nullptr;
    if (copy.m_OwnerPlayer != 0 && SinglePlayer())
    {
        // Single player: the client's own ship already exists; find it by the request's id
        // (not the copy's).
        wrapper->Find(req.m_ObjID);
        CObject* const raw = wrapper->m_Object;
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    }
    else
    {
        // No null test on the archetype.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(copy.m_ArchetypeNickname);
        arch->Load();
        wrapper->Create(arch);
        arch->Release();

        CObject* const raw = wrapper->m_Object;
        cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        // FUN_06d0a770's values (see CreateSolar), then the CShip tail. The CEqObj tail
        // +0xb8 .. +0xe4 is stack garbage in retail; CShip::init does not read it.
        CShip::CreateParms parms;
        parms.markedByPlayerID = 0;
        parms.dockingBaseID = 0;
        parms.vibeID = 0xffffffff;
        parms.spaceCostume.m_PartIDs[0] = 0;
        parms.spaceCostume.m_PartIDs[1] = 0;
        parms.spaceCostume.m_PartIDs[2] = 0;
        parms.spaceCostume.m_PartIDs[3] = 0;
        parms.spaceCostume.m_AccessoryCount = 0;
        parms.voiceID = 0;
        parms.fieldE8 = 0;
        parms.groupNameID = 0;
        parms.rank = 0;
        parms.usingTradelane = 0;

        parms.hitPts = (float)copy.m_HitPts;
        parms.ownerPlayer = copy.m_OwnerPlayer;
        parms.id = copy.m_ObjID;
        parms.pos = copy.m_Position;
        parms.objDB = this;
        Server_QuatToMatrix(parms.orient, copy.m_Orientation);
        parms.velocity = copy.m_Velocity;
        parms.angularVelocity = copy.m_AngularVelocity;
        parms.vibeID = (unsigned int)copy.m_VibeGroupID;
        parms.usingTradelane = copy.m_UsingTradelane;
        parms.spaceCostume.m_PartIDs[0] = copy.m_CostumeHead;
        parms.voiceID = copy.m_VoiceID;
        parms.spaceCostume.m_PartIDs[3] = copy.m_CostumeRightHand;
        parms.rank = copy.m_ReputationRank;
        parms.spaceCostume.m_PartIDs[2] = copy.m_CostumeLeftHand;
        parms.spaceCostume.m_PartIDs[1] = copy.m_CostumeBody;
        parms.spaceCostume.m_AccessoryCount = copy.m_CostumeAccessoryCount;
        // Signed loop, no clamp to the 8 slots.
        for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
            parms.spaceCostume.m_AccessoryIDs[index] = copy.m_CostumeAccessory[index];

        // As in CreateSolar; no test on Loadout::Get.
        if (copy.m_LoadoutID != 0)
        {
            Loadout::Map const* const map = Loadout::Get(copy.m_LoadoutID);
            int const count = (int)map->items.size();
            if (count > 0)
            {
                EquipDesc* const block =
                    static_cast<EquipDesc*>(::operator new((size_t)count * sizeof(EquipDesc)));
                EquipDesc* dest = block;
                for (int index = 0; index < count; ++index)
                {
                    new (dest) EquipDesc(map->items[(size_t)index]);
                    ++dest;
                }
                parms.equipment.m_Begin = block;
                parms.equipment.m_End = dest;
                parms.equipment.m_Cap = dest;
            }
        }
        parms.equipment.Append(copy.m_Equipment);

        parms.archGroupDescs = copy.m_CollisionGroups;

        parms.groupNameID = copy.m_GroupNameID;
        parms.dockingBaseID = copy.m_DockingBaseID;
        cs->Init(parms);

        // The owner's player group id into CShip::GroupId.
        if (copy.m_OwnerPlayer != 0)
        {
            CPlayerGroup* const group =
                g_Players[copy.m_OwnerPlayer].GetGroup();
            if (group != nullptr)
            {
                unsigned int const groupID = group->GetID();
                cs->SetGroupID(groupID);
            }
        }
    }

    ::CSrvShip::EquipState state;
    state.equipIDs = req.m_EquipIDs;
    state.data = req.m_EquipStateData;

    if ((req.m_MarkPlayerID & 0x3fffffff) != 0)
        wrapper->MarkForPlayer(req.m_MarkPlayerID, 1);

    wrapper->EnterSystem(this, nullptr);
    wrapper->SetEquipState(state);                               // FUN_06d010e0

    m_Ships.Append(wrapper);

    if (!SinglePlayer() || copy.m_OwnerPlayer == 0)
        cs->EnableCollisionsR(true);

    // Every player of this system but the owner.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.m_PlayerID == copy.m_OwnerPlayer)
            continue;
        copy.m_MarkedBy = wrapper->IsMarkedBy(player->view.m_PlayerID) ? 1u : 0u;
        player->view.CreateShipForPlayer(&copy, wrapper);
    }

    return wrapper;
}

// StarSystem::OnObjectDestroyed -- retail FUN_06d0b160. See StarSystem.h.
void CStarSystem::OnObjectDestroyed(CSrvGameObject* obj, int kind)
{
    // No null test on Obj; OwnerPlayer read through the (& 3) narrowing unguarded.
    unsigned int const sessionID = obj->Csimple()->m_OwnerPlayer;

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
            unsigned int payload[2];
            payload[0] = slot->GetSystemID();
            payload[1] = sessionID;
            Server_ControllerDispatch(0, pub::Controller::Message::SPACE_EXIT, payload);
        }
    }

    // Unconditionally, every player in this system is told. No null test on the sentinel
    // or a node.
    {
        for (SystemPlayerNode* node = m_PlayerListHead->next;
             node != m_PlayerListHead; node = node->next) {
            node->view.OnObjectDestroyed(obj, kind);
        }
    }
}

// StarSystem::explode -- retail FUN_06d0b260. See StarSystem.h for the outline.
void CStarSystem::Explode(ExplosionDamageEvent const& blast)
{
    CSrvGameObject* const inflictor = FindObject(blast.inflictorID);

    // Up to 0x3c parts in the blast sphere.
    CObject* parts[0x3c];
    int const count = PhySys::FindSphereCollisions(m_SystemInfo->m_NicknameID, blast.position,
                                                   blast.explosion->m_Radius, parts, 0x3c);

    // Reserve only for a non-zero count; a negative count clamps to 0.
    std::vector<CObject*> roots;
    if (count != 0)
        roots.reserve(count < 0 ? 0 : (size_t)count);

    // Parts of the skipped collision group are left out; the rest go in by root.
    for (int index = 0; index < count; ++index) {
        char const* const group = PhySys::GetCollisionGroup(parts[index]);
        if (blast.skipCollisionGroup != nullptr && group != nullptr &&
            _stricmp(blast.skipCollisionGroup, group) == 0)
            continue;
        roots.push_back(GetRoot(parts[index]));
    }

    Archetype::Explosion const* const explosion = blast.explosion;

    // The damage pass, when there is hull or energy damage.
    if (explosion->m_HullDamage > 0.0f || explosion->m_EnergyDamage > 0.0f) {
        // The ids already damaged.
        std::vector<unsigned int> damaged;

        for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
            CObject* const root = *it;
            if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
                continue;
            unsigned int const id = static_cast<CSimple*>(root)->m_ID;
            // Not the exploding object itself.
            if (id == blast.explodingObjID)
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
            damage.SetCause(blast.cause);
            damage.SetInflictorID(blast.inflictorID);
            // Read through the (& 3) narrowing with no null test, as retail does.
            if (inflictor != nullptr)
                damage.SetInflictorOwnerPlayer(inflictor->Csimple()->m_OwnerPlayer);

            obj->ExplosionHit(blast, damage);
            obj->ApplyDamageList(damage);
        }
    }

    // The impulse pass; skipped only when the impulse is exactly 0.
    if (explosion->m_Impulse == 0.0f)
        return;
    std::vector<unsigned int> pushed;

    for (std::vector<CObject*>::iterator it = roots.begin(); it != roots.end(); ++it) {
        CObject* const root = *it;
        if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        // Players' objects are not pushed.
        if (simple->m_OwnerPlayer != 0)
            continue;
        // Unlike the damage pass the insert's answer is NOT tested, so an object whose
        // several parts were in range is pushed once per part (retail).
        if (std::find(pushed.begin(), pushed.end(), simple->m_ID) == pushed.end())
            pushed.push_back(simple->m_ID);

        Vector const center = root->GetCenterOfMass();
        Vector dir;
        dir.x = center.x - blast.position.x;
        dir.y = center.y - blast.position.y;
        dir.z = center.z - blast.position.z;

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

        float const impulse = blast.explosion->m_Impulse;
        dir.x = dir.x * impulse;
        dir.y = dir.y * impulse;
        dir.z = dir.z * impulse;

        // Only with a physics body.
        if (root->m_BodyPtr != nullptr)
            PhySys::AddImpulseAtPoint(root, dir, blast.position);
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

    if (damage->m_Entries.empty())
        return;

    unsigned int const objID = obj->GetID();

    // -----------------------------------------------------------------------
    // Part 1 -- mirror the damage into the owning player's PlayerData, only when
    // the damaged object is that player's current ship.
    // -----------------------------------------------------------------------
    // Read through the CSimple narrowing with no null test.
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;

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
        for (std::list<DamageEntry>::const_iterator it = damage->m_Entries.begin();
             it != damage->m_Entries.end(); ++it) {
            DamageEntry const& entry = *it;

            if (SubObjectID::IsEquipID(entry.m_SubObjID)) {
                // DamageEntry::Fate (entry +0x08): still there, or gone.
                if (entry.m_Fate == DamageEntry::SubObjFate::NONE) {
                    // The live equip describes itself into the player's own list.
                    EquipDesc desc;
                    CEquip* const equip =
                        eqObj->m_EquipManager.FindByID(entry.m_SubObjID);
                    if (equip == nullptr)
                        continue;
                    // CEquip::GetEquipDesc (vt+0x28).
                    if (!equip->GetEquipDesc(desc))
                        continue;
                    // The fifth argument is Desc+0x0c (m_Equipped), so damage keeps the
                    // mount state; retail's sixth argument is an unused zero, omitted.
                    slot.ModifyEquipment(desc.GetID(), desc.GetHardpoint(), desc.GetCount(),
                                          desc.GetStatus(), desc.IsEquipped());
                } else {
                    slot.RemoveEquipment(entry.m_SubObjID, -1,
                                          /*bNotify*/false);
                }
            } else if (SubObjectID::IsArchGroupID(entry.m_SubObjID)) {
                // A collision group stores the group's current relative health
                // (CArchGroup::GetRelativeHealth, rounded to float), not the entry's
                // hit points.
                ArchGroup* const group =
                    eqObj->m_ArchGroups.FindByID(entry.m_SubObjID);
                if (group == nullptr)
                    continue;
                slot.SetCollisionGroupHealth(entry.m_SubObjID,
                                                (float)group->GetRelativeHealth());
            } else if (entry.m_SubObjID == SUBOBJ_ID_ROOT) {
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
        for (std::list<DamageEntry>::const_iterator it = damage->m_Entries.begin();
             it != damage->m_Entries.end(); ++it) {
            if (it->m_Fate != DamageEntry::SubObjFate::NONE)
                reduced.m_Entries.push_back(*it);
        }
        reduced.m_Count = (int)reduced.m_Entries.size();
    }

    // Fan out over StarSystem::m_PlayerListHead (+0xc); each node's Observer is
    // embedded at node+0x08 (an address, not a load). No null test on the head or a
    // node; the walk stops only at the sentinel.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next) {
        node->view.DamageObject(objID, damage, &reduced);
    }
}

// FUN_06d0d500 -- StarSystem::MunitionCollision. See StarSystem.h for the record.
void CStarSystem::MunitionCollision(SPMunitionCollisionInfo const& info)
{
    CSrvGameObject* const target = FindObject(info.objectID);
    CSrvGameObject* const shooter = FindObject(info.attackerID);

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
    impact.shooterID = 0;
    impact.munition = nullptr;
    impact.subObjID = SUBOBJ_ID_NONE;
    Archetype::CEquipmentArchetype* const munitionArch = Archetype::GetEquipment(info.projectileArchID);
    // Retail (06d0d5a4) uses the lookup as a Munition without a test; the port ignores a
    // report whose projectile archetype is not a munition.
    if (munitionArch == nullptr || munitionArch->GetClassType() != Archetype::A_CLASS_MUNITION)
        return;
    impact.munition = static_cast<Archetype::CMunitionArchetype const*>(munitionArch);
    impact.shooterID = info.attackerID;
    impact.subObjID = info.subObjID;
    std::memcpy(&impact.hitPos, &info.hitPosX, sizeof(Vector));

    DamageList damage;

    // The cause from the munition's type: BULLET (0x2000000) -> 2, GUIDED (0x1000000) -> 3,
    // anything else -> 1.
    unsigned int const objectType = munitionArch->m_ObjectType;
    if (objectType == OBJ_BULLET)
        damage.SetCause(DamageCause::GUN);
    else
        damage.SetCause((objectType == OBJ_GUIDED) ? DamageCause::GUIDED_HIT : DamageCause::COLLISION);

    damage.SetInflictorID(info.attackerID);

    // Not null-tested after the (& 3) narrowing.
    if (shooter != nullptr)
        damage.SetInflictorOwnerPlayer(shooter->Csimple()->m_OwnerPlayer);

    target->MunitionHit(impact, damage);
    target->ApplyDamageList(damage);
}

// FUN_06d0d6e0.
void CStarSystem::BadlandsCollision(SPBadLandsObjCollisionInfo const& info)
{
    CSrvGameObject* const obj = FindObject(info.objectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (obj->IsInvincible())
        return;
    obj->Destroy(DESTROY_FUSE, info.badLandsObjID);
}

// FUN_06d0d730.
void CStarSystem::CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target)
{
    CSrvGameObject* const source = FindObject(rec.sourceID);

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
    hit.inflictorID = rec.sourceID;
    hit.subObjID = rec.targetSubObjID;
    hit.damage = rec.damage;
    hit.Field_0x0c = (unsigned char)(reinterpret_cast<uintptr_t>(&rec) & 0xff);

    // Collision; the owner player read through the narrowing without a null test.
    DamageList damage;
    damage.m_Cause = DamageCause::COLLISION;
    damage.m_InflictorID = rec.sourceID;
    damage.m_InflictorOwner = 0;
    if (source != nullptr)
        damage.m_InflictorOwner = source->Csimple()->m_OwnerPlayer;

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
        unsigned int const classValue = (unsigned int)root->m_ObjectClass;
        if ((classValue & CObject::CLASS_SIMPLE) == CObject::CLASS_SIMPLE)
        {
            if ((classValue & CObject::CLASS_BEAM) != CObject::CLASS_BEAM)
            {
                found = FindObject(static_cast<CSimple*>(root)->m_ID);   // FUN_06d0c840
            }
            else
            {
                // A beam: node->Data read without a null test, the first whose cobject()
                // is the collided part itself (not the root).
                SystemListNode* node = nullptr;
                while (m_Beams.Traverse(node, true))
                {
                    CSrvGameObject* const data = node->data;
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
    CObject* const obj = found->m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        *outSubObjID = SUBOBJ_ID_ROOT;
        return;
    }

    // CObject::part_to_inst inlined on the PART; -1 falls back to its own engine instance.
    long inst = part->PartToInst(partID);
    if (inst == -1)
        inst = part->m_EngineInstanceID;

    CEqObj* const eq = static_cast<CEqObj*>(obj);
    unsigned short const subObjID = eq->InstToSubobjID(inst);
    *outSubObjID = subObjID;

    if (SubObjectID::IsShieldEquipID(subObjID))
        return;

    // A functioning shield takes the hit instead.
    CEShield* const shield = CEShield::Cast(eq->m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD));
    if (shield == nullptr)
        return;
    if (!shield->IsFunctioning())
        return;
    *outSubObjID = shield->m_ID;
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
        CSrvGameObject* const data = node->data;
        if (data != nullptr)
        {
            CObject* const beamObject = data->m_Object;
            if (beamObject != nullptr && IsObjectClass(beamObject, CObject::CLASS_BEAM))
                beam = static_cast<CBeam*>(beamObject);
        }
        PhySys::GenerateCollisions(beam);
    }

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(m_SystemInfo->m_NicknameID, begin, end);

    // Retail takes the next element before the dispatch and compares the end after it.
    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        CSrvGameObject* objA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->objectA, event->partIDA, &objA, &subA);
        if (objA == nullptr)
            continue;

        CSrvGameObject* objB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->objectB, event->partIDB, &objB, &subB);
        if (objB == nullptr)
            continue;

        CollisionEvent hitA;
        hitA.subObjID = subA;
        hitA.other = objB;
        hitA.otherSubObjID = subB;
        hitA.point = event->point;
        hitA.surfaceNormal = event->surfaceNormal;
        hitA.relativeVelocity = event->relativeVelocity;
        objA->OnCollision(hitA);

        // Side B: the partners swapped, the point shared, both vectors negated.
        CollisionEvent hitB;
        hitB.subObjID = subB;
        hitB.other = objA;
        hitB.otherSubObjID = subA;
        hitB.point = event->point;
        hitB.surfaceNormal.x = -event->surfaceNormal.x;
        hitB.surfaceNormal.y = -event->surfaceNormal.y;
        hitB.surfaceNormal.z = -event->surfaceNormal.z;
        hitB.relativeVelocity.x = -event->relativeVelocity.x;
        hitB.relativeVelocity.y = -event->relativeVelocity.y;
        hitB.relativeVelocity.z = -event->relativeVelocity.z;
        objB->OnCollision(hitB);
    }
}

// FUN_06d0d9b0. See StarSystem.h for the map.
void CStarSystem::SpawnMinedLoot(Vector const& pos, unsigned int containerArchID,
                                  unsigned int contentsArchID, int count)
{
    // Bytes +0x6a/+0x6b of the record are never written.
    FLootRecord rec;
    rec.arch = nullptr;
    rec.hitPts = 0.0f;
    rec.contentsHitPts = 0.0f;
    rec.count = 0;
    rec.markForPlayer = 0;
    rec.nameID = 0;
    rec.canAITractor = 1;
    rec.mission = 0;

    // Allocated before any archetype is looked up, so spent even on the early outs.
    rec.id = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(contentsArchID);
    if (contents == nullptr)
        return;
    rec.contentsArch = contents;
    rec.contentsHitPts = contents->m_HitPts;
    rec.count = count;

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
    rec.arch = container;
    rec.hitPts = container->m_HitPts;

    rec.position = pos;

    rec.orientation = Matrix(1.0f, 0.0f, 0.0f,
                             0.0f, 1.0f, 0.0f,
                             0.0f, 0.0f, 1.0f);

    rec.velocity = RandomInsideSphere(20.0f);

    rec.angularVelocity = RandomInsideSphere(3.0f);

    CreateLoot(0, 3, &rec, 1);                                    // FUN_06d08a40
}

// ===========================================================================
// StarSystem as IObjDB -- the four slots of .rdata:06d67cd0.
// ===========================================================================

// The walk state Common hands to slot 0 ({0, 0, mask} at the start): the node last
// returned, its list, and the type mask, which slot 0 re-reads before every list.
struct StarSystemObjDBCursor {
    SystemListNode* node;             // +0x00
    CObjectList* list;                  // +0x04
    unsigned int mask;                 // +0x08
};

// FUN_06d0dd50 (cdecl). A walk already running in ANOTHER list returns null at once,
// cursor untouched. With bFilter, a non-zero get_type result or no common bit skips the
// node (retail uses the bFilter stack slot as get_type's out parameter). A null Data ends
// this list's walk like running off its end.
static CSrvGameObject* StarSystem_ObjDBStep(unsigned int mask, CObjectList* list,
                                        SystemListNode** cursorNode,
                                        CObjectList** cursorList, bool filter)
{
    if (*cursorList != nullptr && *cursorList != list)
        return nullptr;

    SystemListNode* node = *cursorNode;
    CSrvGameObject* data = nullptr;
    for (;;) {
        node = (node == nullptr) ? list->m_Head : node->next;
        if (node == nullptr) {
            data = nullptr;
            break;
        }
        data = node->data;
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

// Slot 0 -- FUN_06d0dde0. Each list is tried when its mask test passes, in this order; the
// first object found wins. Ships and solars are filtered unless the mask covers their
// whole group; the rest are unfiltered.
IObjRW* __thiscall CStarSystem::GetNext(void* iterState)
{
    StarSystemObjDBCursor* const cursor = static_cast<StarSystemObjDBCursor*>(iterState);
    CSrvGameObject* found = nullptr;

    unsigned int mask = cursor->mask;
    if ((mask & OBJ_SHIP_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Ships, &cursor->node, &cursor->list,
                                     (mask & OBJ_SHIP_MASK) != OBJ_SHIP_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Solars, &cursor->node, &cursor->list,
                                     (mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_LOOT) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Loot, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_GUIDED) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_GuidedMunitions, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_BULLET) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Beams, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_MINE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_Mines, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_COUNTERMEASURE) != 0) {
        found = StarSystem_ObjDBStep(mask, &m_CounterMeasures, &cursor->node, &cursor->list, false);
        if (found != nullptr)
            return found;
    }
    mask = cursor->mask;
    if ((mask & OBJ_ASTEROID) != 0)
        found = StarSystem_ObjDBStep(mask, &m_MedAsteroids, &cursor->node, &cursor->list, false);
    return found;
}
