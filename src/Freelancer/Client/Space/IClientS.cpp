// The space side of the server's IClient calls: the IClientImpl slots that act on game objects
// in space (create, update, damage and destroy objects, launch, land, system switch, comm, cargo,
// camera, music and so on).
//
// The gameobj a slot works on is found with ClientObjDB_FindObject (FUN_005416c0); its IObjAffect
// is the sub-object at +4, i.e. a plain call through CClientGameobj. "Narrowed to M" is retail's
// inline `(Object->m_ObjectClass & M) == M ? Object : 0`; the port tests the narrow, the object
// kind, the archetype or the block size where a server value retail uses untested would fault,
// and says so at each slot. See IClientImpl.h for the split with IClientImpl.cpp.
//
// Retail: freelancer.exe, Client\space\IClientS.cpp (.text 0x0053aaa0..0x0053e4a0).

#include "Freelancer/IClientImpl.h"
#include "Port/BitCast.h"

#include "Core/Player.h"   // player equip / collision / health setters (0x004c4xxx)
#include "Space/Effects/CliLauncher.h"        // CCliLauncherFX::FireDirect (the dropper tails, slots 49..51)
#include "Common/CliArch.h"            // Archetype::LoadMountedEquipmentCompanions (FUN_004252d0)
#include "Space/Effects/ClientEquipFX.h"          // CClientGameobj::FindEquipFX / CliTractorEquipFXDropLoot (slot 64)
#include "Space/Objects/ClientSolarGameobj.h" // CClientSolarGameobj
#include "Space/Objects/ClientShipGameobj.h" // CClientShipGameobj
#include "Space/Objects/Munition.h" // projectiles, mines, countermeasures, loot
#include "Space/Objects/ClientObjDB.h"             // ClientObjDB_FindObject (FUN_005416c0)
#include "Common/Archetype.h"
#include "Common/Equip.h"            // CEquip, CECargo
#include "Common/Object.h"           // CObject
#include "Common/Csys.h"              // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/Loadout.h"
#include "Common/IObjInspectImpl.h"             // IBehaviorManager, IDirectiveInfo, BehaviorManagerEvent
#include "Server/SpaceObjInfo.h"            // DestroyType
#include "Common/CmnMisc.h"              // SUBOBJ_ID_NONE / SUBOBJ_ID_ROOT
#include "Common/PhySys.h"            // PhySys::AnyActive / RCSet / RCEnd
#include "Common/PubAI.h"               // pub::AI::Directive*Op (slot 100)
#include "Common/Reputation.h"        // Reputation::set / Vibe::SetAffiliation / SetRank
#include "Server/IServerTypes.h"      // XFireWeaponInfo .. XJettisonCargo
#include "Common/FixedString.h"           // TString<16> (slot 82)
#include "Common/Universe.h"  // Universe::get_base (SendServerLand)
#include "DACOM/DACOM.h"                    // FDUMP
#include "Core/GameOptions.h"             // AssignGameSessionFlags (FUN_004c8190)
#include "Space/HUD/HUDComm.h"                 // ClientSendComm / HUDCommPreloadCostume
#include "Space/HUD/HUD_Waypoint.h"             // slot 46
#include "Space/HUD/WeaponGroups.h"        // g_WeaponGroups (DAT_00674c0c)
#include "Common/MiscUtil.h"
#include "Common/Audio/ClientSoundArch.h"          // LookupClientSoundArch / PlayClientSoundArch
#include "PlayerGroup.h"          // RetailU32QueueClear / PushBack (slot 120)
#include "NeuroNet/Chat/ChatInit.h"                // ChatSetServerMotd (slot 115), player info (117..119)
#include "GameFlow/Thorn/Script.h"         // GFScriptSequence::OnMissionOfferAnswered (FUN_004557d0)
#include "NeuroNet/NNMessaging.h"             // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/Missions/NNMissionMessage.h"       // NNMissionMessagePopUp (slot 95), ShowScanNotice (109)
#include "NeuroNet/NavMap/NNNavMap.h"                // g_NavMapNoBestPath (DAT_006720a8), FUN_0048d8a0
#include "NeuroNet/NNPlayerInfo.h"           // NNPlayerInfoOnPlayerStats (FUN_004a8e40, slot 94)
#include "NeuroNet/Missions/NNStoryStar.h"            // StoryStarLoadHistory (slot 97), StoryStarSetRankUp (117)
#include "PlayerBehavior.h"          // GetPlayerObjRW (FUN_0054baf0)
#include "PlayerSpawn.h"             // IsPlayerShipID, player ids, waypoints
#include "RPC/IClientArgs.h"         // the slot argument structs shared with Server / rpclocal, MineExplosion
#include "Server/CreateInfo.h"        // CEqObjCreateInfo (slots 46 / 47)
#include "Space/Cameras/SpaceCamera.h"             // CSpaceApp::SetupScriptCamera / CSpaceApp::RequestCameraMode
#include "SpaceApp.h"                // CSpaceApp::ArmDeathCamera / CSpaceApp::SetStaticCameraTransform
#include "Space/Environment/StarSys.h"                 // StarSysSetMusicOverride / StarSysClearMusicOverride
#include "Space/Effects/TradeLaneRingRuntime.h"             // the trade-lane receivers (slots 6, 7, 56)
#include "X86Math/X86Math.h"                  // CI3DMathEngine
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"

#include <list>
#include <stdint.h>
#include <string.h>
#include <vector>

// Helpers local to this file.
namespace
{
    // .rdata 0x005dec60 -- IClientS.cpp's path string.
    char const g_IClientSCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\IClientS.cpp";

    // DAT_006789f8 -- IClientS.cpp's 3DMathEngine, acquired on first use by the create, launch,
    // system switch-in and set-camera slots.
    CI3DMathEngine* g_IClientSMath = nullptr;

    CI3DMathEngine* IClientSMath()
    {
        if (g_IClientSMath == nullptr)
        {
            g_IClientSMath = Acquire3DMathEngine();
        }
        return g_IClientSMath;
    }

    // The gameobjs that are CClientEquippedObj: ships and solars (ObjDB buckets 1 and 2).
    bool IsEquippedGameobj(CClientGameobj const* go)
    {
        return go->GetManagerKind() == ClientGameobjKind::SHIP ||
               go->GetManagerKind() == ClientGameobjKind::SOLAR;
    }

    bool IsPlayerGameobj(CClientGameobj const* go)
    {
        // The FUN_0054baf0 compare the handlers make against a gameobj pointer.
        return static_cast<IObjRW const*>(go) == GetPlayerObjRW();
    }

    // IDirectiveInfo as slot 100 writes it: three dwords {Kind, 0, Type}.
    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, unsigned type)
    {
        IDirectiveInfo info;
        info.m_Kind = kind;
        info.m_Priority = pub::AI::DIR_PRI_NONE;
        info.m_BehaviorID = type;
        return info;
    }

    // The local equipment vector CREATESOLAR / CREATESHIP build: the loadout's items, then
    // every item of the create info. add_equipment_item(_, false) is the plain append.
    void BuildCreateEquipment(CEqObjCreateInfo const* info, EquipDescVector& out)
    {
        if (info->m_LoadoutID != 0)
        {
            // Retail reads the loadout's items with no null test (0053ac96..0053aca7); the port
            // treats a loadout the client does not have as an empty one.
            Loadout::Map const* const map = Loadout::Get(info->m_LoadoutID);
            if (map != nullptr)
            {
                for (std::vector<EquipDesc>::const_iterator it = map->items.begin();
                     it != map->items.end(); ++it)
                {
                    out.AddEquipmentItem(*it, false);
                }
            }
        }
        for (EquipDesc const* it = info->m_Equipment.begin(); it != info->m_Equipment.end(); ++it)
        {
            out.AddEquipmentItem(*it, false);
        }
    }
} // namespace

// ---------------------------------------------------------------------------------------------
// Shared stubs
// ---------------------------------------------------------------------------------------------

// LAB_0053aaa0 -- empty (PushToClient, SendServerSetCargo, SendServerRepairObject,
// SendServerSetStoryCue; also LocationController's GFDESTROYCHARACTER target).
void IClientImpl::PushToClient(unsigned int /*ClientId*/, CDAPacket* /*Packet*/)
{
}

void IClientImpl::SendServerSetCargo(unsigned int /*ClientId*/, const EquipDescVector& /*Cargo*/)
{
}

void IClientImpl::SendServerRepairObject(unsigned int /*ClientId*/, const ServerRepairObjectInfo& /*Info*/)
{
}

void IClientImpl::SendServerSetStoryCue(const unsigned int& /*ClientId*/, const unsigned int& /*CueId*/)
{
}

// LAB_0053e180: returns 0 (GetSendQSize and GetSendQBytes).
unsigned int IClientImpl::GetSendQSize(unsigned int /*ClientId*/)
{
    return 0;
}

unsigned int IClientImpl::GetSendQBytes(unsigned int /*ClientId*/)
{
    return 0;
}

// LAB_0053e190: returns the double DAT_005c8ba8 (0.0).
double IClientImpl::GetLinkSaturation(unsigned int /*ClientId*/)
{
    return 0.0;
}

// FUN_0053d4f0: empty (also Projectile's slot 104).
void IClientImpl::SendServerSetGuidedTarget(unsigned int /*ClientId*/, unsigned int /*GuidedId*/,
                                            unsigned int /*TargetId*/, unsigned short /*targetSubObjID*/)
{
}

// LAB_0053e4a0: empty (SendServerPlayerListClear and DumpPacketStats).
void IClientImpl::SendServerPlayerListClear(unsigned int /*ClientId*/)
{
}

void IClientImpl::DumpPacketStats(const char* /*Name*/)
{
}

// ---------------------------------------------------------------------------------------------
// Equipment traffic (slots 0..8)
// ---------------------------------------------------------------------------------------------

// FUN_0053c2c0 -- ch1 FIREWEAPON: IObjAffect slot 13 on the gameobj (any bucket).
void IClientImpl::SendCommonFireWeapon(unsigned int /*ClientId*/, const FireWeaponInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    go->FireWeapons(info.hardpoints.data(), (unsigned)info.hardpoints.size(),
                &info.targetPos, 0);
}

// FUN_0053c730 -- ch1 ACTIVATEEQUIP: IObjAffect slot 19.
void IClientImpl::SendCommonActivateEquip(unsigned int /*ClientId*/, const ActivateEquipInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleItem(&info.equipID, info.activate, 0);
}

// FUN_0053c940 -- ch1 ACTIVATECRUISE: the ship (bucket 1), IObjAffect slot 20.
void IClientImpl::SendCommonActivateCruise(unsigned int /*ClientId*/, const ActivateCruiseInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, (int)ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleCruise(info.activate, info.disruptCruise != 0, 0);
}

// FUN_0053c980 -- ch1 ACTIVATETHRUSTERS: the ship (bucket 1), IObjAffect slot 21.
void IClientImpl::SendCommonActivateThrusters(unsigned int /*ClientId*/, const ActivateThrustersInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, (int)ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleThrusters(info.activate, 0);
}

// FUN_0053c9b0 -- ch1 SETTARGET. Outside single player slot 106 first; the target gameobj is
// not tested. SUBOBJ_ID_NONE goes to set_target, a gun sub-object to slot 17.
void IClientImpl::SendCommonSetTarget(unsigned int /*ClientId*/, const SetTargetInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    if (!SinglePlayer())
    {
        go->SetSubTarget(info.subObjID, info.targetObjectID, info.targetSubObjID);
    }
    CClientGameobj* const targetGo = ClientObjDB_FindObject(info.targetObjectID, 0);
    IObjRW* const target = targetGo;
    if (info.subObjID == SUBOBJ_ID_NONE)
    {
        go->SetTarget(target, info.targetSubObjID, 0);
        return;
    }
    go->SetGunTarget(&info.subObjID, target, info.targetSubObjID, 0);
}

// FUN_0053c470 -- ch1 TRACTOROBJECTS: every target id that resolves, as a non-empty vector, to
// IObjAffect slot 15. The count is taken once, before the loop.
void IClientImpl::SendCommonTractorObjects(unsigned int /*ClientId*/, const TractorObjectsInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    std::vector<IObjRW*> targets;
    unsigned int const count = (unsigned int)info.targetIDs.size();
    for (unsigned int index = 0; index < count; ++index)
    {
        CClientGameobj* const found = ClientObjDB_FindObject(info.targetIDs[index], 0);
        if (found != nullptr)
        {
            targets.push_back(found);
        }
    }
    if (!targets.empty())
    {
        go->TractorAll(&info.tractorEquipID, targets, 0);
    }
}

// LAB_0053c830 -- ch2 GOTRADELANE. The client id is not read; the body is
// TradeLaneIClientGoTradelane (TradeLaneRingRuntime.cpp).
void IClientImpl::SendCommonGoTradeLane(unsigned int /*ClientId*/, const GoTradelaneInfo& info)
{
    TradeLaneIClientGoTradelane(&info);
}

// LAB_0053c760 -- ch2 STOPTRADELANE: (client id, ship id, entrance ring id, unused);
// the body is TradeLaneIClientStopTradelane (TradeLaneRingRuntime.cpp).
void IClientImpl::SendCommonStopTradeLane(unsigned int /*ClientId*/, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int /*tradelaneRing2*/)
{
    TradeLaneIClientStopTradelane(shipID, tradelaneRing1);
}

// FUN_0053c570 -- ch1 JETTISONCARGO: IObjAffect slot 14 when the gameobj exists; then, for the
// player's ship whether or not it was found, FUN_004c4320.
void IClientImpl::SendCommonJettisonCargo(unsigned int /*ClientId*/, const JettisonCargoInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go != nullptr)
    {
        go->JettisonCargo(info.itemID, (int)info.count, 0);
    }
    if (IsPlayerShipID(info.objectID))
    {
        RemovePlayerEquipRetail(0, info.itemID, (int)info.count);
    }
}

// ---------------------------------------------------------------------------------------------
// Object creation (slots 46..51)
// ---------------------------------------------------------------------------------------------

// FUN_0053ac10 -- ch2 CREATESOLAR. Nothing unless PhySys has a system. Single player attaches
// to the server's CObject (slot 91); a miss warns and deletes the gameobj. Multiplayer builds
// the CSolar itself (MultiplayerCreateSolar). Then the shared tail: companion Load(1),
// FUN_004252d0, FUN_00425480, slot 92, SetWatchListed, ObjDB registration and collisions on.
// Finally (multiplayer, with a player ship) a solar that appears over the player's ship lifts
// the ship clear of it.
// Helpers local to this file.
namespace
{
    // The multiplayer arm of CREATESOLAR. The parms' destructor at the end is retail's inlined
    // anim-list teardown followed by FUN_004f4a10 (the +0xac list, then the +0x9c vector);
    // unwind states 2..4 of LAB_005c0b8b are the same destructors on the exception path.
    bool MultiplayerCreateSolar(CClientSolarGameobj* go, CSolarCreateInfo const* info,
                                EquipDescVector const& equipment)
    {
        // Retail loads the archetype with no null test (0053ad48..0053ad57); the port makes no
        // solar for an archetype the client does not have, as the single-player arm makes none
        // for a missing CObject.
        Archetype::CSolarArchetype* const arch = Archetype::GetSolar(info->m_ArchetypeNickname);
        if (arch == nullptr)
            return false;
        arch->Load();
        go->Create(arch);
        arch->Release();

        CSolar* const solar = ObjectCast<CSolar>(go->GetObject(), CObject::CLASS_SOLAR);

        // FUN_004f4930 (the CEqObj part), then the CSolar tail.
        CSolar::CreateParms parms;
        parms.SetDefaults();
        parms.nicknameSrc.Clear();
        parms.visitValue = 0;
        parms.parentNicknameID = 0;                    // ID_String::clear
        parms.destructible = 0;
        parms.dynamic = 0;
        parms.destSystem = 0;
        parms.destGateID = 0;                          // ID_String::clear
        parms.prevRing = 0;
        parms.nextRing = 0;
        parms.tradelaneSpaceNameID = 0;
        parms.atmosphereRange = 0.0f;
        parms.dockWithBaseID = 0;

        // HitPts is an integer in the record; DockingBaseId goes into both the DockingBaseId and
        // dockWithBaseID.
        parms.hitPts = (float)info->m_HitPts;
        parms.id = info->m_ObjID;
        parms.objDB = GetClientObjDB();
        parms.dockingBaseID = info->m_DockingBaseID;
        parms.dockWithBaseID = info->m_DockingBaseID;
        parms.pos = info->m_Position;
        parms.ownerPlayer = 0;

        IClientSMath()->QuaternionToMatrix(parms.orient,
                                           info->m_Orientation);

        // The accessory count is not clamped.
        parms.vibeID = (unsigned)info->m_VibeGroupID;
        parms.spaceCostume.m_PartIDs[0] = info->m_CostumeHead;
        parms.voiceID = info->m_VoiceID;
        parms.spaceCostume.m_PartIDs[1] = info->m_CostumeBody;
        parms.spaceCostume.m_PartIDs[2] = info->m_CostumeLeftHand;
        parms.spaceCostume.m_PartIDs[3] = info->m_CostumeRightHand;
        parms.spaceCostume.m_AccessoryCount = info->m_CostumeAccessoryCount;
        for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
        {
            parms.spaceCostume.m_AccessoryIDs[index] = info->m_CostumeAccessory[index];
        }

        parms.equipment = equipment;
        parms.archGroupDescs = info->m_CollisionGroups;

        parms.destructible = info->m_Destructible;
        parms.dynamic = 1;
        parms.nicknameSrc.m_ID = parms.id;

        solar->Init(parms); // the Common export, not virtual
        return true;
    }
} // namespace

void IClientImpl::SendServerCreateSolar(unsigned int /*ClientId*/, const CSolarCreateInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientSolarGameobj* const go = new CClientSolarGameobj();
    EquipDescVector equipment;
    BuildCreateEquipment(&info, equipment);

    if (SinglePlayer())
    {
        if (!go->Find(info.m_ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: SolarCreate - CObject %d not found.",
                  g_IClientSCpp, 0x67, info.m_ObjID);
            delete go;
            return;
        }
    }
    else
    {
        if (!MultiplayerCreateSolar(go, &info, equipment))
        {
            delete go;
            return;
        }
    }

    // No null test on the narrowed object.
    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_SOLAR);
    obj->GetArchetype()->m_Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.m_MarkedBy);
    ClientObjDB_RegisterGameobj(go, false);
    obj->EnableCollisionsR(true);

    // The player's gameobj is fetched before the single-player test.
    IObjRW* const player = GetPlayerObjRW();
    if (SinglePlayer() || player == nullptr)
    {
        return;
    }

    // Both physical spheres; the return values are not read.
    Vector solarCenter = go->GetPosition();
    float solarRadius = 0.0f;
    go->GetPhysicalRadius(solarRadius, solarCenter);
    Vector playerCenter = player->GetPosition();
    float playerRadius = 0.0f;
    player->GetPhysicalRadius(playerRadius, playerCenter);

    // The differences and the summed radius stay on the FPU; the sum is also stored as a
    // float. The squared distance adds dz*dz + dy*dy first, then dx*dx.
    double const dx = (double)solarCenter.x - playerCenter.x;
    double const dy = (double)solarCenter.y - playerCenter.y;
    double const dz = (double)solarCenter.z - playerCenter.z;
    double const reach = (double)playerRadius + solarRadius;
    float const reachStored = (float)reach;
    double const distanceSq = dz * dz + dy * dy + dx * dx;
    if (!(reach * reach > distanceSq))
    {
        return;
    }

    // Only y changes. Below the player: centre.y + both radii on the FPU; otherwise (also
    // unordered) centre.y - the stored float sum.
    Vector clear;
    clear.x = solarCenter.x;
    clear.z = solarCenter.z;
    if (solarCenter.y < playerCenter.y)
    {
        clear.y = (float)((double)solarCenter.y + playerRadius + solarRadius);
    }
    else
    {
        clear.y = (float)((double)solarCenter.y - reachStored);
    }

    // The player's CShip is beamed there with its own rotation.
    CObject* const playerShip = ObjectCast<CObject>(const_cast<CObject*>(player->Cobject()), CObject::CLASS_SHIP);
    if (playerShip == nullptr)
    {
        return;
    }
    playerShip->BeamObject(clear, player->GetTransform().rotation, false);
}

// FUN_0053b220 -- ch2 CREATESHIP. As CREATESOLAR with a Ship gameobj; a single-player hit with
// bMarkedBy first joins the watch list. Then, outside single player, the reputation name
// block.
// Helpers local to this file.
namespace
{
    // The multiplayer arm of CREATESHIP.
    bool MultiplayerCreateShip(CClientShipGameobj* go, CShipCreateInfo const* info,
                               EquipDescVector const& equipment)
    {
        // Retail loads the archetype with no null test (0053b38d..0053b395); the port makes no
        // ship for an archetype the client does not have, as the single-player arm makes none
        // for a missing CObject.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(info->m_ArchetypeNickname);
        if (arch == nullptr)
            return false;
        arch->Load();
        go->Create(arch);
        arch->Release();

        CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);

        // FUN_0052e0a0 on the CSimple head, FUN_004cdc10 on the costume. Port deviation:
        // retail leaves +0x74..+0x90 and +0xb8..+0xe7 as they lie; value-initialisation zeroes
        // them, and CShip::init reads neither.
        CShip::CreateParms parms{};
        InitCreateParmsScratchRetail(&parms);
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

        parms.hitPts = (float)info->m_HitPts;
        parms.id = info->m_ObjID;
        parms.objDB = GetClientObjDB();
        parms.ownerPlayer = info->m_OwnerPlayer;
        parms.pos = info->m_Position;

        IClientSMath()->QuaternionToMatrix(parms.orient,
                                           info->m_Orientation);

        // The accessory count is not clamped.
        parms.velocity = info->m_Velocity;
        parms.angularVelocity = info->m_AngularVelocity;
        parms.vibeID = (unsigned)info->m_VibeGroupID;
        parms.voiceID = info->m_VoiceID;
        parms.rank = info->m_ReputationRank;
        parms.spaceCostume.m_PartIDs[0] = info->m_CostumeHead;
        parms.spaceCostume.m_PartIDs[1] = info->m_CostumeBody;
        parms.spaceCostume.m_PartIDs[2] = info->m_CostumeLeftHand;
        parms.spaceCostume.m_PartIDs[3] = info->m_CostumeRightHand;
        parms.spaceCostume.m_AccessoryCount = info->m_CostumeAccessoryCount;
        for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
        {
            parms.spaceCostume.m_AccessoryIDs[index] = info->m_CostumeAccessory[index];
        }

        parms.equipment = equipment;
        parms.archGroupDescs = info->m_CollisionGroups;

        // A marked record puts this connection's id into +0x58.
        parms.groupNameID = info->m_GroupNameID;
        parms.dockingBaseID = info->m_DockingBaseID;
        if (info->m_MarkedBy != 0)
        {
            parms.markedByPlayerID = GetPlayerConnectionID();
        }
        parms.usingTradelane = info->m_UsingTradelane;

        ship->Init(parms);

        ship->SetGroupID(info->m_GroupID);
        PhySys::RCBegin(ship, info->m_Position, info->m_Velocity, info->m_Orientation,
                        info->m_AngularVelocity);
        return true;
    }
} // namespace

void IClientImpl::SendServerCreateShip(unsigned int /*ClientId*/, const CShipCreateInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientShipGameobj* const go = new CClientShipGameobj();
    EquipDescVector equipment;
    BuildCreateEquipment(&info, equipment);

    if (SinglePlayer())
    {
        if (!go->Find(info.m_ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ShipCreate - CObject %d not found.",
                  g_IClientSCpp, 0xff, info.m_ObjID);
            delete go;
            return;
        }
        if (info.m_MarkedBy != 0)
        {
            go->SetWatchListed((int)GetPlayerConnectionID(), 1);
        }
    }
    else
    {
        if (!MultiplayerCreateShip(go, &info, equipment))
        {
            delete go;
            return;
        }
    }

    // No null test on the narrowed object.
    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_SHIP);
    obj->GetArchetype()->m_Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.m_MarkedBy);
    ClientObjDB_RegisterGameobj(go, false);

    // Outside single player, the record's reputation group re-gets its names and, when the
    // second name carries a mad-lib id, sets them back with that name printed into a 0x18-char
    // buffer (FUN_0041c970). The return values are not read.
    if (SinglePlayer())
    {
        return;
    }
    FmtStr name1;
    FmtStr name2;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(info.m_VibeGroupID, name1, name2, displayName);
    if (name2.m_MadLibID != 0)
    {
        wchar_t printed[0x18];
        name2.Sprintf(printed, 0x18);
        Reputation::Vibe::SetName(info.m_VibeGroupID, name1, name2, printed);
    }
}

// Helpers local to this file.
namespace
{
    // DAT_005dd55c -- 1e10, the "far away" scale the dropper tails aim with.
    constexpr float I_CLIENT_FAR_SCALE = 1.0e10f;

    // The launcher tail CREATEMINE / CREATECOUNTER / CREATEGUIDED share, on the single-player
    // miss path too: the equipment wrapper (FUN_00533100) of SubObjId on a remote owner's
    // gameobj. Retail then calls the wrapper's slot 5 -- FireDirect of the launcher family, the
    // only wrappers a stock server's launcher id names.
    CCliLauncherFX* FindRemoteLauncher(unsigned ownerID, unsigned short subObjID)
    {
        if (ownerID == 0)
        {
            return nullptr;
        }
        if (IsPlayerShipID(ownerID))
        {
            return nullptr;
        }
        CClientGameobj* const owner = ClientObjDB_FindObject(ownerID, 0);
        if (owner == nullptr)
        {
            return nullptr;
        }
        // Retail calls slot 5 on the wrapper of whatever equipment the id names (the CREATEMINE /
        // CREATECOUNTER / CREATEGUIDED tails); the port answers launchers only.
        CClientEquip* const wrapper = owner->FindEquipFX(subObjID);
        if (wrapper == nullptr || CELauncher::Cast(wrapper->GetEquip()) == nullptr)
        {
            return nullptr;
        }
        return static_cast<CCliLauncherFX*>(wrapper);
    }

    // CREATEMINE / CREATECOUNTER (FUN_0053ca40 / FUN_0053cd70, one body apart from the gameobj
    // type and the class mask 0xf / 0x17). The multiplayer CreateParms: the Mine build zeroes
    // Id..Pos and stores HitPts -1 first, the CounterMeasure build only the HitPts -- both then
    // overwrite every one of those, so the default CProjectile::CreateParms is the same record.
    void CreateDroppedProjectile(CClientProjectileGameobj* go, CObject::Class mask,
                                 Archetype::AClassType archClass,
                                 ServerCreateProjectileInfo const* info)
    {
        if (SinglePlayer())
        {
            // A miss deletes the gameobj (no warning) and goes straight to the launcher tail.
            if (!go->Find(info->objID))
            {
                delete go;
                go = nullptr;
            }
        }
        else
        {
            // Retail loads the archetype with no null test and opens the new CMine /
            // CCounterMeasure with it whatever its class (0053cafa..0053cb09). The port treats an
            // archetype the client does not have, or one of another class, as the single-player
            // arm treats a missing CObject: no gameobj, the launcher tail still runs.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info->archetypeNickname);
            if (arch == nullptr || arch->GetClassType() != archClass)
            {
                delete go;
                go = nullptr;
            }
            else
            {
                arch->Load();
                go->Create(arch);
                arch->Release();
                // No null test on the narrowed object.
                CProjectile* const shot = ObjectCast<CProjectile>(go->GetObject(), mask);
                CProjectile::CreateParms parms;
                parms.id = info->objID;
                parms.objDB = GetClientObjDB();
                parms.ownerPlayer = info->ownerPlayer;
                parms.pos = info->position;
                IClientSMath()->QuaternionToMatrix(parms.orient,
                                                   info->orientation);
                parms.velocity = info->velocity;
                parms.angularVelocity = info->angularVelocity;
                parms.ownerID = info->ownerID;
                shot->Init(parms);
                PhySys::RCBegin(static_cast<CSimple*>(shot), info->position, info->velocity,
                                info->orientation, info->angularVelocity);
            }
        }
        if (go != nullptr)
        {
            // No null test on the narrowed object.
            CObject* const obj = ObjectCast<CObject>(go->GetObject(), mask);
            obj->GetArchetype()->m_Companion->Load(1);
            Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
            go->PostCreateInit();
            ClientObjDB_RegisterGameobj(go, false);
        }

        // The dropper that let it go fires at Position + 1e10 * Velocity. The x and y products
        // stay on the FPU; z's is stored to a float before the add.
        CCliLauncherFX* const launcher = FindRemoteLauncher(info->ownerID, info->subObjID);
        if (launcher == nullptr)
        {
            return;
        }
        Vector target;
        target.x = (float)((double)info->velocity.x * I_CLIENT_FAR_SCALE +
                                      info->position.x);
        target.y = (float)((double)info->velocity.y * I_CLIENT_FAR_SCALE +
                                      info->position.y);
        float const farZ = (float)((double)info->velocity.z * I_CLIENT_FAR_SCALE);
        target.z = farZ + info->position.z;
        launcher->FireDirect(&target);
    }
} // namespace

// FUN_0053b910 -- ch2 CREATELOOT: one Loot gameobj per item (ServerLootDesc stride 0x48);
// then, for a kind-1 request, the owner's gameobj plays the cargo-jettisoned sound.
void IClientImpl::SendServerCreateLoot(unsigned int /*ClientId*/, const ServerCreateLootRequest& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    ServerLootDesc const* desc = info.items;
    for (unsigned left = info.count; left != 0; --left, ++desc)
    {
        CClientLootGameobj* const go = new CClientLootGameobj();
        if (SinglePlayer())
        {
            // A miss warns, deletes the gameobj, and the next item follows.
            if (!go->Find(desc->m_LootID))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x17c,
                      "LootCreate - CObject not found.");
                delete go;
                continue;
            }
        }
        else
        {
            // Retail loads the container with no null test (0053b9ea..0053b9f9) and stores a
            // contents archetype it does not have as null, which CClientLootGameobj::
            // ApplyDamageList (Munition.cpp:765) and the HUD read through later. The port
            // skips such an item, as the single-player arm skips one whose CObject is missing.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->m_ContainerNickname);
            Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc->m_ContentsNickname);
            if (arch == nullptr || contents == nullptr)
            {
                delete go;
                continue;
            }
            arch->Load();
            go->Create(arch);
            arch->Release();
            // No null test on the narrowed CLoot.
            CLoot* const loot = ObjectCast<CLoot>(go->GetObject(), CObject::CLASS_LOOT);
            CLoot::CreateParms parms;
            parms.id = desc->m_LootID;
            parms.objDB = GetClientObjDB();
            parms.ownerPlayer = 0;
            parms.hitPts = desc->m_HitPts;
            parms.pos = desc->m_Position;
            IClientSMath()->QuaternionToMatrix(parms.orient,
                                               desc->m_Orientation);
            parms.velocity = desc->m_Velocity;
            parms.angularVelocity = {0.0f, 0.0f, 0.0f};
            parms.markedByPlayerID = 0;
            parms.ownerID = info.ownerID;
            parms.nameID = (int)desc->m_NameOverride;
            parms.contentsArch = contents;
            parms.units = desc->m_Units;
            parms.contentsHitPts = desc->m_ContentsHitPts;
            parms.canAITractor = true;
            parms.temporary = (desc->m_Temporary != 0);
            loot->Init(parms);
            Vector noSpin;
            noSpin = {0.0f, 0.0f, 0.0f};
            PhySys::RCBegin(loot, desc->m_Position, desc->m_Velocity, desc->m_Orientation, noSpin);
        }

        // No null test on the narrowed object.
        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_LOOT);
        obj->GetArchetype()->m_Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        go->SetWatchListed((int)GetPlayerConnectionID(), desc->m_MarkedBy);
        ClientObjDB_RegisterGameobj(go, false);
    }

    // Retail calls FUN_00543f50 on whatever gameobj the owner id finds (0053bc51); its body reads
    // the archetype through its own untested CShip narrow (00543fab). The port plays the sound for
    // a ship only.
    if (info.kind != 1)
        return;

    CClientGameobj* const owner = ClientObjDB_FindObject(info.ownerID, 0);
    if (owner != nullptr && owner->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        static_cast<CClientShipGameobj*>(owner)->PlayCargoJettisonSound();
    }
}

// FUN_0053ca40 -- ch2 CREATEMINE.
void IClientImpl::SendServerCreateMine(unsigned int /*ClientId*/, const ServerCreateProjectileInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CreateDroppedProjectile(new CClientMineGameobj(), CObject::CLASS_MINE, Archetype::A_CLASS_MINE,
                            &info);
}

// FUN_0053d080 -- ch2 CREATEGUIDED. ClientId is not read.
void IClientImpl::SendServerCreateGuided(const unsigned int& /*ClientId*/, const ServerCreateGuidedInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientGuidedGameobj* go = new CClientGuidedGameobj();
    if (SinglePlayer())
    {
        // A miss deletes the gameobj and goes to the launcher tail.
        if (!go->Find(info.objID))
        {
            delete go;
            go = nullptr;
        }
    }
    else
    {
        // Retail loads the archetype with no null test and opens the new CGuided with it
        // whatever its class (0053d132..0053d141). The port treats an archetype the client does
        // not have, or one of another class, as the single-player arm treats a missing CObject:
        // no gameobj, the launcher tail still runs.
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info.archetypeNickname);
        if (arch == nullptr || arch->GetClassType() != Archetype::A_CLASS_MUNITION)
        {
            delete go;
            go = nullptr;
        }
        else
        {
            arch->Load();
            go->Create(arch);
            arch->Release();
            // No null test on the narrowed CGuided; init is the Common export, not virtual.
            CGuided* const guided = ObjectCast<CGuided>(go->GetObject(), CObject::CLASS_GUIDED);
            CGuided::CreateParms parms;
            parms.subTarget = SUBOBJ_ID_NONE;
            parms.ownerPlayer = info.ownerPlayer;
            parms.id = info.objID;
            parms.objDB = GetClientObjDB();
            parms.pos = info.position;
            IClientSMath()->QuaternionToMatrix(parms.orient,
                                               info.orientation);
            parms.ownerID = info.ownerID;
            CClientGameobj* const targetGo = ClientObjDB_FindObject(info.targetID, 0);
            parms.subTarget = info.targetSubObjID;
            parms.target = static_cast<IObjRW*>(targetGo);
            guided->Init(parms);
            PhySys::RCBegin(guided, info.position, parms.velocity, info.orientation,
                            parms.angularVelocity);
        }
    }
    if (go != nullptr)
    {
        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_GUIDED);
        obj->GetArchetype()->m_Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        ClientObjDB_RegisterGameobj(go, false);
    }

    // The launcher that fired it fires at Position minus 1e10 times the orientation's third
    // column. The x and y products are stored to floats before the add; z's stays on the FPU.
    CCliLauncherFX* const launcher = FindRemoteLauncher(info.ownerID, info.subObjID);
    if (launcher == nullptr)
    {
        return;
    }
    Matrix orient;
    IClientSMath()->QuaternionToMatrix(orient,
                                       info.orientation);
    float const farX = (float)(-(double)orient.e[0][2] * I_CLIENT_FAR_SCALE);
    float const farY = (float)(-(double)orient.e[1][2] * I_CLIENT_FAR_SCALE);
    Vector target;
    target.x = farX + info.position.x;
    target.y = farY + info.position.y;
    target.z = (float)(-(double)orient.e[2][2] * I_CLIENT_FAR_SCALE +
                                  info.position.z);
    launcher->FireDirect(&target);
}

// FUN_0053cd70 -- ch2 CREATECOUNTER. ClientId is not read.
void IClientImpl::SendServerCreateCounter(const unsigned int& /*ClientId*/,
                                          const ServerCreateProjectileInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CreateDroppedProjectile(new CClientCounterMeasureGameobj(), CObject::CLASS_COUNTER_MEASURE,
                            Archetype::A_CLASS_COUNTER_MEASURE, &info);
}

// ---------------------------------------------------------------------------------------------
// Object state (slots 52..63)
// ---------------------------------------------------------------------------------------------

// FUN_0053d480 -- ch2 EXPLODEASTEROIDMINE: the gameobj of bucket 8 explodes at its world
// position + offset. No null test on the narrowed object.
void IClientImpl::SendServerExplodeAsteroidMine(unsigned int /*ClientId*/, const MineExplosion& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.mineID, (int)ClientGameobjKind::MED_ASTEROID);
    if (go == nullptr)
    {
        return;
    }
    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_OBJECT);
    Vector const& offset = info.offset;
    Vector pos;
    pos.x = offset.x + obj->GetPosition().x;
    pos.y = obj->GetPosition().y + offset.y;
    pos.z = obj->GetPosition().z + offset.z;
    go->Explode(&pos);
}

// LAB_0053bd40 -- ch1 UPDATEOBJECT: PhySys::RCSet (a failed CSimple narrow passes null); a
// CShip also takes the throttle and the state byte (+0x1a0).
void IClientImpl::SendCommonUpdateObject(unsigned int /*ClientId*/, const CommonUpdateObjectInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    CSimple* const simple = ObjectCast<CSimple>(go->GetObject(), CObject::CLASS_SIMPLE);
    PhySys::RCSet(simple, info.position, info.orientation, (double)info.timestamp);
    CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);
    if (ship == nullptr)
    {
        return;
    }
    ship->SetThrottle(info.throttle);
    ship->SetBehaviorIndex((int)info.state);
}

// FUN_0053bc80 -- ch2 DESTROYOBJECT. The player's ship asks for a zero hull status on type 1
// and captures the camera view (FUN_0054b900); any other gameobj is owned by this connection
// and its CSimple (not tested) re-connects to the client ObjDB. Then slot 103 and, outside
// single player for type 0, the gameobj is unregistered and deleted.
void IClientImpl::SendServerDestroyObject(unsigned int /*ClientId*/, const ServerDestroyObjectInfo& info)
{
    // Retail reads the destroy type as the whole dword at +0x04, i.e. Field_0x04 together
    // with the three pad bytes after it.
    unsigned int destroyType = 0;
    memcpy(&destroyType, reinterpret_cast<unsigned char const*>(&info) + 4, sizeof(destroyType));
    CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    if (IsPlayerShipID(info.objectID))
    {
        if (destroyType == DESTROY_FUSE)
        {
            ReqPlayerHullStatusRetail(0.0f);
        }
        CSpaceApp::ArmDeathCamera();
    }
    else
    {
        go->SetOwnerPlayer(GetPlayerConnectionID());
        CSimple* const simple = ObjectCast<CSimple>(go->GetObject(), CObject::CLASS_SIMPLE);
        simple->Connect(GetClientObjDB());
    }
    go->Destroy((int)destroyType);
    if (SinglePlayer() || destroyType != DESTROY_VANISH)
    {
        return;
    }
    ClientObjDB_Unregister(go);
    delete go;
}

// FUN_0053d940 -- ch2 ACTIVATEOBJECT; the body is TradeLaneSPObjActivate (TradeLaneRingRuntime.cpp).
// Retail reads the argument with no null test.
void IClientImpl::SendServerActivateObject(unsigned int /*ClientId*/, const PayloadServerActivateObject& info)
{
    TradeLaneSPObjActivate(info.objectID, info.activate != 0, info.activateParam);
}

// LAB_0053d500 -- ch2 SYSTEM_SWITCH_OUT.
void IClientImpl::SendServerSystemSwitchOut(unsigned int /*ClientId*/, const ServerSystemSwitchOutInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    // A missing gate is an ERROR. Retail goes on and reads the gate (0053d55a); the port stops
    // after the ERROR.
    CClientGameobj* const gate = ClientObjDB_FindObject(info.gateID, (int)ClientGameobjKind::SOLAR);
    if (gate == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_IClientSCpp, 0x54e,
              "No facilitator found for SystemSwitchOut");
        return;
    }
    // A gate gameobj that is not a solar (m_ManagerKind 2) warns.
    if (gate->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x550,
              "SystemSwitchOut, obj is not a Solar?");
    }

    // The player's behavior manager hears event 3 with {gate id, gate type, ship id}. No null
    // test on the narrowed CEqObj.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player != nullptr)
    {
        CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_EQ_OBJ);
        IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();
        if (behavior != nullptr)
        {
            unsigned int block[3];
            block[0] = info.gateID;
            block[2] = info.shipID;
            unsigned gateType = 0;
            gate->GetType(gateType);
            block[1] = gateType;
            BehaviorManagerEvent event;
            event.type = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
            event.data = block;
            behavior->OnEvent(&event);
        }
    }

    // Any ship but the player's: owned by this connection and control exclusion 1 (no null
    // test on the narrowed CEqObj).
    if (!IsPlayerGameobj(ship))
    {
        ship->SetOwnerPlayer(GetPlayerConnectionID());
        CEqObj* const shipEq = ObjectCast<CEqObj>(ship->GetObject(), CObject::CLASS_EQ_OBJ);
        shipEq->SetControlExclusion(1);
    }

    // Gate type bit 0x40 or 0x800 -> the jump out through it; otherwise the system switch
    // straight away.
    unsigned type = 0;
    gate->GetType(type);
    if ((type & OBJ_JUMP_GATE) != 0 || (type & OBJ_JUMP_HOLE) != 0)
    {
        ship->BeginJumpOut(gate);
    }
    else
    {
        ship->RequestSystemSwitch(gate);
    }
}

// LAB_0053d680 -- ch2 SYSTEM_SWITCH_IN. Retail looks the ship up in every bucket (0053d68e) and
// runs the ship methods on whatever it finds; the port takes it from the ship bucket, as
// SystemSwitchOut does.
void IClientImpl::SendServerSystemSwitchIn(unsigned int /*ClientId*/, const PayloadServerSystemSwitchIn& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    // Retail converts the orientation on both paths.
    Matrix orient;
    IClientSMath()->QuaternionToMatrix(orient,
                                       info.orientation);

    // Jump type bits 0x40 or 0x800 -> the jump in; otherwise the airlock.
    if ((info.jumpObjTypeBits & OBJ_JUMP_GATE) != 0 || (info.jumpObjTypeBits & OBJ_JUMP_HOLE) != 0)
    {
        ship->BeginJumpIn(&info.position, &orient);
    }
    else
    {
        ship->AirlockIn(info.position, orient);
    }
}

// FUN_0053d720 -- ch2 LAND. Retail looks the ship and the dock up in every bucket (0053d72b,
// 0053d744) and narrows the dock to a CSolar with no test (0053d75b..0053d782; Action_Land
// FUN_00542b70 does the same for any ship). The port takes the ship from the ship bucket, drops
// a LAND whose dock is not a solar, and drops one that would take the player's ship into a base
// the universe does not have (SetPlayerBaseIDRetail, FUN_004c4910, reads its system through the
// null base).
void IClientImpl::SendServerLand(unsigned int /*ClientId*/, const ServerLandInfo& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    CClientGameobj* const dock = ClientObjDB_FindObject(info.dockID, 0);
    if (dock != nullptr && dock->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        return;
    }
    if (IsPlayerGameobj(ship))
    {
        unsigned const enterBase =
            (dock != nullptr)
                ? ObjectCast<CEqObj>(dock->GetObject(), CObject::CLASS_SOLAR)->GetDockTarget()
                : info.baseID;
        if ((enterBase & 0x3fffffff) != 0 && Universe::GetBase(enterBase) == nullptr)
        {
            return;
        }
    }

    // With a dock: the player's ship enters the dock's base at once (FUN_0054bc60); any other
    // ship is owned by this connection.
    if (dock != nullptr)
    {
        if (IsPlayerGameobj(ship))
        {
            CEqObj* const dockEq = ObjectCast<CEqObj>(dock->GetObject(), CObject::CLASS_SOLAR);
            EnterBaseFromDock(&dockEq->GetDockTarget());
        }
        else
        {
            ship->SetOwnerPlayer(GetPlayerConnectionID());
        }
    }

    // Outside single player the ship's remote-control session ends.
    if (!SinglePlayer())
    {
        CObject* const obj = const_cast<CObject*>(ship->Cobject());
        PhySys::RCEnd(ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE));
    }

    ship->RequestLand(dock, &info.baseID);
}

// LAB_0053d7e0 -- ch2 LAUNCH. Retail looks the launch object up in every bucket after the beam
// and hands it to LaunchFromDock (FUN_00543d50), which returns at once for a ship that is not
// the player's character (00543d5d..00543d63); for the character's ship, CShip::launch builds a
// CLaunchAction on its untested CEqObj (common 062afda0 reads m_BaseObj->m_TypeBits) and the camera
// reads it again. The port looks it up first and drops a LAUNCH of the character's ship whose
// launch object is not a solar it has.
void IClientImpl::SendServerLaunch(unsigned int /*ClientId*/, const ServerLaunchInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.shipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Launch (): launching object %d not found.",
              g_IClientSCpp, 0x5c4, info.shipID);
        return;
    }

    CClientGameobj* launchGo = nullptr;
    if (info.launchObjID != 0)
    {
        launchGo = ClientObjDB_FindObject(info.launchObjID, 0);
        if ((launchGo == nullptr || launchGo->GetManagerKind() != ClientGameobjKind::SOLAR) &&
            ship->GetID() == GetPlayerCharacterID())
        {
            return;
        }
    }

    // The ship's object (no null test) is beamed to the launch position -- outside single
    // player when launching from a dock, always when not.
    if (info.launchObjID != 0)
    {
        if (!SinglePlayer())
        {
            Matrix orient;
            IClientSMath()->QuaternionToMatrix(
                orient,
                info.orientation);
            ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.position, orient, false);
        }
        ship->LaunchFromDock(launchGo,
                             (int)info.launchPosIndex);
    }
    else
    {
        Matrix orient;
        IClientSMath()->QuaternionToMatrix(
            orient,
            info.orientation);
        ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.position, orient, false);
    }

    SetPlayerLaunchAcknowledged(true); // DAT_00678b96
}

// LAB_0053d920 -- ch2 REQUESTCREATESHIPRESP: DAT_00678b95 = 1, DAT_00678b94 = bSuccess,
// DAT_00673378 = ShipId.
void IClientImpl::SendServerRequestCreateShipResp(unsigned int /*ClientId*/, bool success, unsigned int shipID)
{
    SetPlayerCreateShipResponse((unsigned char)success, shipID);
}

// LAB_0053d9d0 -- ch2 REQUEST_SPACE_SCRIPT. The first argument is never read.
void IClientImpl::SendServerRequestSpaceScript(unsigned int /*ClientId*/, const ServerRequestSpaceScriptInfo& info)
{
    CClientGameobj* const object = ClientObjDB_FindObject(info.objectID, 0);
    if (object == nullptr)
    {
        return;
    }

    // Mode 1: the script camera (FUN_0054bb10) keeps the transform it has.
    if (info.cameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
    {
        CSpaceApp::SetupScriptCamera(object, nullptr, info.name);
        return;
    }

    // Mode 2: identity orientation at the given position. Any other mode does nothing.
    if (info.cameraMode != REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        return;
    }
    Transform transform;
    MatrixSetIdentity(transform.rotation);
    BitCopy(transform.translation.x, info.posXBits);
    BitCopy(transform.translation.y, info.posYBits);
    BitCopy(transform.translation.z, info.posZBits);
    CSpaceApp::SetupScriptCamera(object, &transform, info.name);
}

// LAB_0053bdd0 -- ch2 DAMAGEOBJECT. The gameobj takes the damage (slot 102); for the player's
// ship every entry then updates the player's own records: equipment (FUN_004c4590 =
// FUN_004c43d0, or FUN_004c4320 when gone or separated), collision groups (FUN_004c4000) and the
// hull (FUN_004c4f80). Retail constructs one more EquipDesc that nothing reads.
void IClientImpl::SendServerDamageObject(unsigned int /*ClientId*/, unsigned int objectID, const DamageList& damage)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    go->ApplyDamageList(damage);
    if (!IsPlayerShipID(objectID))
    {
        return;
    }
    CEqObj* const eq = ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ);
    // Retail uses the narrowed object untested (0053be10..0053be33): the gameobj under the
    // player's ship id need not be a ship (a loot the server created with it after the ship
    // was removed). The port leaves the player's records alone then.
    if (eq == nullptr)
    {
        return;
    }
    for (std::list<DamageEntry>::const_iterator it = damage.m_Entries.begin();
         it != damage.m_Entries.end(); ++it)
    {
        unsigned short const id = it->m_SubObjID;
        if (SubObjectID::IsEquipID(id))
        {
            if (it->m_Fate != DamageEntry::SubObjFate::NONE)
            {
                RemovePlayerEquipRetail(0, id, -1);
                continue;
            }
            CEquip* const equip = eq->GetMutableEquipManager().FindByID(id);
            if (equip == nullptr)
            {
                RemovePlayerEquipRetail(0, id, -1);
                continue;
            }
            EquipDesc desc;
            if (equip->GetEquipDesc(desc))
            {
                ModifyPlayerEquipRetail(desc.m_ID, &desc.GetHardpoint(), desc.m_Count, desc.m_Health,
                                        desc.m_Equipped);
            }
        }
        else if (SubObjectID::IsArchGroupID(id))
        {
            ArchGroup* const group = eq->GetMutableArchGroups().FindByID(id);
            if (group != nullptr)
            {
                SetPlayerCollisionGroupHealthRetail(id, group->GetRelativeHealth());
            }
        }
        else if (id == SUBOBJ_ID_ROOT)
        {
            SetPlayerHealthScaleRetail(eq->GetRelativeHealth());
        }
    }
}

// FUN_0053c5d0 -- ch2 ITEMTRACTORED. The tractoring ship's equipment-FX wrapper
// (FUN_00533100) lets the tractor drop the loot (FUN_0052f9a0). Then, outside single player,
// the loot (CLoot; retail does not test it) loses the units.
void IClientImpl::SendServerItemTractored(unsigned int /*ClientId*/, const PayloadServerItemTractored& info)
{
    CClientGameobj* const tractoring = ClientObjDB_FindObject(info.shipID, 0);
    if (tractoring != nullptr)
    {
        CClientEquip* const wrapper = tractoring->FindEquipFX(info.tractorEquipID);
        if (wrapper != nullptr)
        {
            CliTractorEquipFXDropLoot(wrapper, info.lootID,
                                      (int)info.unitsTaken);
        }
    }
    if (SinglePlayer())
    {
        return;
    }
    CClientGameobj* const lootGo = ClientObjDB_FindObject(info.lootID, 0);
    if (lootGo == nullptr)
    {
        return;
    }
    // Retail uses the CLoot narrow untested (0053c642); the port skips an id that is no loot.
    CLoot* const loot = ObjectCast<CLoot>(lootGo->GetObject(), CObject::CLASS_LOOT);
    if (loot == nullptr)
    {
        return;
    }
    loot->RemoveUnits(info.unitsTaken);
}

// LAB_0053c660 -- ch2 USE_ITEM. Outside single player the gameobj's cargo stack shrinks
// (retail does not test the narrowed CEqObj). Then, for the player's ship, the player's own
// item (DAT_00672960) through FUN_004c4320.
void IClientImpl::SendServerUseItem(unsigned int /*ClientId*/, const PayloadServerUseItem& info)
{
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(info.objectID, 0);
        if (go != nullptr)
        {
            // Retail uses the narrow untested (0053c69f..0053c6a7); the port skips the step for a
            // gameobj that is no equipped object.
            CEqObj* const eq = ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ);
            CECargo* const cargo =
                (eq != nullptr) ? CECargo::Cast(eq->GetMutableEquipManager().FindByID(info.equipID)) : nullptr;
            if (cargo != nullptr)
            {
                cargo->RemoveFromStack(info.count);
            }
        }
    }
    if (!IsPlayerShipID(info.objectID))
    {
        return;
    }
    EquipDesc* const desc = GetPlayerEquipDescListRetail().FindEquipmentItem(info.equipID);
    if (desc == nullptr)
    {
        return;
    }
    int const count = (int)info.count;
    if (desc->m_Count > count)
    {
        RemovePlayerEquipRetail(1, desc->m_ID, count);
        return;
    }
    RemovePlayerEquipRetail(0, desc->m_ID, count);
}

// ---------------------------------------------------------------------------------------------
// Comm / reputation / cargo (slots 68..89)
// ---------------------------------------------------------------------------------------------

// LAB_0053bfb0 -- ch2 SENDCOMM. CommCostume is the sender's Costume by value (four
// parts, eight accessories, the count -- 13 of the 23 dwords), TextIds the text-id array.
// HUDComm.cpp ClientSendComm.
void IClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip)
{
    ClientSendComm(clientID, senderID, receiverID, voiceID, commCostume, captionIDs, textIDs, textCount,
                   permutationIDs, duration, receiverIsOwnShip);
}

// LAB_0053c2a0 -- ch2 SENDNNMESSAGE: the NeuroNet voice queue.
void IClientImpl::SendServerSendNNMessage(unsigned int /*ClientId*/, unsigned int messageID)
{
    NNVoiceEnqueue(messageID, 0);
}

// LAB_0053de70: a costume hint (Kind 1) preloads its costume (FUN_004cc900). Kind is read with
// no null test, although the receivers pass NULL for any wire Kind but 1 -- kept as retail has
// it.
void IClientImpl::SendServerLoadHint(const unsigned int& /*ClientId*/, CBaseHint* hint)
{
    if (hint->GetKind() == LOAD_HINT_KIND_COSTUME)
    {
        Costume copy;
        copy = static_cast<CCostumeHint*>(hint)->GetCost();
        HUDCommPreloadCostume(&copy);
    }
}

// FUN_0053da90 -- ch2 SETGROUPFEELINGS: the relations copied, the name into a TString<16>
// (clamped to 15), Reputation::set.
void IClientImpl::SendServerSetGroupFeelings(unsigned int /*ClientId*/, const ServerSetGroupFeelingsInfo& info)
{
    // Untested; a zero count still allocates.
    Reputation::Relation* const copy = static_cast<Reputation::Relation*>(
        ::operator new((unsigned int)info.relationCount * sizeof(Reputation::Relation)));
    for (unsigned int index = 0; index < (unsigned int)info.relationCount; ++index)
    {
        copy[index] = info.relations[index];
    }
    FixedString<16> name;
    name = info.name;
    Reputation::Set(name, copy, info.relationCount);
    ::operator delete(copy);
}

// LAB_0053bf80 -- ch2 REQUEST_RETURNED: the ship's pending-request answer (FUN_00546d00). Retail
// looks the id up in every bucket (0053bf87) and runs the ship method on whatever it finds; the
// port takes it from the ship bucket.
void IClientImpl::SendServerRequestReturned(const unsigned int& /*ClientId*/, unsigned int shipID, int requestType,
                                            int response, int extra)
{
    CClientGameobj* const go =
        ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    static_cast<CClientShipGameobj*>(go)->RequestReturned(requestType, response, extra);
}

// FUN_0053deb0 -- ch2 REMOTEOBJECTCARGOUPDATE: a CShip syncs its cargo. Flag is not read.
void IClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& /*ClientId*/, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char /*Flag*/)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    CEqObj* const eq =
        ObjectCast<CEqObj>(const_cast<CObject*>(go->Cobject()), CObject::CLASS_SHIP);
    if (eq == nullptr)
    {
        return;
    }
    EquipDescList const cargoList(cargo);
    eq->SyncCargo(cargoList);
}

// FUN_0053df80 -- ch2 OBJECTCARGOUPDATE. Outside single player the gameobj's cargo is updated
// or added (retail does not test the narrowed CEqObj). Then, for the player's ship, the
// player's own item: FUN_004c4590 while Count > 0, else FUN_004c4320; no such item:
// FUN_004c4170.
void IClientImpl::SendServerObjectCargoUpdate(const unsigned int& /*ClientId*/, unsigned int objectID,
                                              const EquipDesc& item)
{
    EquipDesc const* const desc = &item;
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
        // Retail uses the narrow untested (0053dfc5..0053dfd4); the port skips the step for a
        // gameobj that is no equipped object.
        CEqObj* const eq =
            (go != nullptr) ? ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ) : nullptr;
        if (eq != nullptr)
        {
            CEquip* const equip = eq->GetMutableEquipManager().FindByID(desc->m_ID);
            if (equip == nullptr)
            {
                eq->AddItem(*desc);
            }
            else
            {
                CECargo* const cargo = CECargo::Cast(equip);
                if (cargo != nullptr)
                {
                    cargo->SetCount((unsigned)desc->m_Count);
                    cargo->SetHitPoints(desc->m_Health * cargo->EquipArch()->m_HitPts);
                }
            }
        }
    }
    if (!IsPlayerShipID(objectID))
    {
        return;
    }
    if (GetPlayerEquipDescListRetail().FindEquipmentItem(desc->m_ID) == nullptr)
    {
        AddPlayerEquipRetail(0, desc);
        return;
    }
    if (desc->m_Count > 0)
    {
        ModifyPlayerEquipRetail(desc->m_ID, &desc->GetHardpoint(), desc->m_Count, desc->m_Health, false);
        return;
    }
    RemovePlayerEquipRetail(0, desc->m_ID, -1);
}

// FUN_0053e090 -- ch2 BURNFUSE: retail uses the gameobj as an EquippedObj with no class test
// (slot 112 / 113 at 0053e0d0); the port ignores the fuse for a gameobj that is not one. Lit:
// slot 112, else slot 113; both results are dropped.
void IClientImpl::SendServerBurnFuse(const unsigned int& /*ClientId*/, const ServerBurnFuseInfo& info)
{
    CClientGameobj* const found = ClientObjDB_FindObject(info.objectID, 0);
    if (found == nullptr || !IsEquippedGameobj(found))
    {
        return;
    }
    CClientEquippedObj* const equipped = static_cast<CClientEquippedObj*>(found);
    IDString fuseID;
    fuseID.m_ID = info.fuseID;
    if (info.lit != 0)
    {
        equipped->LightFuse(info.sourceID, &fuseID, info.subObjID, info.atT, info.lifetime);
        return;
    }
    equipped->UnLightFuse(&fuseID, info.subObjID, info.atT);
}

// LAB_0053e100 -- ch2 SET_CAMERA: the static camera (FUN_0054bb50). Fov and Aspect are not
// read.
void IClientImpl::SendServerSetCamera(const unsigned int& /*ClientId*/, const PayloadServerSetCamera& info)
{
    Transform csys;
    IClientSMath()->QuaternionToMatrix(csys.rotation, info.orient);
    csys.translation.x = info.position.x;
    csys.translation.y = info.position.y;
    csys.translation.z = info.position.z;
    CSpaceApp::SetStaticCameraTransform(&csys);
}

// LAB_0053e170 -- ch2 REVERT_CAMERA.
void IClientImpl::SendServerRevertCamera(const unsigned int& /*ClientId*/)
{
    CSpaceApp::RequestCameraMode("player");
}

// ---------------------------------------------------------------------------------------------
// ch1 common traffic (slots 91..100)
// ---------------------------------------------------------------------------------------------

// LAB_0053c310 -- SET_WEAPON_GROUP (DAT_00674c0c, FUN_004f5e50).
void IClientImpl::SendCommonSetWeaponGroup(unsigned int /*ClientId*/, const unsigned char* data, unsigned int size)
{
    g_WeaponGroups.ReadFromServer(reinterpret_cast<char const*>(data), (int)size);
}

// FUN_0053c330 -- SET_VISITED_STATE, Data = {int count, then count records of 5 bytes
// {dword id, byte flags}}: FUN_004c4e00(id, flags, 0) for each. Retail does not read Size; the
// port ignores a block that does not hold its count and records.
void IClientImpl::SendCommonSetVisitedState(unsigned int /*ClientId*/, unsigned char* data, unsigned int size)
{
    if (size < 4)
    {
        return;
    }
    int blockCount = 0;
    memcpy(&blockCount, data, sizeof(blockCount));
    if ((unsigned int)blockCount > (size - 4) / 5)
    {
        return;
    }
    unsigned char const* const info = data;
    int count = 0;
    memcpy(&count, info, sizeof(count));
    unsigned char const* record = info + 4;
    for (int index = 0; index < count; ++index)
    {
        unsigned id = 0;
        memcpy(&id, record, sizeof(id));
        SetPlayerVisitFlagsRetail(id, record[4], false);
        record += 5;
    }
}

// FUN_0053c370 -- REQUEST_BEST_PATH, Data = {+4 count, +8 byte, +0xc records of 0x14
// {Vector, +0x0c, +0x10}}: DAT_006720a8 = the byte, FUN_004c46c0 (waypoints reset), then
// FUN_004c4780(&rec, rec+0x10, rec+0x0c) for each record but the last, which gets
// FUN_004c4ea0() in place of rec+0x0c. The count is re-read every pass. Retail does not read
// Size; the port ignores a block that does not hold its header and records.
void IClientImpl::SendCommonRequestBestPath(unsigned int /*ClientId*/, const unsigned char* data,
                                            unsigned int size)
{
    unsigned char const* const info = data;
    if (size < 0xc)
    {
        return;
    }
    int blockCount = 0;
    memcpy(&blockCount, info + 4, sizeof(blockCount));
    if (blockCount > 0 && (unsigned int)blockCount > (size - 0xc) / 0x14)
    {
        return;
    }
    g_NavMapNoBestPath = info[8];
    ResetPlayerWaypointsRetail();
    unsigned char const* record = info + 0xc;
    for (int index = 0;; ++index)
    {
        int count = 0;
        memcpy(&count, info + 4, sizeof(count));
        if (index >= count)
        {
            break;
        }
        Vector pos;
        memcpy(&pos, record, sizeof(pos));
        // Content's FBestPathPoint: +0x0c ObjectId, +0x10 SystemId.
        unsigned objectID = 0;
        unsigned systemID = 0;
        memcpy(&objectID, record + 0xc, sizeof(objectID));
        memcpy(&systemID, record + 0x10, sizeof(systemID));
        if (index == count - 1)
        {
            AddPlayerWaypointRetail(pos, systemID, GetPlayerWaypointTailTagRetail());
        }
        else
        {
            AddPlayerWaypointRetail(pos, systemID, objectID);
        }
        record += 0x14;
    }
}

// LAB_0053c3d0 -- REQUEST_PLAYER_STATS: the block, its ship-kill table and its reputation
// table to FUN_004a8e40 (NNPlayerInfo.cpp). ClientId is not read; retail does not read Size,
// the port ignores a block that does not hold its header and both tables.
void IClientImpl::SendCommonRequestPlayerStats(unsigned int /*ClientId*/, const unsigned char* data,
                                               unsigned int size)
{
    unsigned char const* const stats = data;
    if (size < 0x34)
    {
        return;
    }
    unsigned killEntries = 0;
    unsigned repEntries = 0;
    memcpy(&killEntries, data + 0x20, sizeof(killEntries));
    memcpy(&repEntries, data + 0x30, sizeof(repEntries));
    unsigned const tableEntries = (size - 0x34) / 8;
    if (killEntries > tableEntries || repEntries > tableEntries - killEntries)
    {
        return;
    }
    unsigned shipKillCount = 0;
    memcpy(&shipKillCount, stats + 0x20, sizeof(shipKillCount));
    unsigned char const* const shipKills = stats + 0x34;
    NNPlayerInfoOnPlayerStats(stats, shipKills, shipKills + shipKillCount * 8);
}

// LAB_0053c3f0 -- POP_UP_DIALOG (FUN_0048a380).
void IClientImpl::SendCommonPopUpDialog(unsigned int /*ClientId*/, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons)
{
    NNMissionMessagePopUp(&title, &text, buttons);
}

// LAB_0053c410 -- REQUEST_GROUP_POSITIONS (retail FUN_0048d8a0 never reads Size; the port's
// bounds the records by it).
void IClientImpl::SendCommonRequestGroupPositions(unsigned int /*ClientId*/, unsigned char* data,
                                                  unsigned int size)
{
    NavMapSetGroupPositions(data, size);
}

// LAB_0053c430 -- SET_MISSION_LOG: the story star's history replaced (FUN_004ba430).
void IClientImpl::SendCommonSetMissionLog(unsigned int /*ClientId*/, unsigned char* data, unsigned int size)
{
    StoryStarLoadHistory(data, (int)size);
}

// LAB_0053c450 -- SET_INTERFACE_STATE (FUN_004c8190, the first dword).
void IClientImpl::SendCommonSetInterfaceState(unsigned int /*ClientId*/, unsigned char* data,
                                              unsigned int size)
{
    // Retail reads the first dword whatever the block's size; the port ignores a shorter block.
    if (size < 4)
    {
        return;
    }
    AssignGameSessionFlags(*reinterpret_cast<unsigned const*>(data));
}

// LAB_0053c460 -- REQUEST_RANK_LEVEL (FUN_004c55e0, the first dword).
void IClientImpl::SendCommonRequestRankLevel(unsigned int /*ClientId*/, unsigned char* data,
                                             unsigned int size)
{
    // Retail reads the first dword whatever the block's size; the port ignores a shorter block.
    if (size < 4)
    {
        return;
    }
    SetPlayerRankLevelRetail(*reinterpret_cast<int const*>(data));
}

// FUN_0053db60 -- ch2 SETDIRECTIVE on the player's ship (no null test on the narrowed CEqObj or
// its behavior manager). Kinds 0..4 build the op and set it; 5 sets the idle directive with no
// op and zeroes the current behavior's throttle and cruise. The IDirectiveInfo is a behavior
// directive for Delay, Dock, Follow, Goto or Idle, or a cancel with behavior -1.
void IClientImpl::SendServerSetDirective(const unsigned int& /*ClientId*/, const PayloadServerSetDirective& info)
{
    IObjRW* const playerObj = GetPlayerObjRW();
    if (playerObj == nullptr)
    {
        return;
    }
    CClientGameobj* const player = static_cast<CClientGameobj*>(playerObj);
    CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_SHIP);
    IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();

    switch (info.directiveKind)
    {
    case DIRECTIVE_KIND_CANCEL:
    {
        pub::AI::CDirectiveCancelOp op;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, 0xffffffff), &op);
        break;
    }
    case DIRECTIVE_KIND_DELAY:
    {
        pub::AI::CDirectiveDelayOp op;
        op.m_DelaySeconds = info.delaySeconds;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DELAY), &op);
        break;
    }
    case DIRECTIVE_KIND_DOCK:
    {
        pub::AI::CDirectiveDockOp op;
        op.m_DockObjectID = info.dockObjectID;
        op.m_NextRingID = info.dockSecondaryObjectID;
        op.m_HasDockPortIndex = info.dockApproachCleared;
        op.m_DockPortIndex = info.dockPortIndex;
        op.m_TetherObjectID = (int32_t)info.proxTargetID;
        op.m_TetherNearRange = info.proxNearDist;
        op.m_TetherFarRange = info.proxFarDist;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DOCK), &op);
        break;
    }
    case DIRECTIVE_KIND_FOLLOW:
    {
        pub::AI::CDirectiveFollowOp op;
        op.m_TargetID = info.followTargetID;
        op.m_FollowDistance = info.followDistance;
        op.m_FollowOffsetX = info.followOffset.x;
        op.m_FollowOffsetY = info.followOffset.y;
        op.m_FollowOffsetZ = info.followOffset.z;
        op.m_EngageRange = info.followEngageRange;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FOLLOW), &op);
        break;
    }
    case DIRECTIVE_KIND_GOTO:
    {
        pub::AI::CDirectiveGotoOp op;
        op.m_GotoKind = info.gotoMode;
        op.m_Destination = info.gotoDestination;
        op.m_TargetID = info.gotoTargetID;
        op.m_SplineP1X = info.splineP1.xBits;
        op.m_SplineP1Y = info.splineP1.yBits;
        op.m_SplineP1Z = info.splineP1.zBits;
        op.m_SplineP2X = info.splineP2.xBits;
        op.m_SplineP2Y = info.splineP2.yBits;
        op.m_SplineP2Z = info.splineP2.zBits;
        op.m_SplineP0X = info.splineP0.xBits;
        op.m_SplineP0Y = info.splineP0.yBits;
        op.m_SplineP0Z = info.splineP0.zBits;
        op.m_SplineP3X = info.splineP3.xBits;
        op.m_SplineP3Y = info.splineP3.yBits;
        op.m_SplineP3Z = info.splineP3.zBits;
        op.m_ArrivalRange = info.gotoRange;
        op.m_MaxSpeed = info.gotoSpeed;
        op.m_FlyThrough = info.gotoFlyThrough;
        op.m_Field59 = info.Field_0x8d;
        op.m_GotoCruise = info.gotoCruise;
        op.m_GotoNoCruise = info.gotoNoCruise;
        op.m_TetherObjectID = info.proxTargetID;
        op.m_TetherNearRange = info.proxNearDist;
        op.m_TetherFarRange = info.proxFarDist;
        op.m_DisableAvoidance = info.gotoDisableAvoidance;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_GOTO), &op);
        break;
    }
    case DIRECTIVE_KIND_IDLE:
    {
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_IDLE), nullptr);
        behavior->UpdateCurrentBehaviorThrottle(0.0f);
        behavior->UpdateCurrentBehaviorCruise(false);
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------------------------------------
// Misc object updates (slots 109..124)
// ---------------------------------------------------------------------------------------------

// LAB_0053db40 -- ch2 SCANNOTIFY: with a player ship, FUN_0048a180.
void IClientImpl::SendServerScanNotify(unsigned int /*ClientId*/, unsigned int scannerID, unsigned int goodID)
{
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    NNMissionMessageShowScanNotice(scannerID, goodID);
}

// LAB_0053e2b0 -- MISCOBJUPDATE 0x0009: a CShip's multiplayer group id (+0x1b4; the server
// sends it from SystemPlayerView_SendGroupChange).
void IClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int /*ClientId*/, unsigned int objectID,
                                                     unsigned int groupID)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go == nullptr)
    {
        return;
    }
    CShip* const ship =
        ObjectCast<CShip>(const_cast<CObject*>(go->Cobject()), CObject::CLASS_SHIP);
    if (ship == nullptr)
    {
        return;
    }
    ship->SetGroupID(groupID);
}

// LAB_0053e370 -- MISCOBJUPDATE 0x0002, the multiplayer mission-offer answer: DAT_0067334c =
// MissionSetBy, DAT_00673348 = MissionId, then FUN_004557d0 on the offer's ScriptSequence
// (DAT_00673350) when there is one.
void IClientImpl::SendServerMiscObjUpdateMission(unsigned int /*ClientId*/, unsigned int missionID,
                                                 unsigned int missionSetBy)
{
    SetMissionOfferAnswerRetail(missionID, missionSetBy);
    GFScriptSequence* const sequence = GetMissionOfferSequenceRetail();
    if (sequence != nullptr)
        sequence->OnMissionOfferAnswered();
}

// LAB_0053e3a0: FUN_0046b0f0 with the string (MSVCP60's _Nullstr when empty). ClientId is not
// read.
void IClientImpl::SendServerMiscObjUpdateMotd(unsigned int /*ClientId*/, const std::wstring& motd)
{
    ChatSetServerMotd(motd.c_str());
}

// FUN_0053e2f0 -- MISCOBJUPDATE 0x0028: a CEqObj's vibe (+0x104) takes the affiliation; with
// no gameobj but the local character's id, the player's own vibe (FUN_004c4670).
void IClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int /*ClientId*/, unsigned int objectID,
                                                     unsigned int affiliation)
{
    CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
    if (go != nullptr)
    {
        CEqObj* const eq =
            ObjectCast<CEqObj>(const_cast<CObject*>(go->Cobject()), CObject::CLASS_EQ_OBJ);
        if (eq == nullptr)
        {
            return;
        }
        int const vibe = (int)eq->GetVibe();
        Reputation::Vibe::SetAffiliation(vibe, affiliation, true);
        return;
    }
    if (GetPlayerCharacterID() != objectID)
    {
        return;
    }
    int const playerVibe = GetPlayerRepVibeRetail(); // FUN_004c4670 -> DAT_0061226c
    Reputation::Vibe::SetAffiliation(playerVibe, affiliation, true);
}

// FUN_0053e200 -- MISCOBJUPDATE 0x0044.
void IClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank)
{
    ChatSetPlayerRank(playerID, (unsigned)rank); // FUN_0046add0
    if (clientID == playerID)
    {
        int const playerVibe = GetPlayerRepVibeRetail(); // FUN_004c4670
        Reputation::Vibe::SetRank(playerVibe, (unsigned)rank);
    }
    if (SinglePlayer())
    {
        StoryStarSetRankUp(rank); // FUN_004b9b20
    }
}

// LAB_0053e1e0 -- MISCOBJUPDATE 0x0005.
void IClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int /*ClientId*/, unsigned int playerID,
                                                     unsigned int groupID)
{
    ChatSetPlayerGroupID(playerID, groupID); // FUN_0046ad60
}

// LAB_0053e250 -- MISCOBJUPDATE 0x0084.
void IClientImpl::SendServerMiscObjUpdateSystem(unsigned int /*ClientId*/, unsigned int playerID,
                                                unsigned int systemID)
{
    ChatSetPlayerSystemID(playerID, systemID); // FUN_0046ae40
}

// LAB_0053e270: outside single player, the formation member queue is cleared (FUN_004c5680)
// and refilled (FUN_004c56b0). ClientId is not read.
void IClientImpl::SendServerMiscObjUpdateFormation(unsigned int /*ClientId*/,
                                                   const std::vector<unsigned int>& memberIDs)
{
    if (SinglePlayer())
    {
        return;
    }
    RetailU32QueueClear();
    for (unsigned int index = 0; index < memberIDs.size(); ++index)
    {
        RetailU32QueuePushBack(memberIDs[index]);
    }
}

// LAB_0053e1a0 -- ch2 FORMATION_UPDATE on the player's ship. Retail stores whatever gameobj
// the leader id names; the player's behaviour manager then narrows the leader to CEqObj every
// frame and reads through the failed narrow of a loot, mine, missile or countermeasure (Common
// 062ec76f). The port takes a leader that is no ship or solar as one it does not have (no
// leader).
void IClientImpl::SendServerFormationUpdate(unsigned int /*ClientId*/, unsigned int leaderID, const Vector& offset)
{
    IObjRW* const playerObj = GetPlayerObjRW();
    if (playerObj == nullptr)
    {
        return;
    }
    IObjRW* const player = playerObj;
    CClientGameobj* leaderGo = ClientObjDB_FindObject(leaderID, 0);
    if (leaderGo != nullptr && !IsEquippedGameobj(leaderGo))
    {
        leaderGo = nullptr;
    }
    IObjRW* const leader = leaderGo;
    player->SetFormationLeader(leader);
    player->SetFormationOffset(offset);
}

// LAB_0053e3c0 -- SET_MUSIC (FUN_00553340): the last two arguments swap order.
void IClientImpl::SendServerSetMusic(unsigned int /*ClientId*/, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade)
{
    StarSysSetMusicOverride(spaceMusic, dangerMusic, battleMusic, overrideMusic, fade, flag);
}

// LAB_0053e3f0 -- FUN_00553380.
void IClientImpl::SendServerCancelMusic(unsigned int /*ClientId*/)
{
    StarSysClearMusicOverride();
}

// LAB_0053e400 -- ch2 PLAY_SOUND_EFFECT.
void IClientImpl::SendServerPlaySoundEffect(unsigned int /*ClientId*/, unsigned int soundID)
{
    IDString sound;
    sound.m_ID = soundID;
    PlayClientSoundArch(LookupClientSoundArch(&sound), nullptr, nullptr, 0);
}
