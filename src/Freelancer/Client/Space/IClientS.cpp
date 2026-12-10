// The space side of the server's IClient calls: the IClientImpl slots that act on game objects
// in space (create, update, damage and destroy objects, launch, land, system switch, comm, cargo,
// camera, music and so on).
//
// The gameobj a call works on is found with ClientObjDB_FindObject; its IObjAffect methods are
// plain calls through CClientGameobj. An object narrowed with ObjectCast is null unless it
// carries all bits of the class. Where a server value the original uses untested would fault,
// the narrow, the object kind, the archetype or the block size is tested here, and each call
// says so. See IClientImpl.h for the split with IClientImpl.cpp.
//
// Retail: freelancer.exe, Client\space\IClientS.cpp.

#include "Freelancer/IClientImpl.h"
#include "Port/BitCast.h"

#include "Core/Player.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/Munition.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Loadout.h"
#include "Common/IObjInspectImpl.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/PubAI.h"
#include "Common/Reputation.h"
#include "Server/IServerTypes.h"
#include "Common/FixedString.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Space/HUD/HUDComm.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Space/HUD/WeaponGroups.h"
#include "Common/MiscUtil.h"
#include "Common/Audio/ClientSoundArch.h"
#include "PlayerGroup.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "GameFlow/Thorn/Script.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/Missions/NNMissionMessage.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "NeuroNet/NNPlayerInfo.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "PlayerBehavior.h"
#include "PlayerSpawn.h"
#include "RPC/IClientArgs.h"
#include "Server/CreateInfo.h"
#include "Space/Cameras/SpaceCamera.h"
#include "SpaceApp.h"
#include "Space/Environment/StarSys.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "X86Math/X86Math.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "Common/FLIDMaker.h"

#include <list>
#include <stdint.h>
#include <string.h>
#include <vector>

// Helpers local to this file.
namespace
{
    // IClientS.cpp's path string, as the warnings print it.
    char const g_IClientSCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\IClientS.cpp";

    // This file's 3D math engine, acquired on first use by the create, launch, system switch-in
    // and set-camera calls.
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
        // The compare with GetPlayerObjRW the handlers make against a gameobj pointer.
        return static_cast<IObjRW const*>(go) == GetPlayerObjRW();
    }

    // IDirectiveInfo as SendServerSetDirective writes it: {kind, no priority, type}.
    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, unsigned type)
    {
        IDirectiveInfo info;
        info.Kind = kind;
        info.Priority = pub::AI::DIR_PRI_NONE;
        info.BehaviorID = type;
        return info;
    }

    // The local equipment vector CREATESOLAR / CREATESHIP build: the loadout's items, then
    // every item of the create info. AddEquipmentItem(_, false) is the plain append.
    void BuildCreateEquipment(CEqObjCreateInfo const* info, EquipDescVector& out)
    {
        if (info->LoadoutID != 0)
        {
            // The original reads the loadout's items with no null test; here a loadout the
            // client does not have counts as an empty one.
            Loadout::Map const* const map = Loadout::Get(info->LoadoutID);
            if (map != nullptr)
            {
                for (std::vector<EquipDesc>::const_iterator it = map->Items.begin();
                     it != map->Items.end(); ++it)
                {
                    out.AddEquipmentItem(*it, false);
                }
            }
        }
        for (EquipDesc const* it = info->Equipment.begin(); it != info->Equipment.End; ++it)
        {
            out.AddEquipmentItem(*it, false);
        }
    }
} // namespace

// ---------------------------------------------------------------------------------------------
// Shared stubs
// ---------------------------------------------------------------------------------------------

// Empty (PushToClient, SendServerSetCargo, SendServerRepairObject,
// SendServerSetStoryCue; also LocationController's GFDESTROYCHARACTER target).
// Retail: 0x0053aaa0
void IClientImpl::PushToClient(unsigned int /*clientID*/, CDAPacket* /*packet*/)
{
}

void IClientImpl::SendServerSetCargo(unsigned int /*clientID*/, const EquipDescVector& /*cargo*/)
{
}

void IClientImpl::SendServerRepairObject(unsigned int /*clientID*/, const ServerRepairObjectInfo& /*info*/)
{
}

void IClientImpl::SendServerSetStoryCue(const unsigned int& /*clientID*/, const unsigned int& /*cueID*/)
{
}

// Returns 0 (GetSendQSize and GetSendQBytes).
// Retail: 0x0053e180
unsigned int IClientImpl::GetSendQSize(unsigned int /*clientID*/)
{
    return 0;
}

unsigned int IClientImpl::GetSendQBytes(unsigned int /*clientID*/)
{
    return 0;
}

// Returns 0.0.
// Retail: 0x0053e190
double IClientImpl::GetLinkSaturation(unsigned int /*clientID*/)
{
    return 0.0;
}

// Empty (the original shares the body with a Projectile method).
// Retail: 0x0053d4f0
void IClientImpl::SendServerSetGuidedTarget(unsigned int /*clientID*/, unsigned int /*guidedID*/,
                                            unsigned int /*targetID*/, unsigned short /*targetSubObjID*/)
{
}

// Empty (SendServerPlayerListClear and DumpPacketStats).
// Retail: 0x0053e4a0
void IClientImpl::SendServerPlayerListClear(unsigned int /*clientID*/)
{
}

void IClientImpl::DumpPacketStats(const char* /*name*/)
{
}

// ---------------------------------------------------------------------------------------------
// Equipment traffic
// ---------------------------------------------------------------------------------------------

// ch1 FIREWEAPON: FireWeapons on the gameobj (any bucket).
// Retail: 0x0053c2c0
void IClientImpl::SendCommonFireWeapon(unsigned int /*clientID*/, const FireWeaponInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    go->FireWeapons(info.Hardpoints.data(), (unsigned)info.Hardpoints.size(),
                &info.TargetPos, 0);
}

// ch1 ACTIVATEEQUIP: ToggleItem on the gameobj.
// Retail: 0x0053c730
void IClientImpl::SendCommonActivateEquip(unsigned int /*clientID*/, const ActivateEquipInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleItem(&info.EquipID, info.Activate, 0);
}

// ch1 ACTIVATECRUISE: ToggleCruise on the ship (bucket 1).
// Retail: 0x0053c940
void IClientImpl::SendCommonActivateCruise(unsigned int /*clientID*/, const ActivateCruiseInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, (int)ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleCruise(info.Activate, info.DisruptCruise != 0, 0);
}

// ch1 ACTIVATETHRUSTERS: ToggleThrusters on the ship (bucket 1).
// Retail: 0x0053c980
void IClientImpl::SendCommonActivateThrusters(unsigned int /*clientID*/, const ActivateThrustersInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, (int)ClientGameobjKind::SHIP);
    if (go == nullptr)
    {
        return;
    }
    go->ToggleThrusters(info.Activate, 0);
}

// ch1 SETTARGET. Outside single player SetSubTarget first; the target gameobj is
// not tested. SUBOBJ_ID_NONE goes to SetTarget, a gun sub-object to SetGunTarget.
// Retail: 0x0053c9b0
void IClientImpl::SendCommonSetTarget(unsigned int /*clientID*/, const SetTargetInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    if (!SinglePlayer())
    {
        go->SetSubTarget(info.SubObjID, info.TargetObjectID, info.TargetSubObjID);
    }
    CClientGameobj* const targetGo = ClientObjDB_FindObject(info.TargetObjectID, 0);
    IObjRW* const target = targetGo;
    if (info.SubObjID == SUBOBJ_ID_NONE)
    {
        go->SetTarget(target, info.TargetSubObjID, 0);
        return;
    }
    go->SetGunTarget(&info.SubObjID, target, info.TargetSubObjID, 0);
}

// ch1 TRACTOROBJECTS: every target id that resolves, as a non-empty vector, to
// TractorAll. The count is taken once, before the loop.
// Retail: 0x0053c470
void IClientImpl::SendCommonTractorObjects(unsigned int /*clientID*/, const TractorObjectsInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    std::vector<IObjRW*> targets;
    unsigned int const count = (unsigned int)info.TargetIDs.size();
    for (unsigned int index = 0; index < count; ++index)
    {
        CClientGameobj* const found = ClientObjDB_FindObject(info.TargetIDs[index], 0);
        if (found != nullptr)
        {
            targets.push_back(found);
        }
    }
    if (!targets.empty())
    {
        go->TractorAll(&info.TractorEquipID, targets, 0);
    }
}

// ch2 GOTRADELANE. The client id is not read; the body is
// TradeLaneIClientGoTradelane (TradeLaneRingRuntime.cpp).
// Retail: 0x0053c830
void IClientImpl::SendCommonGoTradeLane(unsigned int /*clientID*/, const GoTradelaneInfo& info)
{
    TradeLaneIClientGoTradelane(&info);
}

// ch2 STOPTRADELANE: (client id, ship id, entrance ring id, unused);
// the body is TradeLaneIClientStopTradelane (TradeLaneRingRuntime.cpp).
// Retail: 0x0053c760
void IClientImpl::SendCommonStopTradeLane(unsigned int /*clientID*/, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int /*tradelaneRing2*/)
{
    TradeLaneIClientStopTradelane(shipID, tradelaneRing1);
}

// ch1 JETTISONCARGO: JettisonCargo when the gameobj exists; then, for the player's ship whether
// or not it was found, RemovePlayerEquip.
// Retail: 0x0053c570
void IClientImpl::SendCommonJettisonCargo(unsigned int /*clientID*/, const JettisonCargoInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go != nullptr)
    {
        go->JettisonCargo(info.ItemID, (int)info.Count, 0);
    }
    if (IsPlayerShipID(info.ObjectID))
    {
        RemovePlayerEquip(0, info.ItemID, (int)info.Count);
    }
}

// ---------------------------------------------------------------------------------------------
// Object creation
// ---------------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The multiplayer arm of CREATESOLAR.
    bool MultiplayerCreateSolar(CClientSolarGameobj* go, CSolarCreateInfo const* info,
                                EquipDescVector const& equipment)
    {
        // An archetype the client does not have makes no solar, as the single-player arm makes
        // none for a missing CObject.
        Archetype::CSolarArchetype* const arch = Archetype::GetSolar(info->ArchetypeNickname);
        if (arch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: The server creates solar 0x%08x with solar archetype "
                    "0x%08x, which this client does not have; the solar is left out\n",
                    g_IClientSCpp, __LINE__, info->ObjID, info->ArchetypeNickname);
            return false;
        }
        arch->Load();
        go->Create(arch);
        arch->Release();

        CSolar* const solar = ObjectCast<CSolar>(go->GetObject(), CObject::CLASS_SOLAR);

        // The CEqObj defaults, then the CSolar tail.
        CSolar::CreateParms parms;
        parms.SetDefaults();
        parms.NicknameSrc.Clear();
        parms.VisitValue = 0;
        parms.ParentNicknameID = 0;                    // IDString::Clear
        parms.Destructible = 0;
        parms.Dynamic = 0;
        parms.DestSystem = 0;
        parms.DestGateID = 0;                          // IDString::Clear
        parms.PrevRing = 0;
        parms.NextRing = 0;
        parms.TradelaneSpaceNameID = 0;
        parms.AtmosphereRange = 0.0f;
        parms.DockWithBaseID = 0;

        // HitPts is an integer in the record; DockingBaseID goes into both DockingBaseID and
        // DockWithBaseID.
        parms.HitPts = (float)info->HitPts;
        parms.ID = info->ObjID;
        parms.ObjDB = GetClientObjDB();
        parms.DockingBaseID = info->DockingBaseID;
        parms.DockWithBaseID = info->DockingBaseID;
        parms.Pos = info->Position;
        parms.OwnerPlayer = 0;

        IClientSMath()->QuaternionToMatrix(parms.Orient,
                                           info->Orientation);

        // The accessory count is not clamped.
        parms.VibeID = (unsigned)info->VibeGroupID;
        parms.SpaceCostume.PartIDs[0] = info->CostumeHead;
        parms.VoiceID = info->VoiceID;
        parms.SpaceCostume.PartIDs[1] = info->CostumeBody;
        parms.SpaceCostume.PartIDs[2] = info->CostumeLeftHand;
        parms.SpaceCostume.PartIDs[3] = info->CostumeRightHand;
        parms.SpaceCostume.AccessoryCount = info->CostumeAccessoryCount;
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        {
            parms.SpaceCostume.AccessoryIDs[index] = info->CostumeAccessory[index];
        }

        parms.Equipment = equipment;
        parms.ArchGroupDescs = info->CollisionGroups;

        parms.Destructible = info->Destructible;
        parms.Dynamic = 1;
        parms.NicknameSrc.ID = parms.ID;

        solar->Init(parms); // the Common export, not virtual
        return true;
    }
} // namespace

// ch2 CREATESOLAR. Nothing unless PhySys has a system. Single player attaches to the server's
// CObject (Find); a miss warns and deletes the gameobj. Multiplayer builds the CSolar itself
// (MultiplayerCreateSolar). Then the shared tail: companion Load(1), the mounted equipment
// companions, the instance tree materials, PostCreateInit, SetWatchListed, ObjDB registration
// and collisions on. Finally (multiplayer, with a player ship) a solar that appears over the
// player's ship lifts the ship clear of it.
// Retail: 0x0053ac10
void IClientImpl::SendServerCreateSolar(unsigned int /*clientID*/, const CSolarCreateInfo& info)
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
        if (!go->Find(info.ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: SolarCreate - CObject %d not found.",
                  g_IClientSCpp, 0x67, info.ObjID);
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
    obj->GetArchetype()->Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.MarkedBy);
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

// Helpers local to this file.
namespace
{
    // The multiplayer arm of CREATESHIP.
    bool MultiplayerCreateShip(CClientShipGameobj* go, CShipCreateInfo const* info,
                               EquipDescVector const& equipment)
    {
        // The original loads the archetype with no null test; here an archetype the client does
        // not have makes no ship, as the single-player arm makes none for a missing CObject.
        Archetype::CShipArchetype* const arch = Archetype::GetShip(info->ArchetypeNickname);
        if (arch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: The server creates ship 0x%08x with ship archetype 0x%08x, "
                    "which this client does not have; the ship is left out\n",
                    g_IClientSCpp, __LINE__, info->ObjID, info->ArchetypeNickname);
            return false;
        }
        arch->Load();
        go->Create(arch);
        arch->Release();

        CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);

        // The CSimple head holds its defaults. Value-initialisation zeroes two stretches of the
        // record that the original leaves as they lie; CShip::Init reads neither.
        CShip::CreateParms parms{};
        parms.DockingBaseID = 0;
        parms.VibeID = 0xffffffff;
        parms.SpaceCostume.PartIDs[0] = 0;
        parms.SpaceCostume.PartIDs[1] = 0;
        parms.SpaceCostume.PartIDs[2] = 0;
        parms.SpaceCostume.PartIDs[3] = 0;
        parms.SpaceCostume.AccessoryCount = 0;
        parms.VoiceID = 0;
        parms.FieldE8 = 0;
        parms.GroupNameID = 0;
        parms.Rank = 0;
        parms.UsingTradelane = 0;

        parms.HitPts = (float)info->HitPts;
        parms.ID = info->ObjID;
        parms.ObjDB = GetClientObjDB();
        parms.OwnerPlayer = info->OwnerPlayer;
        parms.Pos = info->Position;

        IClientSMath()->QuaternionToMatrix(parms.Orient,
                                           info->Orientation);

        // The accessory count is not clamped.
        parms.Velocity = info->Velocity;
        parms.AngularVelocity = info->AngularVelocity;
        parms.VibeID = (unsigned)info->VibeGroupID;
        parms.VoiceID = info->VoiceID;
        parms.Rank = info->ReputationRank;
        parms.SpaceCostume.PartIDs[0] = info->CostumeHead;
        parms.SpaceCostume.PartIDs[1] = info->CostumeBody;
        parms.SpaceCostume.PartIDs[2] = info->CostumeLeftHand;
        parms.SpaceCostume.PartIDs[3] = info->CostumeRightHand;
        parms.SpaceCostume.AccessoryCount = info->CostumeAccessoryCount;
        for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        {
            parms.SpaceCostume.AccessoryIDs[index] = info->CostumeAccessory[index];
        }

        parms.Equipment = equipment;
        parms.ArchGroupDescs = info->CollisionGroups;

        // A marked record puts this connection's id into MarkedByPlayerID.
        parms.GroupNameID = info->GroupNameID;
        parms.DockingBaseID = info->DockingBaseID;
        if (info->MarkedBy != 0)
        {
            parms.MarkedByPlayerID = GetPlayerConnectionID();
        }
        parms.UsingTradelane = info->UsingTradelane;

        ship->Init(parms);

        ship->GroupID = info->GroupID;
        PhySys::RCBegin(ship, info->Position, info->Velocity, info->Orientation,
                        info->AngularVelocity);
        return true;
    }
} // namespace

// ch2 CREATESHIP. As CREATESOLAR with a Ship gameobj; a single-player hit with MarkedBy first
// joins the watch list. Then, outside single player, the reputation name block.
// Retail: 0x0053b220
void IClientImpl::SendServerCreateShip(unsigned int /*clientID*/, const CShipCreateInfo& info)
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
        if (!go->Find(info.ObjID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ShipCreate - CObject %d not found.",
                  g_IClientSCpp, 0xff, info.ObjID);
            delete go;
            return;
        }
        if (info.MarkedBy != 0)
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
    obj->GetArchetype()->Companion->Load(1);
    Archetype::LoadMountedEquipmentCompanions(&equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
    go->PostCreateInit();
    go->SetWatchListed((int)GetPlayerConnectionID(), info.MarkedBy);
    ClientObjDB_RegisterGameobj(go, false);

    // Outside single player, the record's reputation group re-gets its names and, when the
    // second name carries a mad-lib id, sets them back with that name printed into a 0x18-char
    // buffer. The return values are not read.
    if (SinglePlayer())
    {
        return;
    }
    FmtStr name1;
    FmtStr name2;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(info.VibeGroupID, name1, name2, displayName);
    if (name2.GetMadLibID() != 0)
    {
        wchar_t printed[0x18];
        name2.Sprintf(printed, 0x18);
        Reputation::Vibe::SetName(info.VibeGroupID, name1, name2, printed);
    }
}

// Helpers local to this file.
namespace
{
    // 1e10, the "far away" scale the dropper tails aim with.
    constexpr float I_CLIENT_FAR_SCALE = 1.0e10f;

    // The launcher tail CREATEMINE / CREATECOUNTER / CREATEGUIDED share, on the single-player
    // miss path too: the equipment wrapper (FindEquipFX) of subObjID on a remote owner's
    // gameobj. The caller then fires it with FireDirect; a stock server's launcher id names
    // only launcher wrappers.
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
        // The original fires the wrapper of whatever equipment the id names (the CREATEMINE /
        // CREATECOUNTER / CREATEGUIDED tails); here only launchers answer.
        CClientEquip* const wrapper = owner->FindEquipFX(subObjID);
        if (wrapper == nullptr || CELauncher::Cast(wrapper->GetEquip()) == nullptr)
        {
            return nullptr;
        }
        return static_cast<CCliLauncherFX*>(wrapper);
    }

    // CREATEMINE / CREATECOUNTER, one body apart from the gameobj type and the class mask. The
    // multiplayer CreateParms: the mine build zeroes ID..Pos and stores HitPts -1 first, the
    // countermeasure build only the HitPts -- both then
    // overwrite every one of those, so the default CProjectile::CreateParms is the same record.
    void CreateDroppedProjectile(CClientProjectileGameobj* go, CObject::Class mask,
                                 Archetype::AClassType archClass,
                                 ServerCreateProjectileInfo const* info)
    {
        if (SinglePlayer())
        {
            // A miss deletes the gameobj (no warning) and goes straight to the launcher tail.
            if (!go->Find(info->ObjID))
            {
                delete go;
                go = nullptr;
            }
        }
        else
        {
            // The original loads the archetype with no null test and opens the new CMine /
            // CCounterMeasure with it whatever its class. Here an archetype the client does not
            // have, or one of another class, counts as the single-player arm's missing CObject:
            // no gameobj, the launcher tail still runs.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info->ArchetypeNickname);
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
                parms.ID = info->ObjID;
                parms.ObjDB = GetClientObjDB();
                parms.OwnerPlayer = info->OwnerPlayer;
                parms.Pos = info->Position;
                IClientSMath()->QuaternionToMatrix(parms.Orient,
                                                   info->Orientation);
                parms.Velocity = info->Velocity;
                parms.AngularVelocity = info->AngularVelocity;
                parms.OwnerID = info->OwnerID;
                shot->Init(parms);
                PhySys::RCBegin(static_cast<CSimple*>(shot), info->Position, info->Velocity,
                                info->Orientation, info->AngularVelocity);
            }
        }
        if (go != nullptr)
        {
            // No null test on the narrowed object.
            CObject* const obj = ObjectCast<CObject>(go->GetObject(), mask);
            obj->GetArchetype()->Companion->Load(1);
            Archetype::HookUpInstanceTreeMaterials(obj->GetIndex());
            go->PostCreateInit();
            ClientObjDB_RegisterGameobj(go, false);
        }

        // The dropper that let it go fires at Position + 1e10 * Velocity. The x and y products
        // stay on the FPU; z's is stored to a float before the add.
        CCliLauncherFX* const launcher = FindRemoteLauncher(info->OwnerID, info->SubObjID);
        if (launcher == nullptr)
        {
            return;
        }
        Vector target;
        target.x = (float)((double)info->Velocity.x * I_CLIENT_FAR_SCALE +
                                      info->Position.x);
        target.y = (float)((double)info->Velocity.y * I_CLIENT_FAR_SCALE +
                                      info->Position.y);
        float const farZ = (float)((double)info->Velocity.z * I_CLIENT_FAR_SCALE);
        target.z = farZ + info->Position.z;
        launcher->FireDirect(&target);
    }
} // namespace

// ch2 CREATELOOT: one Loot gameobj per item;
// then, for a kind-1 request, the owner's gameobj plays the cargo-jettisoned sound.
// Retail: 0x0053b910
void IClientImpl::SendServerCreateLoot(unsigned int /*clientID*/, const ServerCreateLootRequest& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    ServerLootDesc const* desc = info.Items;
    for (unsigned left = info.Count; left != 0; --left, ++desc)
    {
        CClientLootGameobj* const go = new CClientLootGameobj();
        if (SinglePlayer())
        {
            // A miss warns, deletes the gameobj, and the next item follows.
            if (!go->Find(desc->LootID))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x17c,
                      "LootCreate - CObject not found.");
                delete go;
                continue;
            }
        }
        else
        {
            // The original loads the container with no null test and stores a contents
            // archetype it does not have as null, which CClientLootGameobj::ApplyDamageList
            // (Munition.cpp) and the HUD read through later. Here such an item is skipped, as
            // the single-player arm skips one whose CObject is missing.
            Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc->ContainerNickname);
            Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc->ContentsNickname);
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
            parms.ID = desc->LootID;
            parms.ObjDB = GetClientObjDB();
            parms.OwnerPlayer = 0;
            parms.HitPts = desc->HitPts;
            parms.Pos = desc->Position;
            IClientSMath()->QuaternionToMatrix(parms.Orient,
                                               desc->Orientation);
            parms.Velocity = desc->Velocity;
            parms.AngularVelocity = {0.0f, 0.0f, 0.0f};
            parms.MarkedByPlayerID = 0;
            parms.OwnerID = info.OwnerID;
            parms.NameID = (int)desc->NameOverride;
            parms.ContentsArch = contents;
            parms.Units = desc->Units;
            parms.ContentsHitPts = desc->ContentsHitPts;
            parms.CanAITractor = true;
            parms.Temporary = (desc->Temporary != 0);
            loot->Init(parms);
            Vector noSpin;
            noSpin = {0.0f, 0.0f, 0.0f};
            PhySys::RCBegin(loot, desc->Position, desc->Velocity, desc->Orientation, noSpin);
        }

        // No null test on the narrowed object.
        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_LOOT);
        obj->GetArchetype()->Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        go->SetWatchListed((int)GetPlayerConnectionID(), desc->MarkedBy);
        ClientObjDB_RegisterGameobj(go, false);
    }

    // The original plays the sound on whatever gameobj the owner id finds, and the sound reads
    // the archetype through its own untested CShip narrow. Here only a ship plays it.
    if (info.Kind != 1)
        return;

    CClientGameobj* const owner = ClientObjDB_FindObject(info.OwnerID, 0);
    if (owner != nullptr && owner->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        static_cast<CClientShipGameobj*>(owner)->PlayCargoJettisonSound();
    }
}

// ch2 CREATEMINE.
// Retail: 0x0053ca40
void IClientImpl::SendServerCreateMine(unsigned int /*clientID*/, const ServerCreateProjectileInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CreateDroppedProjectile(new CClientMineGameobj(), CObject::CLASS_MINE, Archetype::A_CLASS_MINE,
                            &info);
}

// ch2 CREATEGUIDED. clientID is not read.
// Retail: 0x0053d080
void IClientImpl::SendServerCreateGuided(const unsigned int& /*clientID*/, const ServerCreateGuidedInfo& info)
{
    if (!PhySys::AnyActive())
    {
        return;
    }
    CClientGuidedGameobj* go = new CClientGuidedGameobj();
    if (SinglePlayer())
    {
        // A miss deletes the gameobj and goes to the launcher tail.
        if (!go->Find(info.ObjID))
        {
            delete go;
            go = nullptr;
        }
    }
    else
    {
        // The original loads the archetype with no null test and opens the new CGuided with it
        // whatever its class. Here an archetype the client does not have, or one of another
        // class, counts as the single-player arm's missing CObject: no gameobj, the launcher
        // tail still runs.
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(info.ArchetypeNickname);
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
            parms.SubTarget = SUBOBJ_ID_NONE;
            parms.OwnerPlayer = info.OwnerPlayer;
            parms.ID = info.ObjID;
            parms.ObjDB = GetClientObjDB();
            parms.Pos = info.Position;
            IClientSMath()->QuaternionToMatrix(parms.Orient,
                                               info.Orientation);
            parms.OwnerID = info.OwnerID;
            CClientGameobj* const targetGo = ClientObjDB_FindObject(info.TargetID, 0);
            parms.SubTarget = info.TargetSubObjID;
            parms.Target = static_cast<IObjRW*>(targetGo);
            guided->Init(parms);
            PhySys::RCBegin(guided, info.Position, parms.Velocity, info.Orientation,
                            parms.AngularVelocity);
        }
    }
    if (go != nullptr)
    {
        CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_GUIDED);
        obj->GetArchetype()->Companion->Load(1);
        Archetype::HookUpInstanceTreeMaterials(go->GetIndex());
        go->PostCreateInit();
        ClientObjDB_RegisterGameobj(go, false);
    }

    // The launcher that fired it fires at Position minus 1e10 times the orientation's third
    // column. The x and y products are stored to floats before the add; z's stays on the FPU.
    CCliLauncherFX* const launcher = FindRemoteLauncher(info.OwnerID, info.SubObjID);
    if (launcher == nullptr)
    {
        return;
    }
    Matrix orient;
    IClientSMath()->QuaternionToMatrix(orient,
                                       info.Orientation);
    float const farX = (float)(-(double)orient.e[0][2] * I_CLIENT_FAR_SCALE);
    float const farY = (float)(-(double)orient.e[1][2] * I_CLIENT_FAR_SCALE);
    Vector target;
    target.x = farX + info.Position.x;
    target.y = farY + info.Position.y;
    target.z = (float)(-(double)orient.e[2][2] * I_CLIENT_FAR_SCALE +
                                  info.Position.z);
    launcher->FireDirect(&target);
}

// ch2 CREATECOUNTER. clientID is not read.
// Retail: 0x0053cd70
void IClientImpl::SendServerCreateCounter(const unsigned int& /*clientID*/,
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
// Object state
// ---------------------------------------------------------------------------------------------

// ch2 EXPLODEASTEROIDMINE: the gameobj of bucket 8 explodes at its world
// position + offset. No null test on the narrowed object.
// Retail: 0x0053d480
void IClientImpl::SendServerExplodeAsteroidMine(unsigned int /*clientID*/, const MineExplosion& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.MineID, (int)ClientGameobjKind::MED_ASTEROID);
    if (go == nullptr)
    {
        return;
    }
    CObject* const obj = ObjectCast<CObject>(go->GetObject(), CObject::CLASS_OBJECT);
    Vector const& offset = info.Offset;
    Vector pos;
    pos.x = offset.x + obj->GetPosition().x;
    pos.y = obj->GetPosition().y + offset.y;
    pos.z = obj->GetPosition().z + offset.z;
    go->Explode(&pos);
}

// ch1 UPDATEOBJECT: PhySys::RCSet (a failed CSimple narrow passes null); a
// CShip also takes the throttle and the state (BehaviorIndex).
// Retail: 0x0053bd40
void IClientImpl::SendCommonUpdateObject(unsigned int /*clientID*/, const CommonUpdateObjectInfo& info)
{
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    CSimple* const simple = ObjectCast<CSimple>(go->GetObject(), CObject::CLASS_SIMPLE);
    PhySys::RCSet(simple, info.Position, info.Orientation, (double)info.Timestamp);
    CShip* const ship = ObjectCast<CShip>(go->GetObject(), CObject::CLASS_SHIP);
    if (ship == nullptr)
    {
        return;
    }
    ship->SetThrottle(info.Throttle);
    ship->BehaviorIndex = (int)info.State;
}

// ch2 DESTROYOBJECT. The player's ship asks for a zero hull status on DESTROY_FUSE and arms
// the death camera; any other gameobj is owned by this connection and its CSimple (not tested)
// re-connects to the client ObjDB. Then Destroy and, outside single player for DESTROY_VANISH,
// the gameobj is unregistered and deleted.
// Retail: 0x0053bc80
void IClientImpl::SendServerDestroyObject(unsigned int /*clientID*/, const ServerDestroyObjectInfo& info)
{
    unsigned int const destroyType = info.DestroyType;
    CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
    if (go == nullptr)
    {
        return;
    }
    if (IsPlayerShipID(info.ObjectID))
    {
        if (destroyType == DESTROY_FUSE)
        {
            ReqPlayerHullStatus(0.0f);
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

// ch2 ACTIVATEOBJECT; the body is TradeLaneSPObjActivate (TradeLaneRingRuntime.cpp).
// Retail reads the argument with no null test.
// Retail: 0x0053d940
void IClientImpl::SendServerActivateObject(unsigned int /*clientID*/, const PayloadServerActivateObject& info)
{
    TradeLaneSPObjActivate(info.ObjectID, info.Activate != 0, info.ActivateParam);
}

// ch2 SYSTEM_SWITCH_OUT.
// Retail: 0x0053d500
void IClientImpl::SendServerSystemSwitchOut(unsigned int /*clientID*/, const ServerSystemSwitchOutInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.ShipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    // A missing gate is an ERROR and the call stops there; for the player's own ship the game
    // ends with a message.
    CClientGameobj* const gate = ClientObjDB_FindObject(info.GateID, (int)ClientGameobjKind::SOLAR);
    if (gate == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_IClientSCpp, 0x54e,
              "No facilitator found for SystemSwitchOut");
        // The gate names the system the player's ship goes to; without it the switch never
        // completes.
        if (IsPlayerGameobj(ship))
        {
            DACOM_FatalError(g_IClientSCpp, __LINE__,
                             "The server switches the player's ship out of the system through "
                             "solar 0x%08x, which this client's system files do not have; the "
                             "game cannot go on",
                             info.GateID);
        }
        return;
    }
    // A gate gameobj that is not a solar warns.
    if (gate->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_IClientSCpp, 0x550,
              "SystemSwitchOut, obj is not a Solar?");
    }

    // The player's behavior manager hears EVENT_OBJECT_LEFT_SYSTEM with {gate id, gate type,
    // ship id}. No null
    // test on the narrowed CEqObj.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player != nullptr)
    {
        CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_EQ_OBJ);
        IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();
        if (behavior != nullptr)
        {
            unsigned int block[3];
            block[0] = info.GateID;
            block[2] = info.ShipID;
            unsigned gateType = 0;
            gate->GetType(gateType);
            block[1] = gateType;
            BehaviorManagerEvent event;
            event.EventType = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
            event.Data = block;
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

    // A jump gate or jump hole -> the jump out through it; otherwise the system switch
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

// ch2 SYSTEM_SWITCH_IN. The original looks the ship up in every bucket and runs the ship
// methods on whatever it finds; here it comes from the ship bucket, as SystemSwitchOut does.
// Retail: 0x0053d680
void IClientImpl::SendServerSystemSwitchIn(unsigned int /*clientID*/, const PayloadServerSystemSwitchIn& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.ShipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    // Retail converts the orientation on both paths.
    Matrix orient;
    IClientSMath()->QuaternionToMatrix(orient,
                                       info.Orientation);

    // A jump gate or jump hole -> the jump in; otherwise the airlock.
    if ((info.JumpObjTypeBits & OBJ_JUMP_GATE) != 0 || (info.JumpObjTypeBits & OBJ_JUMP_HOLE) != 0)
    {
        ship->BeginJumpIn(&info.Position, &orient);
    }
    else
    {
        ship->AirlockIn(info.Position, orient);
    }
}

// ch2 LAND. The original looks the ship and the dock up in every bucket and narrows the dock
// to a CSolar with no test (CAction_Land does the same for any ship). Here the ship comes from
// the ship bucket, a LAND whose dock is not a solar is dropped, and so is one that would take
// the player's ship into a base the universe does not have (SetPlayerBaseID reads its system
// through the null base).
// Retail: 0x0053d720
void IClientImpl::SendServerLand(unsigned int /*clientID*/, const ServerLandInfo& info)
{
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(
        ClientObjDB_FindObject(info.ShipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        return;
    }

    CClientGameobj* const dock = ClientObjDB_FindObject(info.DockID, 0);
    if (dock != nullptr && dock->GetManagerKind() != ClientGameobjKind::SOLAR)
    {
        return;
    }
    if (IsPlayerGameobj(ship))
    {
        unsigned const enterBase =
            (dock != nullptr)
                ? ObjectCast<CEqObj>(dock->GetObject(), CObject::CLASS_SOLAR)->GetDockTarget()
                : info.BaseID;
        if ((enterBase & FLIDMaker::ID_VALUE_MASK) != 0 && Universe::GetBase(enterBase) == nullptr)
        {
            return;
        }
    }

    // With a dock: the player's ship enters the dock's base at once; any other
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

    ship->RequestLand(dock, &info.BaseID);
}

// ch2 LAUNCH. The original looks the launch object up in every bucket after the beam and hands
// it to LaunchFromDock, which returns at once for a ship that is not the player's character;
// for the character's ship, CShip's launch builds a CLaunchAction on its untested CEqObj (which
// reads its base object's type bits) and the camera reads it again. Here it is looked up first.
// A launch object the client does not have ends the game with a message when the character's
// ship launches from it: the client and server system files differ, and the ship cannot leave
// the base. A LAUNCH of the character's ship from an object that is not a solar is dropped.
// Retail: 0x0053d7e0
void IClientImpl::SendServerLaunch(unsigned int /*clientID*/, const ServerLaunchInfo& info)
{
    CClientShipGameobj* const ship =
        static_cast<CClientShipGameobj*>(ClientObjDB_FindObject(info.ShipID, (int)ClientGameobjKind::SHIP));
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Launch (): launching object %d not found.",
              g_IClientSCpp, 0x5c4, info.ShipID);
        return;
    }

    CClientGameobj* launchGo = nullptr;
    if (info.LaunchObjID != 0)
    {
        launchGo = ClientObjDB_FindObject(info.LaunchObjID, 0);
        if (launchGo == nullptr && ship->GetID() == GetPlayerCharacterID())
        {
            DACOM_FatalError(g_IClientSCpp, __LINE__,
                             "The server launches the player's ship from object 0x%08x, which "
                             "this client's system files do not have; the game cannot go on",
                             info.LaunchObjID);
        }
        if ((launchGo == nullptr || launchGo->GetManagerKind() != ClientGameobjKind::SOLAR) &&
            ship->GetID() == GetPlayerCharacterID())
        {
            return;
        }
    }

    // The ship's object (no null test) is beamed to the launch position -- outside single
    // player when launching from a dock, always when not.
    if (info.LaunchObjID != 0)
    {
        if (!SinglePlayer())
        {
            Matrix orient;
            IClientSMath()->QuaternionToMatrix(
                orient,
                info.Orientation);
            ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.Position, orient, false);
        }
        ship->LaunchFromDock(launchGo,
                             (int)info.LaunchPosIndex);
    }
    else
    {
        Matrix orient;
        IClientSMath()->QuaternionToMatrix(
            orient,
            info.Orientation);
        ObjectCast<CObject>(ship->GetObject(), CObject::CLASS_OBJECT)->BeamObject(info.Position, orient, false);
    }

    SetPlayerLaunchAcknowledged(true);
}

// ch2 REQUESTCREATESHIPRESP: the answer flag, success and shipID go to
// SetPlayerCreateShipResponse.
// Retail: 0x0053d920
void IClientImpl::SendServerRequestCreateShipResp(unsigned int /*clientID*/, bool success, unsigned int shipID)
{
    SetPlayerCreateShipResponse((unsigned char)success, shipID);
}

// ch2 REQUEST_SPACE_SCRIPT. The first argument is never read.
// Retail: 0x0053d9d0
void IClientImpl::SendServerRequestSpaceScript(unsigned int /*clientID*/, const ServerRequestSpaceScriptInfo& info)
{
    CClientGameobj* const object = ClientObjDB_FindObject(info.ObjectID, 0);
    if (object == nullptr)
    {
        return;
    }

    // REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM: the script camera keeps the transform it has.
    if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM)
    {
        CSpaceApp::SetupScriptCamera(object, nullptr, info.Name);
        return;
    }

    // REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY: identity orientation at the given position. Any
    // other mode does nothing.
    if (info.CameraMode != REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY)
    {
        return;
    }
    Transform transform;
    MatrixSetIdentity(transform.rotation);
    BitCopy(transform.translation.x, info.PosXBits);
    BitCopy(transform.translation.y, info.PosYBits);
    BitCopy(transform.translation.z, info.PosZBits);
    CSpaceApp::SetupScriptCamera(object, &transform, info.Name);
}

// ch2 DAMAGEOBJECT. The gameobj takes the damage (ApplyDamageList); for the player's ship every
// entry then updates the player's own records: equipment (ModifyPlayerEquip, or
// RemovePlayerEquip when gone or separated), collision groups (SetPlayerCollisionGroupHealth)
// and the hull (SetPlayerHealthScale). The original constructs one more EquipDesc that nothing
// reads.
// Retail: 0x0053bdd0
void IClientImpl::SendServerDamageObject(unsigned int /*clientID*/, unsigned int objectID, const DamageList& damage)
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
    // The original uses the narrowed object untested: the gameobj under the player's ship id
    // need not be a ship (a loot the server created with it after the ship was removed). Here
    // the player's records are left alone then.
    if (eq == nullptr)
    {
        return;
    }
    for (std::list<DamageEntry>::const_iterator it = damage.Entries.begin();
         it != damage.Entries.end(); ++it)
    {
        unsigned short const id = it->SubObjID;
        if (SubObjectID::IsEquipID(id))
        {
            if (it->Fate != DamageEntry::SubObjFate::NONE)
            {
                RemovePlayerEquip(0, id, -1);
                continue;
            }
            CEquip* const equip = eq->GetEquipManager().FindByID(id);
            if (equip == nullptr)
            {
                RemovePlayerEquip(0, id, -1);
                continue;
            }
            EquipDesc desc;
            if (equip->GetEquipDesc(desc))
            {
                ModifyPlayerEquip(desc.ID, &desc.GetHardpoint(), desc.Count, desc.Health,
                                        desc.Equipped);
            }
        }
        else if (SubObjectID::IsArchGroupID(id))
        {
            ArchGroup* const group = eq->GetArchGroups().FindByID(id);
            if (group != nullptr)
            {
                SetPlayerCollisionGroupHealth(id, group->GetRelativeHealth());
            }
        }
        else if (id == SUBOBJ_ID_ROOT)
        {
            SetPlayerHealthScale(eq->GetRelativeHealth());
        }
    }
}

// ch2 ITEMTRACTORED. The tractoring ship's equipment-FX wrapper lets the tractor drop the loot
// (CliTractorEquipFXDropLoot). Then, outside single player, the loot loses the units.
// Retail: 0x0053c5d0
void IClientImpl::SendServerItemTractored(unsigned int /*clientID*/, const PayloadServerItemTractored& info)
{
    CClientGameobj* const tractoring = ClientObjDB_FindObject(info.ShipID, 0);
    if (tractoring != nullptr)
    {
        CClientEquip* const wrapper = tractoring->FindEquipFX(info.TractorEquipID);
        if (wrapper != nullptr)
        {
            CliTractorEquipFXDropLoot(wrapper, info.LootID,
                                      (int)info.UnitsTaken);
        }
    }
    if (SinglePlayer())
    {
        return;
    }
    CClientGameobj* const lootGo = ClientObjDB_FindObject(info.LootID, 0);
    if (lootGo == nullptr)
    {
        return;
    }
    // The original uses the CLoot narrow untested; here an id that is no loot is skipped.
    CLoot* const loot = ObjectCast<CLoot>(lootGo->GetObject(), CObject::CLASS_LOOT);
    if (loot == nullptr)
    {
        return;
    }
    loot->RemoveUnits(info.UnitsTaken);
}

// ch2 USE_ITEM. Outside single player the gameobj's cargo stack shrinks. Then, for the
// player's ship, the player's own item through RemovePlayerEquip.
// Retail: 0x0053c660
void IClientImpl::SendServerUseItem(unsigned int /*clientID*/, const PayloadServerUseItem& info)
{
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(info.ObjectID, 0);
        if (go != nullptr)
        {
            // The original uses the narrow untested; here the step is skipped for a gameobj that
            // is no equipped object.
            CEqObj* const eq = ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ);
            CECargo* const cargo =
                (eq != nullptr) ? CECargo::Cast(eq->GetEquipManager().FindByID(info.EquipID)) : nullptr;
            if (cargo != nullptr)
            {
                cargo->RemoveFromStack(info.Count);
            }
        }
    }
    if (!IsPlayerShipID(info.ObjectID))
    {
        return;
    }
    EquipDesc* const desc = GetPlayerEquipDescList().FindEquipmentItem(info.EquipID);
    if (desc == nullptr)
    {
        return;
    }
    int const count = (int)info.Count;
    if (desc->Count > count)
    {
        RemovePlayerEquip(1, desc->ID, count);
        return;
    }
    RemovePlayerEquip(0, desc->ID, count);
}

// ---------------------------------------------------------------------------------------------
// Comm / reputation / cargo
// ---------------------------------------------------------------------------------------------

// ch2 SENDCOMM. commCostume is the sender's Costume by value (four parts, eight accessories,
// the count), textIDs the text-id array. The body is ClientSendComm (HUDComm.cpp).
// Retail: 0x0053bfb0
void IClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip)
{
    ClientSendComm(clientID, senderID, receiverID, voiceID, commCostume, captionIDs, textIDs, textCount,
                   permutationIDs, duration, receiverIsOwnShip);
}

// ch2 SENDNNMESSAGE: the NeuroNet voice queue.
// Retail: 0x0053c2a0
void IClientImpl::SendServerSendNNMessage(unsigned int /*clientID*/, unsigned int messageID)
{
    NNVoiceEnqueue(messageID, 0);
}

// A costume hint (LOAD_HINT_KIND_COSTUME) preloads its costume. The kind is read with no null
// test, although the receivers pass null for any other wire kind -- kept as in the original.
// Retail: 0x0053de70
void IClientImpl::SendServerLoadHint(const unsigned int& /*clientID*/, CBaseHint* hint)
{
    if (hint->GetKind() == LOAD_HINT_KIND_COSTUME)
    {
        Costume copy;
        copy = static_cast<CCostumeHint*>(hint)->GetCost();
        HUDCommPreloadCostume(&copy);
    }
}

// ch2 SETGROUPFEELINGS: the relations copied, the name into a FixedString<16>
// (clamped to 15), Reputation::Set.
// Retail: 0x0053da90
void IClientImpl::SendServerSetGroupFeelings(unsigned int /*clientID*/, const ServerSetGroupFeelingsInfo& info)
{
    // Untested; a zero count still allocates.
    Reputation::Relation* const copy = static_cast<Reputation::Relation*>(
        ::operator new((unsigned int)info.RelationCount * sizeof(Reputation::Relation)));
    for (unsigned int index = 0; index < (unsigned int)info.RelationCount; ++index)
    {
        copy[index] = info.Relations[index];
    }
    FixedString<16> name;
    name = info.Name;
    Reputation::Set(name, copy, info.RelationCount);
    ::operator delete(copy);
}

// ch2 REQUEST_RETURNED: the ship's pending-request answer (RequestReturned). The original
// looks the id up in every bucket and runs the ship method on whatever it finds; here it comes
// from the ship bucket.
// Retail: 0x0053bf80
void IClientImpl::SendServerRequestReturned(const unsigned int& /*clientID*/, unsigned int shipID, int requestType,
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

// ch2 REMOTEOBJECTCARGOUPDATE: a CShip syncs its cargo. Flag is not read.
// Retail: 0x0053deb0
void IClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& /*clientID*/, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char /*flag*/)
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

// ch2 OBJECTCARGOUPDATE. Outside single player the gameobj's cargo is updated or added. Then,
// for the player's ship, the player's own item: ModifyPlayerEquip while Count > 0, else
// RemovePlayerEquip; no such item: AddPlayerEquip.
// Retail: 0x0053df80
void IClientImpl::SendServerObjectCargoUpdate(const unsigned int& /*clientID*/, unsigned int objectID,
                                              const EquipDesc& item)
{
    EquipDesc const* const desc = &item;
    if (!SinglePlayer())
    {
        CClientGameobj* const go = ClientObjDB_FindObject(objectID, 0);
        // The original uses the narrow untested; here the step is skipped for a gameobj that is
        // no equipped object.
        CEqObj* const eq =
            (go != nullptr) ? ObjectCast<CEqObj>(go->GetObject(), CObject::CLASS_EQ_OBJ) : nullptr;
        if (eq != nullptr)
        {
            CEquip* const equip = eq->GetEquipManager().FindByID(desc->ID);
            if (equip == nullptr)
            {
                eq->AddItem(*desc);
            }
            else
            {
                CECargo* const cargo = CECargo::Cast(equip);
                if (cargo != nullptr)
                {
                    cargo->SetCount((unsigned)desc->Count);
                    cargo->SetHitPoints(desc->Health * cargo->EquipArch()->HitPts);
                }
            }
        }
    }
    if (!IsPlayerShipID(objectID))
    {
        return;
    }
    if (GetPlayerEquipDescList().FindEquipmentItem(desc->ID) == nullptr)
    {
        AddPlayerEquip(0, desc);
        return;
    }
    if (desc->Count > 0)
    {
        ModifyPlayerEquip(desc->ID, &desc->GetHardpoint(), desc->Count, desc->Health, false);
        return;
    }
    RemovePlayerEquip(0, desc->ID, -1);
}

// ch2 BURNFUSE: the original uses the gameobj as a CClientEquippedObj with no class test; here
// the fuse is ignored for a gameobj that is not one. Lit: LightFuse, else UnLightFuse; both
// results are dropped.
// Retail: 0x0053e090
void IClientImpl::SendServerBurnFuse(const unsigned int& /*clientID*/, const ServerBurnFuseInfo& info)
{
    CClientGameobj* const found = ClientObjDB_FindObject(info.ObjectID, 0);
    if (found == nullptr || !IsEquippedGameobj(found))
    {
        return;
    }
    CClientEquippedObj* const equipped = static_cast<CClientEquippedObj*>(found);
    IDString fuseID;
    fuseID.ID = info.FuseID;
    if (info.Lit != 0)
    {
        equipped->LightFuse(info.SourceID, &fuseID, info.SubObjID, info.AtT, info.Lifetime);
        return;
    }
    equipped->UnLightFuse(&fuseID, info.SubObjID, info.AtT);
}

// ch2 SET_CAMERA: the static camera. Fov and Aspect are not read.
// Retail: 0x0053e100
void IClientImpl::SendServerSetCamera(const unsigned int& /*clientID*/, const PayloadServerSetCamera& info)
{
    Transform csys;
    IClientSMath()->QuaternionToMatrix(csys.rotation, info.Orient);
    csys.translation.x = info.Position.x;
    csys.translation.y = info.Position.y;
    csys.translation.z = info.Position.z;
    CSpaceApp::SetStaticCameraTransform(&csys);
}

// ch2 REVERT_CAMERA.
// Retail: 0x0053e170
void IClientImpl::SendServerRevertCamera(const unsigned int& /*clientID*/)
{
    CSpaceApp::RequestCameraMode("player");
}

// ---------------------------------------------------------------------------------------------
// ch1 common traffic
// ---------------------------------------------------------------------------------------------

// SET_WEAPON_GROUP.
// Retail: 0x0053c310
void IClientImpl::SendCommonSetWeaponGroup(unsigned int /*clientID*/, const unsigned char* data, unsigned int size)
{
    g_WeaponGroups.ReadFromServer(reinterpret_cast<char const*>(data), (int)size);
}

// SET_VISITED_STATE, data = {VisitedStateHeader, then Count VisitedStateEntry records}:
// SetPlayerVisitFlags(id, flags, false) for each. The original does not read size; here a block
// that does not hold its count and records is ignored.
// Retail: 0x0053c330
void IClientImpl::SendCommonSetVisitedState(unsigned int /*clientID*/, unsigned char* data, unsigned int size)
{
    if (size < sizeof(VisitedStateHeader))
    {
        return;
    }
    VisitedStateHeader const* const header = reinterpret_cast<VisitedStateHeader const*>(data);
    int const count = header->Count;
    if ((unsigned int)count > (size - sizeof(VisitedStateHeader)) / sizeof(VisitedStateEntry))
    {
        return;
    }
    VisitedStateEntry const* entry = reinterpret_cast<VisitedStateEntry const*>(header + 1);
    for (int index = 0; index < count; ++index, ++entry)
    {
        SetPlayerVisitFlags(entry->ID, entry->VisitFlags, false);
    }
}

// REQUEST_BEST_PATH, data = {BestPathHeader, then Count BestPathPoint}: g_NavMapNoBestPath =
// NoPath, ResetPlayerWaypoints, then AddPlayerWaypoint(position, system id, object id) for each
// point but the last, which gets GetPlayerWaypointTailTag() in place of the object id. The
// original does not read size; here a block that does not hold its header and points is
// ignored.
// Retail: 0x0053c370
void IClientImpl::SendCommonRequestBestPath(unsigned int /*clientID*/, const unsigned char* data,
                                            unsigned int size)
{
    if (size < sizeof(BestPathHeader))
    {
        return;
    }
    BestPathHeader const* const header = reinterpret_cast<BestPathHeader const*>(data);
    if (header->Count > 0 &&
        (unsigned int)header->Count > (size - sizeof(BestPathHeader)) / sizeof(BestPathPoint))
    {
        return;
    }
    g_NavMapNoBestPath = header->NoPath;
    ResetPlayerWaypoints();
    BestPathPoint const* point = reinterpret_cast<BestPathPoint const*>(data + sizeof(BestPathHeader));
    for (int index = 0; index < header->Count; ++index, ++point)
    {
        if (index == header->Count - 1)
        {
            AddPlayerWaypoint(point->Position, point->SystemID, GetPlayerWaypointTailTag());
        }
        else
        {
            AddPlayerWaypoint(point->Position, point->SystemID, point->ObjectID);
        }
    }
}

// REQUEST_PLAYER_STATS: the block, its ship-kill table and its reputation table to
// NNPlayerInfoOnPlayerStats (NNPlayerInfo.cpp). clientID is not read; the original does not
// read size, here a block that does not hold its header and both tables is ignored.
// Retail: 0x0053c3d0
void IClientImpl::SendCommonRequestPlayerStats(unsigned int /*clientID*/, const unsigned char* data,
                                               unsigned int size)
{
    if (size < sizeof(PlayerStatsHeader))
    {
        return;
    }
    PlayerStatsHeader const* const block = reinterpret_cast<PlayerStatsHeader const*>(data);
    unsigned int const killEntries = (unsigned int)block->ShipKillCount;
    unsigned int const repEntries = (unsigned int)block->ReputationCount;
    // Both tables hold 8-byte entries.
    static_assert(sizeof(PlayerStatsShipKills) == sizeof(Reputation::Relation),
                  "both player-stats tables have the same entry size");
    unsigned int const tableEntries =
        (size - sizeof(PlayerStatsHeader)) / sizeof(PlayerStatsShipKills);
    if (killEntries > tableEntries || repEntries > tableEntries - killEntries)
    {
        return;
    }
    PlayerStatsShipKills const* const shipKills =
        reinterpret_cast<PlayerStatsShipKills const*>(block + 1);
    NNPlayerInfoOnPlayerStats(block, shipKills,
                              reinterpret_cast<Reputation::Relation const*>(shipKills + killEntries));
}

// POP_UP_DIALOG.
// Retail: 0x0053c3f0
void IClientImpl::SendCommonPopUpDialog(unsigned int /*clientID*/, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons)
{
    NNMissionMessagePopUp(&title, &text, buttons);
}

// REQUEST_GROUP_POSITIONS (the original's receiver never reads size; NavMapSetGroupPositions
// bounds the records by it).
// Retail: 0x0053c410
void IClientImpl::SendCommonRequestGroupPositions(unsigned int /*clientID*/, unsigned char* data,
                                                  unsigned int size)
{
    NavMapSetGroupPositions(data, size);
}

// SET_MISSION_LOG: the story star's history replaced.
// Retail: 0x0053c430
void IClientImpl::SendCommonSetMissionLog(unsigned int /*clientID*/, unsigned char* data, unsigned int size)
{
    StoryStarLoadHistory(data, (int)size);
}

// SET_INTERFACE_STATE (the first dword).
// Retail: 0x0053c450
void IClientImpl::SendCommonSetInterfaceState(unsigned int /*clientID*/, unsigned char* data,
                                              unsigned int size)
{
    // Retail reads the first dword whatever the block's size; the port ignores a shorter block.
    if (size < 4)
    {
        return;
    }
    AssignGameSessionFlags(*reinterpret_cast<unsigned const*>(data));
}

// REQUEST_RANK_LEVEL (the first dword).
// Retail: 0x0053c460
void IClientImpl::SendCommonRequestRankLevel(unsigned int /*clientID*/, unsigned char* data,
                                             unsigned int size)
{
    // Retail reads the first dword whatever the block's size; the port ignores a shorter block.
    if (size < 4)
    {
        return;
    }
    SetPlayerRankLevel(*reinterpret_cast<int const*>(data));
}

// ch2 SETDIRECTIVE on the player's ship (no null test on the narrowed CEqObj or
// its behavior manager). Kinds 0..4 build the op and set it; 5 sets the idle directive with no
// op and zeroes the current behavior's throttle and cruise. The IDirectiveInfo is a behavior
// directive for Delay, Dock, Follow, Goto or Idle, or a cancel with behavior -1.
// Retail: 0x0053db60
void IClientImpl::SendServerSetDirective(const unsigned int& /*clientID*/, const PayloadServerSetDirective& info)
{
    IObjRW* const playerObj = GetPlayerObjRW();
    if (playerObj == nullptr)
    {
        return;
    }
    CClientGameobj* const player = static_cast<CClientGameobj*>(playerObj);
    CEqObj* const playerEq = ObjectCast<CEqObj>(player->GetObject(), CObject::CLASS_SHIP);
    IBehaviorManager* const behavior = playerEq->GetBehaviorInterface();

    switch (info.DirectiveKind)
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
        op.DelaySeconds = info.DelaySeconds;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DELAY), &op);
        break;
    }
    case DIRECTIVE_KIND_DOCK:
    {
        pub::AI::CDirectiveDockOp op;
        op.DockObjectID = info.DockObjectID;
        op.NextRingID = info.DockSecondaryObjectID;
        op.HasDockPortIndex = info.DockApproachCleared;
        op.DockPortIndex = info.DockPortIndex;
        op.TetherObjectID = (int32_t)info.ProxTargetID;
        op.TetherNearRange = info.ProxNearDist;
        op.TetherFarRange = info.ProxFarDist;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_DOCK), &op);
        break;
    }
    case DIRECTIVE_KIND_FOLLOW:
    {
        pub::AI::CDirectiveFollowOp op;
        op.TargetID = info.FollowTargetID;
        op.FollowDistance = info.FollowDistance;
        op.FollowOffsetX = info.FollowOffset.x;
        op.FollowOffsetY = info.FollowOffset.y;
        op.FollowOffsetZ = info.FollowOffset.z;
        op.EngageRange = info.FollowEngageRange;
        behavior->SetCurrentDirective(MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FOLLOW), &op);
        break;
    }
    case DIRECTIVE_KIND_GOTO:
    {
        pub::AI::CDirectiveGotoOp op;
        op.GotoKind = info.GotoMode;
        op.Destination = info.GotoDestination;
        op.TargetID = info.GotoTargetID;
        op.SplineP1 = info.SplineP1;
        op.SplineP2 = info.SplineP2;
        op.SplineP0 = info.SplineP0;
        op.SplineP3 = info.SplineP3;
        op.ArrivalRange = info.GotoRange;
        op.MaxSpeed = info.GotoSpeed;
        op.FlyThrough = info.GotoFlyThrough;
        op.Field59 = info.Field_0x8d;
        op.GotoCruise = info.GotoCruise;
        op.GotoNoCruise = info.GotoNoCruise;
        op.TetherObjectID = info.ProxTargetID;
        op.TetherNearRange = info.ProxNearDist;
        op.TetherFarRange = info.ProxFarDist;
        op.DisableAvoidance = info.GotoDisableAvoidance;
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
// Misc object updates
// ---------------------------------------------------------------------------------------------

// ch2 SCANNOTIFY: with a player ship, the scan notice.
// Retail: 0x0053db40
void IClientImpl::SendServerScanNotify(unsigned int /*clientID*/, unsigned int scannerID, unsigned int goodID)
{
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    NNMissionMessageShowScanNotice(scannerID, goodID);
}

// MISCOBJUPDATE 0x0009: a CShip's multiplayer group id (groupID; the server sends it from the
// star system's SendGroupChange).
// Retail: 0x0053e2b0
void IClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int /*clientID*/, unsigned int objectID,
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
    ship->GroupID = groupID;
}

// MISCOBJUPDATE 0x0002, the multiplayer mission-offer answer: it is stored, then the offer's
// script sequence hears it when there is one.
// Retail: 0x0053e370
void IClientImpl::SendServerMiscObjUpdateMission(unsigned int /*clientID*/, unsigned int missionID,
                                                 unsigned int missionSetBy)
{
    SetMissionOfferAnswer(missionID, missionSetBy);
    GFScriptSequence* const sequence = GetMissionOfferSequence();
    if (sequence != nullptr)
        sequence->OnMissionOfferAnswered();
}

// The message of the day goes to the chat. clientID is not read.
// Retail: 0x0053e3a0
void IClientImpl::SendServerMiscObjUpdateMotd(unsigned int /*clientID*/, const std::wstring& motd)
{
    ChatSetServerMotd(motd.c_str());
}

// MISCOBJUPDATE 0x0028: a CEqObj's vibe takes the affiliation; with no gameobj but the local
// character's id, the player's own vibe.
// Retail: 0x0053e2f0
void IClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int /*clientID*/, unsigned int objectID,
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
    int const playerVibe = GetPlayerRepVibe();
    Reputation::Vibe::SetAffiliation(playerVibe, affiliation, true);
}

// MISCOBJUPDATE 0x0044.
// Retail: 0x0053e200
void IClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank)
{
    ChatSetPlayerRank(playerID, (unsigned)rank);
    if (clientID == playerID)
    {
        int const playerVibe = GetPlayerRepVibe();
        Reputation::Vibe::SetRank(playerVibe, (unsigned)rank);
    }
    if (SinglePlayer())
    {
        StoryStarSetRankUp(rank);
    }
}

// MISCOBJUPDATE 0x0005.
// Retail: 0x0053e1e0
void IClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int /*clientID*/, unsigned int playerID,
                                                     unsigned int groupID)
{
    ChatSetPlayerGroupID(playerID, groupID);
}

// MISCOBJUPDATE 0x0084.
// Retail: 0x0053e250
void IClientImpl::SendServerMiscObjUpdateSystem(unsigned int /*clientID*/, unsigned int playerID,
                                                unsigned int systemID)
{
    ChatSetPlayerSystemID(playerID, systemID);
}

// Outside single player, the formation member queue is cleared and refilled. clientID is not
// read.
// Retail: 0x0053e270
void IClientImpl::SendServerMiscObjUpdateFormation(unsigned int /*clientID*/,
                                                   const std::vector<unsigned int>& memberIDs)
{
    if (SinglePlayer())
    {
        return;
    }
    ClearFormationMembers();
    for (unsigned int index = 0; index < memberIDs.size(); ++index)
    {
        AddFormationMember(memberIDs[index]);
    }
}

// ch2 FORMATION_UPDATE on the player's ship. The original stores whatever gameobj the leader
// id names; the player's behaviour manager then narrows the leader to CEqObj every frame and
// reads through the failed narrow of a loot, mine, missile or countermeasure. Here a leader
// that is no ship or solar counts as none.
// Retail: 0x0053e1a0
void IClientImpl::SendServerFormationUpdate(unsigned int /*clientID*/, unsigned int leaderID, const Vector& offset)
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

// SET_MUSIC: the last two arguments swap order.
// Retail: 0x0053e3c0
void IClientImpl::SendServerSetMusic(unsigned int /*clientID*/, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade)
{
    StarSysSetMusicOverride(spaceMusic, dangerMusic, battleMusic, overrideMusic, fade, flag);
}

// Retail: 0x0053e3f0
void IClientImpl::SendServerCancelMusic(unsigned int /*clientID*/)
{
    StarSysClearMusicOverride();
}

// ch2 PLAY_SOUND_EFFECT.
// Retail: 0x0053e400
void IClientImpl::SendServerPlaySoundEffect(unsigned int /*clientID*/, unsigned int soundID)
{
    IDString sound;
    sound.ID = soundID;
    PlayClientSoundArch(LookupClientSoundArch(&sound), nullptr, nullptr, 0);
}
