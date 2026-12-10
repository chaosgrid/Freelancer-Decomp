// The ship game object (CClientShipGameobj): jump, dock and tradelane states, thrust and damage
// effects, voice messages, appearance lights, and the effect creation helpers they share.
//
// The class is declared in Objects/ClientShipGameobj.h; the base classes are in
// GameObj.cpp and EquippedObj.cpp.
//
// Retail: freelancer.exe, Client\space\ship.cpp and Client\space\createeffect.h.

#include "ClientShipGameobj.h"
#include "Common/EShield.h"
#include "Common/Solar.h"
#include "ClientSolarGameobj.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Constants.h"
#include "Common/PhySys.h"
#include "Space/Effects/EffectTypes.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/Effects/GateTunnel.h"
#include "Common/Graphics/PartCache.h"
#include "Render/IFLAppearance.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/ActionLand.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RendComp/RendComp.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/VisEffectArch.h"
#include "CreateEffect.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The FDUMP file argument of RequestLand, RequestReturned and SetJumpState.
    char const g_ShipSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\ship.cpp";
} // namespace

// ===========================================================================
// CClientShipGameobj
// ===========================================================================

// Retail: 0x00543380
CClientShipGameobj::CClientShipGameobj()
    : CClientEquippedObj(ClientGameobjKind::SHIP)
{
    // Members in store order.
    m_BayCloseTimer = 0;
    m_BayCloseCount = 0;
    m_PendingRequestCB = nullptr;
    m_ThrusterSound = nullptr;
    m_AtmosphereBurnCompanion.EffectArchetype = nullptr;
    m_AtmosphereBurnCompanion.Sound = nullptr;
    m_AtmosphereBurnCompanion.Effect = nullptr;
    m_AtmosphereBurnCompanion.Light = nullptr;
    m_PilotMeshArch = nullptr;
    m_PilotMeshHolder.Construct();
    m_PilotTransform.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    m_PilotTransform.translation = {0.0f, 0.0f, 0.0f};
    m_FireFailedSoundArch = nullptr;
    m_FireFailedSound = nullptr;
    m_FireFailedCooldown = 0;
    m_HullBreachWarned = 0;
    m_JumpInReady = 0;
    TradeLaneRing = 0;
    TradeLaneShipCompanion.EffectArchetype = nullptr;
    TradeLaneShipCompanion.Sound = nullptr;
    TradeLaneShipCompanion.Effect = nullptr;
    TradeLaneShipCompanion.Light = nullptr;
    TradeLaneTunnelCompanion.EffectArchetype = nullptr;
    TradeLaneTunnelCompanion.Sound = nullptr;
    TradeLaneTunnelCompanion.Effect = nullptr;
    TradeLaneTunnelCompanion.Light = nullptr;
    m_TradeLaneFlags = 0;
    // As in the original, bits 0..1 are cleared and then 0 is stored; the original's store is
    // a dword that also covers the three padding bytes behind the flags.
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    m_JumpEffect = nullptr;
    m_ShipFlags = 0;
    m_JumpState = JUMP_STATE_NONE;
    // 3.0517578125e-05 is 1/32768.
    m_NebulaUpdateTimer = (float)((double)rand() * 3.0517578125e-05);
}

// Retail: 0x005444a0
CClientShipGameobj::~CClientShipGameobj()
{
    m_PilotMeshHolder.Release();
    if (m_PilotMeshArch != nullptr)
    {
        m_PilotMeshArch->Release();
        m_PilotMeshArch = nullptr;
    }
    // The pointer is left as it is.
    if (m_FireFailedSoundArch != nullptr)
    {
        m_FireFailedSoundArch->Release();
    }
    if (m_FireFailedSound != nullptr)
    {
        m_FireFailedSound->Stop();
        m_FireFailedSound->Release();
        m_FireFailedSound = nullptr;
    }
    if (m_ThrusterSound != nullptr)
    {
        m_ThrusterSound->Stop();
        m_ThrusterSound->Release();
        m_ThrusterSound = nullptr;
    }
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    // The ObjDB disconnect happens in single player only for a ship the local player owns (a
    // failed narrow compares the player's own id and so passes), in multiplayer always; the
    // INotify disconnect always. No null test on the narrowed CEqObj.
    if (m_Object != nullptr)
    {
        bool disconnectDB = true;
        if (SinglePlayer())
        {
            CObject* const owned = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
            unsigned const owner = (owned != nullptr)
                                       ? static_cast<CSimple const*>(owned)->GetOwnerPlayer()
                                       : GetPlayerConnectionID();
            disconnectDB = owner == GetPlayerConnectionID();
        }
        if (disconnectDB)
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
    // The tradelane companions: the tunnel companion first, then the ship companion.
    TradeLaneTunnelCompanion.Clear();
    TradeLaneShipCompanion.Clear();
    m_AtmosphereBurnCompanion.Clear();
}

// Types and helpers local to this file.
namespace
{
    char const g_CreateEffectSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\createeffect.h";

    // The createeffect.h companion {arch, sound, particle, light}: cleared on the normal and on
    // the exception path.
    struct ScopedEffectCompanion
    {
        explicit ScopedEffectCompanion(EffectArch* arch)
        {
            Slots.EffectArchetype = arch;
            Slots.Sound = nullptr;
            Slots.Effect = nullptr;
            Slots.Light = nullptr;
        }
        ~ScopedEffectCompanion()
        {
            Slots.Clear();
        }
        EffectCompanion Slots;

    private:
        ScopedEffectCompanion(ScopedEffectCompanion const&) = delete;
        ScopedEffectCompanion& operator=(ScopedEffectCompanion const&) = delete;
    };

    // The createeffect.h start: start whatever the companion holds with arch, drop what will not
    // start, and report whether anything is still alive.
    // Retail: 0x00544230
    bool CreateEffectStart(EffectCompanion* companion, EffectArch* arch)
    {
        CParticleEffect* const particle = static_cast<CParticleEffect*>(companion->Effect);
        if (particle != nullptr && particle->Start(arch) == 0)
        {
            particle->Release();
            companion->Effect = nullptr;
        }

        // No sound archetype or a refusal releases the source.
        ISoundSource* const sound = companion->Sound;
        if (sound != nullptr)
        {
            sound->SetLooping((unsigned char)(arch->Flags & 1));
            if (arch->SndEffect == nullptr || sound->Start(arch->SndEffect, 0) == 0)
            {
                sound->Release();
                companion->Sound = nullptr;
            }
        }

        // Failure warns and releases; otherwise a named animation is attached -- the lookup
        // result is not null-tested.
        CGameLight* const light = companion->Light;
        if (light != nullptr)
        {
            light->SetType(LIGHT_POINT, true);
            light->SetColorBytesAlt(arch->GetLgtColor());
            light->SetRadius(arch->LgtRadius);
            if (!light->Enable())
            {
                IDString name;
                name.ID = arch->NicknameID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt open light",
                      g_CreateEffectSourceFile, 0xce, name.GetString());
                light->Release();
                companion->Light = nullptr;
            }
            else if (arch->LgtEffectLen != 0)
            {
                light->AttachAnim(GameLightFindAnimByName(arch->LgtEffect),
                                  arch->LgtRangeScale, arch->LgtTimeScale, 0.0f);
            }
        }

        // Alive: a particle without the deactivated bit, an active sound, or a light with no
        // animation keys.
        CParticleEffect* const liveParticle = static_cast<CParticleEffect*>(companion->Effect);
        if (liveParticle != nullptr && (liveParticle->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const liveSound = companion->Sound;
        if (liveSound != nullptr && liveSound->IsActive() != 0)
            return true;
        CGameLight* const liveLight = companion->Light;
        if (liveLight != nullptr && liveLight->GetAnim().Keys == nullptr)
            return true;
        return false;
    }

    // Notify's BAY_STATE_CHANGED: the bay doors' sound at the hull's hpBaySurface hardpoint --
    // bay_doors_open_snd when the event's byte is set, else bay_doors_close_snd. It is the
    // createeffect.h sequence on a stack EffectArch that carries only the sound.
    void ShipBayDoorSound(CClientShipGameobj* go, bool open)
    {
        // The CShip narrowing (class & 0x503) is not null-tested before its archetype is read.
        CObject* const obj = go->GetObject();
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        Archetype::CShipArchetype const* const shipArch =
            static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());

        // The hardpoint in the object's own frame; an empty name or a miss leaves position
        // zero and orientation identity (the CRC word is not written).
        HardpointInfo hp;
        long hpHandle = 0;
        char const* const hpName = shipArch->HPBaySurface.Value;
        if (hpName[0] == '\0' || !FindHardpointPS(go->GetIndex(), hpName, hpHandle, hp))
        {
            hp.Position = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(hp.Orient);
        }

        // The sound id is the ship companion's bay door open or close sound.
        ScopedEffectArch scoped;
        EffectArch& arch = scoped.Arch;
        IDString const* const soundID = Archetype::CliShipBayDoorSound(shipArch->Companion, open);
        arch.SndEffect = LookupClientSoundArch(soundID);

        Transform pose;
        pose.rotation.e[0][0] = hp.Orient.e[0][0];
        pose.rotation.e[0][1] = hp.Orient.e[0][1];
        pose.rotation.e[0][2] = hp.Orient.e[0][2];
        pose.rotation.e[1][0] = hp.Orient.e[1][0];
        pose.rotation.e[1][1] = hp.Orient.e[1][1];
        pose.rotation.e[1][2] = hp.Orient.e[1][2];
        pose.rotation.e[2][0] = hp.Orient.e[2][0];
        pose.rotation.e[2][1] = hp.Orient.e[2][1];
        pose.rotation.e[2][2] = hp.Orient.e[2][2];
        pose.translation = hp.Position;
        long const engineIndex = go->GetIndex();

        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
} // namespace

// The createeffect.h sequence the notify handlers share (the ship's Notify once, the solar's
// three times). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion
// is copied into go's effect list -- its arch entry keeps the address of the caller's stack
// archetype, as in the original. The local companion is cleared either way.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose)
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;

    ScopedEffectCompanion scoped(arch);
    EffectCompanion* const companion = &scoped.Slots;
    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && arch->VisEffect != nullptr &&
        arch->VisEffect->Nickname[0] != '\0')
        companion->Effect = ParticleEffectCreate();
    if (arch->SndEffect != nullptr)
        companion->Sound = CreateClientSoundSource3D();
    if (arch->LgtRadius > 0.0f)
        companion->Light = GameLightConstruct(static_cast<CGameLight*>(GameLightHeapAlloc(sizeof(CGameLight))));

    if (companion->Effect != nullptr)
        companion->Effect->Attach(go, engineIndex,
                                  pose);
    if (companion->Sound != nullptr)
        companion->Sound->SetPose(engineIndex, pose);
    if (companion->Light != nullptr)
        companion->Light->AttachLocalXform(engineIndex,
                                           pose);

    if (CreateEffectStart(companion, arch))
        go->InsertEffect(companion);
}

// Retail: 0x00543f50
void CClientShipGameobj::PlayCargoJettisonSound()
{
    // The bay-door sequence of Notify's BAY_STATE_CHANGED with g_SndCargoJettisoned (Common's)
    // as the sound.
    if (g_SndCargoJettisoned.IsEmpty())
        return;

    // The narrowed CShip is not null-tested.
    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const shipArch = static_cast<Archetype::CShipArchetype const*>(ship->GetArchetype());
    HardpointInfo hp;
    long hpHandle = 0;
    char const* const hpName = shipArch->HPBaySurface.Value;
    if (hpName[0] == '\0' || !FindHardpointPS(GetIndex(), hpName, hpHandle, hp))
    {
        hp.Position = {0.0f, 0.0f, 0.0f};
        hp.Orient = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    }

    ScopedEffectArch scoped;
    EffectArch& arch = scoped.Arch;
    arch.SndEffect = LookupClientSoundArch(&g_SndCargoJettisoned);

    Transform pose;
    pose.rotation.e[0][0] = hp.Orient.e[0][0];
    pose.rotation.e[0][1] = hp.Orient.e[0][1];
    pose.rotation.e[0][2] = hp.Orient.e[0][2];
    pose.rotation.e[1][0] = hp.Orient.e[1][0];
    pose.rotation.e[1][1] = hp.Orient.e[1][1];
    pose.rotation.e[1][2] = hp.Orient.e[1][2];
    pose.rotation.e[2][0] = hp.Orient.e[2][0];
    pose.rotation.e[2][1] = hp.Orient.e[2][1];
    pose.rotation.e[2][2] = hp.Orient.e[2][2];
    pose.translation = hp.Position;
    long const engineIndex = GetIndex();

    CreateEffectOnGameobj(this, &arch, engineIndex, &pose);
}

// The three NN voice lines the ship notify queues (static-init CreateID entries).
unsigned g_ShipVoiceCargoExpiredID = CreateID("cargo_expired");
unsigned g_ShipVoiceWeaponExpiredID = CreateID("weapon_expired");
unsigned g_ShipVoiceEngineCriticalID = CreateID("engine_critical");
// Queued by ApplyDamageList below 20% hull.
unsigned g_ShipVoiceHullBreachID = CreateID("hull_breach_imminent");
// The voice lines of RequestReturned and PlayShipVoice (static-init CreateID entries).
unsigned g_ShipVoiceTradeLaneDisruptedID = CreateID("nnvoice_trade_lane_disrupted");
unsigned g_ShipVoiceDockGrantedID = CreateID("dock_granted");
unsigned g_ShipVoiceDockDeniedHostileID = CreateID("dock_denied_hostile");
unsigned g_ShipVoiceDockDeniedLockedID = CreateID("dock_denied_locked");
unsigned g_ShipVoiceCannotDockID = CreateID("cannot_dock");
unsigned g_ShipVoiceWaitingToDockID = CreateID("waiting_to_dock");
unsigned g_ShipVoiceDockTooFarID = CreateID("nnv_dock_too_far");
unsigned g_ShipVoiceFormationLostID = CreateID("nnv_formation_lost");

// Constants local to this file.
namespace
{
    // The collision group types of the engine nozzles.
    unsigned const ENGINE_GROUP_TYPE_MASK =
        Archetype::CollisionGroup::GROUP_TYPE_ENGINE | Archetype::CollisionGroup::GROUP_TYPE_PORT_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_TOP_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE;
} // namespace

// Retail: 0x00545670
void CClientShipGameobj::Notify(Event code, void* param)
{
    // Then always CClientEquippedObj's Notify.
    switch ((int)code)
    {
    case INotify::BAY_STATE_CHANGED:
        ShipBayDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
        break;
    case INotify::EQUIP_EXPIRED:
        // The player's ship only.
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceWeaponExpiredID, 0);
        break;
    case INotify::CARGO_EXPIRED:
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceCargoExpiredID, 0);
        break;
    case INotify::ARCH_GROUP_DAMAGED:
    {
        // The player's ship, an ArchGroup whose collision group type has an engine bit and
        // whose relative health is below 0.05, compared in double (equal and NaN stop).
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            break;
        ArchGroup* const group = static_cast<ArchGroup*>(param);
        if (group == nullptr)
            break;
        if ((group->GetCollisionGroupType() & ENGINE_GROUP_TYPE_MASK) == 0)
            break;
        if (!((double)group->GetRelativeHealth() < 0.05))
            break;
        NNVoiceEnqueue(g_ShipVoiceEngineCriticalID, 0);
        break;
    }
    default:
        break;
    }
    CClientEquippedObj::Notify(code, param);
}

// Retail: 0x00546550
void CClientShipGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOpenConnect(this, CObject::CLASS_SHIP, arch);
}

// Retail: 0x005465d0
bool CClientShipGameobj::Find(unsigned const& id)
{
    return FindAndConnect(this, CObject::CLASS_SHIP, id);
}

// Retail: 0x005447b0
void CClientShipGameobj::PostCreateInit()
{
    CClientEquippedObj::PostCreateInit();
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    SetJumpState(JUMP_STATE_NONE);

    // The ship companion's pilot_mesh. No null test on the narrowed CShip.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    AttachPilotMesh(&static_cast<Archetype::CCliShipArchetype const*>(ship->GetArchetype()->Companion)->PilotMesh);

    if (ship->GetOwnerPlayer() == GetPlayerConnectionID())
    {
        int const graphID = pub::StateGraph::GetStateGraph("Player", pub::StateGraph::LEADER);
        ship->CreateBehaviorInterface(static_cast<IObjRW*>(this), graphID);
    }

    if (!ship->IsLaunching() && !ship->IsJumping())
        ship->EnableCollisionsR(true);
}

// Retail: 0x00544380
void CClientShipGameobj::AttachPilotMesh(IDString const* pilotMesh)
{
    if (pilotMesh->IsEmpty())
        return;

    long handle = 0;
    HardpointInfo pilotInfo;
    if (!FindHardpointPS(GetIndex(), "HpPilot", handle, pilotInfo))
        return;

    m_PilotMeshArch = Archetype::GetSimple(pilotMesh->ID);
    if (m_PilotMeshArch == nullptr)
        return;
    m_PilotMeshArch->Load();
    m_PilotMeshArch->Companion->Load(0);
    long const instance = m_PilotMeshArch->CreateInstance(nullptr);
    if (instance == -1)
        return;
    m_PilotMeshHolder.EngineInstance = instance;

    // The result is not tested. The original reads its HardpointInfo whether or not the lookup
    // filled it; here it starts zeroed, so a miss reads zeros.
    HardpointInfo connectInfo = {};
    FindHardpointPS(instance, "HpConnect", handle, connectInfo);

    m_PilotTransform.rotation = pilotInfo.Orient;
    m_PilotTransform.translation.x = pilotInfo.Position.x - connectInfo.Position.x;
    m_PilotTransform.translation.y = pilotInfo.Position.y - connectInfo.Position.y;
    m_PilotTransform.translation.z = pilotInfo.Position.z - connectInfo.Position.z;
}

// Retail: 0x005449f0
IObjRW* CClientShipGameobj::PickNextTarget(int connectionID)
{
    // connectionID is passed by the caller and never read.
    (void)connectionID;
    // Two bests: all candidates and the watch-listed ones.
    IObjRW* nearest = nullptr;
    IObjRW* nearestListed = nullptr;
    float nearestDist = 1.0e9f;
    float nearestListedDist = 1.0e9f;

    // No null test on the narrowed CShip.
    CObject* obj = const_cast<CObject*>(Cobject());
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
        obj = nullptr;
    CShip* const ship = static_cast<CShip*>(obj);

    CEScanner* const scanner = static_cast<CEScanner*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nearest;

    for (int i = 0; i < scanner->Scans.GetCount(); ++i)
    {
        // The watched CWatchable, back to its IObjRW.
        IObjRW* const other =
            static_cast<IObjRW*>(const_cast<CWatchable*>(scanner->Scans.GetEntries()[i].Target()));
        if (other == nullptr)
            continue;
        bool listed = false;
        if (!ship->IsEnemy(other))
            continue;
        if (other->IsDying())
            continue;
        // A CSimple counts only with a type bit of OBJ_SHIP_MASK or when its game object is
        // watch-listed.
        CObject const* const otherObj = other->Cobject();
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
        {
            CClientGameobj* const otherGo = ClientObjDB_FindObject(other->GetID(), 0);
            if (otherGo != nullptr)
                listed = otherGo->GetWatchListed() != 0;
            if ((static_cast<CSimple const*>(otherObj)->GetType() & OBJ_SHIP_MASK) == 0 && !listed)
                continue;
        }
        Vector const& mine = GetPosition();
        Vector const& theirs = other->GetPosition();
        // x87 keeps the distance unrounded until it is stored as the new best.
        double const dx = (double)theirs.x - mine.x;
        double const dy = (double)theirs.y - mine.y;
        double const dz = (double)theirs.z - mine.z;
        double const dist = std::sqrt(dx * dx + dz * dz + dy * dy);
        if (dist < nearestDist)
        {
            nearestDist = (float)dist;
            nearest = other;
        }
        if (listed && dist < nearestListedDist)
        {
            nearestListedDist = (float)dist;
            nearestListed = other;
        }
    }

    if (nearestListed != nullptr)
        return nearestListed;
    return nearest;
}

// Retail: 0x00544b90
void CClientShipGameobj::SetTargetWithGuns(IObjRW* target, unsigned short subTarget)
{
    static_cast<IObjAffect*>(this)->SetTarget(target, subTarget,
                                               (int)GetPlayerConnectionID());

    // The CShip is narrowed again on each pass and used with no null test.
    EquipTraverser walk(EQUIP_TYPE_GUN);
    for (;;)
    {
        CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        CEquip* const gun = ship->GetEquipManager().Traverse(walk);
        if (gun == nullptr)
            break;
        unsigned short const gunID = gun->GetID();
        SetGunTarget(&gunID, target, subTarget,
                     (int)GetPlayerConnectionID());
    }
}

// Retail: 0x00544c30
bool CClientShipGameobj::RequestTractor(IObjRW* target)
{
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    CEquip* const tractor = ship->GetEquipManager().FindFirst(EQUIP_TYPE_TRACTOR);
    if (tractor == nullptr)
        return false;

    unsigned short const tractorID = tractor->GetID();
    IObjAffect* const affect = static_cast<IObjAffect*>(this);
    // Only a CLoot target is tractored; any other target nothing.
    if (target != nullptr && !tractor->IsDestroyed())
    {
        CObject const* const targetObj = target->Cobject();
        if (targetObj != nullptr &&
            IsObjectClass(targetObj, CObject::CLASS_LOOT))
        {
            affect->TractorSingle(&tractorID, target, (int)GetPlayerConnectionID());
        }
        return true;
    }
    affect->ToggleItem(&tractorID, false, (int)GetPlayerConnectionID());
    return true;
}

// Read only by the ship update: the "fade the tunnel out" latch (initially set) and the two
// fade times.
unsigned char g_JumpTunnelFadeOutPending = 1;
float g_JumpTunnelFadeOutTime = 1.5f;
float g_JumpTunnelFadeInTime = 1.5f;

// The three NN voice lines of the atmosphere / corona warning (static-init CreateID entries).
unsigned g_ShipVoiceDangerID = CreateID("danger");
unsigned g_ShipVoiceEnteringSunCoronaID = CreateID("entering_sun_corona");
unsigned g_ShipVoiceEnteringAtmosphereID = CreateID("entering_atmosphere");

// Retail: 0x00545050
void CClientShipGameobj::Update(float dt)
{
    if (IsDead())
        return;

    // Kept for the whole function with no null test anywhere below.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    // The player's ship follows the GAME_OPT_DISABLE_COLLIDE option, latched on first use.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        static int sDisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
        if (sDisableCollide != GetGameOption(GAME_OPT_DISABLE_COLLIDE))
        {
            sDisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
            ship->EnableCollisionsR(sDisableCollide == 0);
        }

        // Not in the original; for `option = DISABLE_COLLIDE` of freelancer.ini [Developer]: the latch
        // above acts only on a change after the first update, so a value set at start-up never
        // reaches it. While the option is non-zero, collisions of the player's current ship
        // are switched off whenever they are on. The shield is tested as well:
        // CEShield::ActivateInternal switches the collisions of the shield's attachment alone
        // back on when the shield comes online again.
        if (GetGameOption(GAME_OPT_DISABLE_COLLIDE) != 0)
        {
            CEShield const* const shield =
                CEShield::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
            CObject const* const shieldObject =
                (shield != nullptr && shield->GetAttachment() != nullptr)
                    ? shield->GetAttachment()->GetPhysicsOwner()
                    : nullptr;
            if (PhySys::GetCollisionState(ship) ||
                (shieldObject != nullptr && PhySys::GetCollisionState(shieldObject)))
                ship->EnableCollisionsR(false);
        }
    }

    // The local player's objects run the full CObject::update; others, in multiplayer only,
    // the dumb one; in single player a foreign object is not updated here at all.
    CObject* const ownerObject = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    unsigned const owner = (ownerObject != nullptr)
                               ? static_cast<CSimple const*>(ownerObject)->GetOwnerPlayer()
                               : GetPlayerConnectionID();
    if (owner == GetPlayerConnectionID())
        ship->Update(dt, CObject::UPDATE_DEFAULT);
    else if (!SinglePlayer())
        ship->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    // The bay-close countdown: a NaN goes on; the unrounded difference is compared; the CShip
    // is narrowed again for each close.
    if (m_BayCloseTimer != 0.0f)
    {
        double const remaining = static_cast<double>(m_BayCloseTimer) - static_cast<double>(dt);
        m_BayCloseTimer = static_cast<float>(remaining);
        if (remaining <= 0.0)
        {
            while (m_BayCloseCount > 0)
            {
                ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->CloseBay();
                m_BayCloseCount = m_BayCloseCount - 1;
            }
            m_BayCloseTimer = 0.0f;
        }
    }

    // The jump.
    if (m_JumpState != JUMP_STATE_NONE && m_JumpEffect != nullptr)
    {
        JumpShipEffect* const jumpFX = m_JumpEffect;
        // The step is clamped to 0.1f; a NaN dt is kept.
        float jumpDt = dt;
        if (dt > 0.1f)
            jumpDt = 0.1f;
        jumpFX->Clock += jumpDt;

        // In the tunnel, once, when no more than 1.5 s of JumpOutTunnelTime remain (greater
        // and NaN skip), the screen fades out to white.
        if (g_JumpTunnelFadeOutPending != 0 && m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL &&
            static_cast<double>(jumpFX->JumpOutTunnelTime) -
                    static_cast<double>(jumpFX->Clock) <=
                static_cast<double>(g_JumpTunnelFadeOutTime))
        {
            g_JumpTunnelFadeOutPending = 0;
            float const white[3] = {1.0f, 1.0f, 1.0f};
            FadeOutColoured(white, g_JumpTunnelFadeOutTime);
        }

        // Each state moves on once its time is below the clock (ordered "less" only).
        switch (m_JumpState)
        {
        case JUMP_STATE_JUMP_OUT:
            if (jumpFX->JumpOutTime < jumpFX->Clock)
                SetJumpState(JUMP_STATE_JUMP_OUT_TUNNEL);
            break;
        case JUMP_STATE_JUMP_OUT_TUNNEL:
            // The screen fades back in from white (starting opaque).
            if (jumpFX->JumpOutTunnelTime < jumpFX->Clock)
            {
                g_JumpTunnelFadeOutPending = 1;
                SetJumpState(JUMP_STATE_JUMP_IN_TUNNEL);
                float const white[3] = {1.0f, 1.0f, 1.0f};
                FadeInColoured(white, g_JumpTunnelFadeInTime, true);
            }
            break;
        case JUMP_STATE_JUMP_IN_TUNNEL:
            // Only once the jump in was ordered.
            if (jumpFX->JumpInTunnelTime < jumpFX->Clock && m_JumpInReady != 0)
                SetJumpState(JUMP_STATE_JUMP_IN);
            break;
        case JUMP_STATE_JUMP_IN:
            if (jumpFX->JumpInTime < jumpFX->Clock)
                SetJumpState(JUMP_STATE_ARRIVED);
            break;
        case JUMP_STATE_ARRIVED:
            if (jumpFX->Clock > 1.0f)
                SetJumpState(JUMP_STATE_NONE);
            break;
        default:
            break;
        }

        // The effect, when it survived the switch (JUMP_STATE_NONE frees it), gets the same
        // clamped step.
        if (m_JumpEffect != nullptr)
            m_JumpEffect->Update(jumpDt);
    }

    // The object is not narrowed here.
    bool const collides = PhySys::GetCollisionState(m_Object);
    // The CSolar the ship is inside (CShip::Update keeps it); its type bits OBJ_PLANET and
    // OBJ_SUN pick the warning below.
    CSolar* const atmosphere = ship->GetAtmosphereSolar();

    if (CreateEffectCompanionAlive(&m_AtmosphereBurnCompanion) != 0)
    {
        // It leaves the effect list once the ship stops colliding, leaves the atmosphere or is
        // landing (SHIP_FLAG_LANDING).
        if (!collides || atmosphere == nullptr || (m_ShipFlags & SHIP_FLAG_LANDING) != 0)
            m_EffectList.Remove(&m_AtmosphereBurnCompanion);
    }
    else if (collides && atmosphere != nullptr && (m_ShipFlags & SHIP_FLAG_LANDING) == 0)
    {
        IDString burnEffect;
        burnEffect.ID = CreateID("atmosphere_burn");
        Transform local;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                local.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        local.translation = {0.0f, 0.0f, 0.0f};
        int const index = (int)GetIndex();
        if (!burnEffect.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&burnEffect.ID), this, index, &local,
                                   &m_AtmosphereBurnCompanion);

        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            unsigned const typeBits = atmosphere->GetType();
            if ((typeBits & OBJ_SUN) != 0)
            {
                NNVoiceEnqueue(g_ShipVoiceDangerID, 0);
                NNVoiceEnqueue(g_ShipVoiceEnteringSunCoronaID, 0);
            }
            else if ((typeBits & OBJ_PLANET) != 0)
            {
                NNVoiceEnqueue(g_ShipVoiceDangerID, 0);
                NNVoiceEnqueue(g_ShipVoiceEnteringAtmosphereID, 0);
            }
        }
    }

    // The thruster sound (CliThrusterSound, ClientSoundArch.cpp) is
    // created the first time the CShip carries a thruster; a failed allocation stores null.
    if (m_ThrusterSound == nullptr && ship->GetEquipManager().FindFirst(EQUIP_TYPE_THRUSTER) != nullptr)
        m_ThrusterSound = CreateClientThrusterSound(this);
    if (m_ThrusterSound != nullptr)
        TickClientThrusterSound(m_ThrusterSound, dt);

    if (m_FireFailedCooldown > 0.0f)
        m_FireFailedCooldown = m_FireFailedCooldown - dt;
}

// Retail: 0x00546480
void CClientShipGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    // Only the player's ship in the tunnel (JUMP_STATE_JUMP_OUT_TUNNEL /
    // JUMP_STATE_JUMP_IN_TUNNEL) lights itself.
    if ((m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL) &&
        this == GetPlayerObjRW())
    {
        CEngineLight::ClearRegisteredList();
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        // The jump_ambient bytes into D3DRS_AMBIENT.
        if (effect->Ambient != nullptr)
            EngineLightSetAmbientRGBBytes(effect->Ambient);
        if (effect->Tunnel == nullptr)
            return;
        Vector pos = GetPosition();
        CGameLight* const light = effect->Tunnel->GetLight();
        if (light == nullptr)
            return;
        light->SetPosition(&pos);
        CEngineLight* const lights[1] = {light};
        EngineLightApplyList(lights, 1, camera, &pos.x);
        return;
    }
    CClientGameobj::UpdateDrawLighting(camera);
}

// Helpers local to this file.
namespace
{
    // QueryInterface on DALib::g_Engine for IFLAppearance, then GetInstanceValue.
    // Retail: 0x005462d0
    bool GetAppearanceInstanceValue(int id, void** out)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
        {
            if (ifl != nullptr)
                ifl->Release();
            return false;
        }
        bool const ok = ifl->GetInstanceValue(id, out) >= 0;
        if (ifl != nullptr)
            ifl->Release();
        return ok;
    }

    // The same QueryInterface around SetDirectionalLight.
    // Retail: 0x00546380
    void SetAppearanceDirectionalLight(float const* first, float const* second)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLight(first, second);
        if (ifl != nullptr)
            ifl->Release();
    }

    // The same around SetDirectionalLightEnabled.
    // Retail: 0x00546400
    void SetAppearanceDirectionalLightEnabled(unsigned char flag)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLightEnabled(flag);
        if (ifl != nullptr)
            ifl->Release();
    }
} // namespace

// Retail: 0x00546050
unsigned* CClientShipGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // The ship draw. From the cockpit camera the player's own ship is not drawn.
    if (IsFirstPersonCameraCurrent() && GetPlayerObjRW() == this)
    {
        *outLOD = 0xffff0000;
        return outLOD;
    }

    // The pilot mesh. The signed high word is tested against 2 and then 1, as in the original.
    unsigned short const lodLow = (unsigned short)(cachedLOD & 0xffff);
    short const lodHigh = (short)(cachedLOD >> 16);
    if (GetGameOption(GAME_OPT_SHIPS) > 0 && lodLow >= 3 && lodHigh < 2 && lodHigh < 1 &&
        m_PilotMeshHolder.HasInstance())
    {
        // A cloaking ship passes its appearance value on to the pilot. No null test on the
        // narrowed object.
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (eqObj->GetCloakPercentage() > 0.0f)
        {
            GetAppearanceOverrideMaterial(3, &extra);
            // The original leaves this local unwritten when the query fails; here it starts
            // zeroed.
            void* value = nullptr;
            GetAppearanceInstanceValue((int)GetIndex(), &value);
            SetAppearanceInstanceValue(m_PilotMeshHolder.EngineInstance, value);
        }

        UpdateDrawLighting(camera);
        // ship.cpp's own 3D math engine.
        Transform const& shipXform = GetTransform();
        Transform pilotXform;
        GetShipMathEngine()->MulTransform(pilotXform, shipXform,
                                          m_PilotTransform);
        Transform copy;
        CopyTransform12(&copy, &pilotXform);
        m_PilotMeshHolder.SetMatrix(&copy);
        DALib::g_Renderer->RenderInstance(camera, m_PilotMeshHolder.EngineInstance, 1.0f, DRAW_PICK_SWITCH, nullptr, extra);
    }

    SetAppearanceDirectionalLightEnabled(0);

    // With a star (the star sphere list's first node), the unit direction from the star to this ship
    // is the appearance's directional light; the reciprocal length is stored as a float.
    StarSphereList* const stars = GetStarSphereList();
    if (stars != nullptr && stars->Count != 0 && stars->Sentinel->Next->Sphere != nullptr)
    {
        Vector starPos;
        stars->Sentinel->Next->Sphere->GetOwnerPosition(&starPos);
        Vector const& pos = GetPosition();
        double const dz = (double)pos.z - starPos.z;
        double const dy = (double)pos.y - starPos.y;
        double const dx = (double)pos.x - starPos.x;
        float const white[3] = {1.0f, 1.0f, 1.0f};
        float const inv = (float)(1.0 / std::sqrt(dx * dx + dy * dy + dz * dz));
        float const dir[3] = {(float)(dx * inv), (float)(dy * inv),
                              (float)(dz * inv)};
        SetAppearanceDirectionalLight(dir, white);
    }

    unsigned lod = 0;
    unsigned* const result =
        CClientEquippedObj::SubmitDraw(&lod, camera, cachedLOD, xform, extra);
    *outLOD = *result;
    return outLOD;
}

// Retail: 0x00545f50
void CClientShipGameobj::ApplyDamageList(DamageList const& damage)
{
    // CRUISE_DISRUPTER damage on the player's ship drops cruise. No null test on the narrowed
    // object.
    if (damage.Cause == DamageCause::CRUISE_DISRUPTER && this == GetPlayerObjRW())
    {
        static_cast<IObjAffect*>(this)->ToggleCruise(false, true,
                                                (int)GetPlayerConnectionID());
        IBehaviorManager* const behavior =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetBehaviorInterface();
        if (behavior != nullptr)
            behavior->UpdateCurrentBehaviorCruise(false);
    }

    CClientEquippedObj::ApplyDamageList(damage);

    // The player's ship below 0.2f health queues "hull_breach_imminent" once,
    // unless the list is a destroyed one; at or above it the latch clears.
    if (this == GetPlayerObjRW())
    {
        CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SHIP);
        if (!(simple->GetRelativeHealth() < 0.2f))
        {
            m_HullBreachWarned = 0;
            StarSysNoteDamage(this, &damage);
            return;
        }
        if (m_HullBreachWarned == 0 && !damage.Destroyed)
        {
            m_HullBreachWarned = 1;
            NNVoiceEnqueue(g_ShipVoiceHullBreachID, 0);
        }
    }

    StarSysNoteDamage(this, &damage);
}

// Retail: 0x00545e90
void CClientShipGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                 void const* d)
{
    CClientEquippedObj::OnSurfaceCollisionHit(contact, b, other, d);
    // The player's damage-indicator arrow towards the contact point.
    if (this != GetPlayerObjRW())
        return;
    CHUD_DamageIndicator* const indicator = GetHUDDamageIndicator();
    if (indicator == nullptr)
        return;
    indicator->FlashFromPosition(&contact->Point);
}

// Retail: 0x00545ed0
void CClientShipGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    CClientEquippedObj::OnMunitionHit(a, b, munition);

    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(b);
    if (SubObjectID::IsShieldEquipID(subObj))
        m_ShipFlags |= SHIP_FLAG_SHIELD_HIT;
    else
        m_ShipFlags |= SHIP_FLAG_HULL_HIT;

    if (this != GetPlayerObjRW())
        return;
    if (GetHUDDamageIndicator() == nullptr)
        return;
    Vector const velocity = munition->GetVelocity();
    GetHUDDamageIndicator()->FlashAlongRay(&a->Point, &velocity);
}

// Retail: 0x00545d80
void CClientShipGameobj::Explode(Vector const* pos)
{
    // The atmosphere burn companion is stopped and released first.
    CliEffectCompanionArmStop(&m_AtmosphereBurnCompanion);
    m_AtmosphereBurnCompanion.Clear();
    CClientEquippedObj::Explode(pos);
}

// Retail: 0x005455b0
void CClientShipGameobj::UpdateNebula(float dt)
{
    // The lazy nebula lookup.
    m_NebulaUpdateTimer += dt;

    // In the tunnel: no nebula, no factor.
    if (m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL)
    {
        m_CurrentNebula = nullptr;
        m_NebulaFogFactor = 0.0f;
        return;
    }

    // The refresh period: 1.0 for other ships; for the player's ship 0.1 while the fog factor
    // is strictly between 0.0 and 1.0, else 0.5.
    float period = 1.0f;
    if (this == GetPlayerObjRW())
    {
        float const factor = m_NebulaFogFactor;
        if (factor > 0.0f && factor < 1.0f)
            period = 0.1f;
        else
            period = 0.5f;
    }

    if (!(m_NebulaUpdateTimer > period))
        return;

    // StarSysFindNebula with the previous nebula as the hint.
    CNebulaEffect* const hint = m_CurrentNebula;
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, hint);
    m_CurrentNebula = nebula;

    // The clock is reloaded, reduced on the FPU and stored once.
    double clock = m_NebulaUpdateTimer;
    if (!(clock > period))
        return;
    do
    {
        clock -= period;
    } while (clock > period);
    m_NebulaUpdateTimer = (float)clock;
}

// Retail: 0x00545a90
bool CClientShipGameobj::LightFuse(unsigned sourceID, IDString const* fuseID,
                                 unsigned short subObjID, float atT, float lifetime)
{
    bool const lit = CClientEquippedObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID->ID != g_DeathCommFuse.ID)
        return lit;

    // No null test on the narrowed ship.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    // The formation followers: a follower that is the player's ship hears EVENT_OBJECT_DYING
    // with this ship's id. Its narrowed object is used without a null test.
    for (std::vector<ObjRWWatcher>::const_iterator it = ship->GetFormationFollowerSlots().begin();
         it != ship->GetFormationFollowerSlots().end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr || !IsPlayerShipID(follower->GetID()))
            continue;
        CObject* const followerObj = const_cast<CObject*>(follower->Cobject());
        CEqObj* const followerShip = ObjectCast<CEqObj>(followerObj, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = followerShip->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        unsigned selfID = GetID();
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.Data = &selfID;
        behavior->OnEvent(&event);
    }

    // The same over the follow followers.
    for (std::vector<ObjRWWatcher>::const_iterator it = ship->GetFollowFollowerSlots().begin();
         it != ship->GetFollowFollowerSlots().end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr || !IsPlayerShipID(follower->GetID()))
            continue;
        CObject* const followerObj = const_cast<CObject*>(follower->Cobject());
        CEqObj* const followerShip = ObjectCast<CEqObj>(followerObj, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = followerShip->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        unsigned selfID = GetID();
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.Data = &selfID;
        behavior->OnEvent(&event);
    }

    // The player drops this ship as its target.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player == nullptr)
        return lit;
    CObject* const playerObj = player->GetObject();
    if (playerObj == nullptr ||
        !IsObjectClass(playerObj, CObject::CLASS_SHIP))
        return lit;
    IObjRW* const target = static_cast<CShip*>(playerObj)->GetTarget();
    if (target == nullptr)
        return lit;
    if (target->GetID() != GetID())
        return lit;
    static_cast<IObjAffect*>(player)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
    return lit;
}

unsigned char CClientShipGameobj::HandleEquipMsg(SpaceCommand const* command)
{
    // The body is CClientEquippedObj::ShipHandleEquipUpdate (below).
    return ShipHandleEquipUpdate(command);
}

// Retail: 0x00544e70
void CClientEquippedObj::ShipPreprocessEquipUpdate(SpaceCommand* command)
{
    // USER_NEXT_ITEM / USER_PREV_ITEM -> USER_ACTIVATE_ITEM with the next launcher. `this` and
    // the object are tested; the command is not. The original has one more test of the command
    // that can never be true; it is left out.
    if (this == nullptr)
        return;

    CEqObj* ship = nullptr;
    if (m_Object != nullptr &&
        (IsObjectClass(m_Object, CObject::CLASS_SHIP)))
        ship = static_cast<CEqObj*>(m_Object);
    if (ship == nullptr)
        return;

    // The launcher family (gun, mine and countermeasure droppers, shields, thrusters, ...).
    constexpr int LAUNCHER_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD |
                                  EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;

    if (command->ID == USER_NEXT_ITEM)
    {
        command->ID = USER_ACTIVATE_ITEM;
        EquipTraverser trav(LAUNCHER_MASK);
        EquipManager* mgr = &ship->GetEquipManager();
        CEquip* first = mgr->Traverse(trav);
        while (first != nullptr)
        {
            CELauncher* asLaunch = CELauncher::Cast(first);
            if (asLaunch != nullptr && first->IsActive())
                break;
            first = mgr->Traverse(trav);
        }
        CEquip* next = mgr->Traverse(trav);
        if (next == nullptr)
            next = mgr->Traverse(trav);
        unsigned short hp = SUBOBJ_ID_NONE;
        if (next != nullptr && next != first)
            hp = next->GetID();
        // The id zero-extended into the EquipID dword.
        command->ActivateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
        command->EquipID = hp;
        command->EquipIDHigh = 0;
        return;
    }

    if (command->ID != USER_PREV_ITEM)
        return;

    command->ID = USER_ACTIVATE_ITEM;
    EquipTraverser trav(LAUNCHER_MASK);
    EquipManager* mgr = &ship->GetEquipManager();
    CEquip* first = mgr->ReverseTraverse(trav);
    while (first != nullptr)
    {
        CELauncher* asLaunch = CELauncher::Cast(first);
        if (asLaunch != nullptr && first->IsActive())
            break;
        first = mgr->ReverseTraverse(trav);
    }
    CEquip* next = mgr->ReverseTraverse(trav);
    if (next == nullptr)
        next = mgr->ReverseTraverse(trav);
    unsigned short hp = SUBOBJ_ID_NONE;
    if (next != nullptr && next != first)
        hp = next->GetID();
    // The id zero-extended into the EquipID dword.
    command->ActivateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
    command->EquipID = hp;
    command->EquipIDHigh = 0;
}

// Retail: 0x00544880
void CClientEquippedObj::ShipLeadAimFire()
{
    // Nothing is null-tested except the CShip narrowing's own chain, whose result
    // is used untested.
    IObjInspect const* const inspect = static_cast<IObjInspect const*>(this);

    // The nose (minus column 2).
    Transform const& xform = inspect->GetTransform();
    float dirX = -xform.rotation.e[0][2];
    float dirY = -xform.rotation.e[1][2];
    float dirZ = -xform.rotation.e[2][2];

    // Normalised, no zero test.
    double const invLen =
        1.0 / std::sqrt((static_cast<double>(dirY) * dirY + static_cast<double>(dirZ) * dirZ) +
                        static_cast<double>(dirX) * dirX);
    dirX = static_cast<float>(dirX * invLen);
    dirY = static_cast<float>(dirY * invLen);
    dirZ = static_cast<float>(dirZ * invLen);

    // GetTgtLeadFirePos on the CShip narrowing, untested.
    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Vector lead;
    if (ship->GetTgtLeadFirePos(lead))
    {
        // Scaled to the distance to the lead point.
        Vector const& pos = inspect->GetPosition();
        double const dx = static_cast<double>(lead.x) - pos.x;
        double const dy = static_cast<double>(lead.y) - pos.y;
        double const dz = static_cast<double>(lead.z) - pos.z;
        double const dist = std::sqrt((dz * dz + dy * dy) + dx * dx);
        dirX = static_cast<float>(dirX * dist);
        dirY = static_cast<float>(dirY * dist);
        dirZ = static_cast<float>(dirZ * dist);
    }
    else
    {
        dirX = static_cast<float>(static_cast<double>(dirX) * static_cast<double>(1e10f));
        dirY = static_cast<float>(static_cast<double>(dirY) * static_cast<double>(1e10f));
        dirZ = static_cast<float>(static_cast<double>(dirZ) * static_cast<double>(1e10f));
    }

    // Fire everything (FireWeapons, no hardpoints) at dir + position.
    Vector const& pos = inspect->GetPosition();
    Vector aim;
    aim.z = static_cast<float>(static_cast<double>(dirZ) + pos.z);
    aim.y = static_cast<float>(static_cast<double>(dirY) + pos.y);
    aim.x = static_cast<float>(static_cast<double>(dirX) + pos.x);
    int const playerID = (int)GetPlayerConnectionID();
    FireWeapons(nullptr, 0, &aim, playerID);
}

// Retail: 0x00544d70
unsigned char CClientEquippedObj::ShipHandleEquipUpdate(SpaceCommand const* command)
{
    // Neither `this` nor the command is tested.
    if (ShouldSkipLocalServerTick())
        return 1;

    SpaceCommand local = *command;
    ShipPreprocessEquipUpdate(&local);
    // Qualified: the plain call would reach CClientShipGameobj::HandleEquipMsg, which calls this.
    unsigned char const handled = CClientEquippedObj::HandleEquipMsg(&local);
    if (handled != 0)
        return 1;

    if (local.ID == USER_SET_TARGET)
    {
        // The target and its sub-object id.
        unsigned const targetID = local.ObjectID;
        unsigned short const subID = (unsigned short)local.SubObjectID;
        CClientGameobj* targetGo = ClientObjDB_FindObject(targetID, 0);
        if (targetGo != nullptr)
        {
            IObjRW* targetRw = static_cast<IObjRW*>(targetGo);
            int const playerID = (int)GetPlayerConnectionID();

            // The ship game object's own SetTarget (the CShip's target and the server).
            SetTarget(targetRw, subID, playerID);

            // Every gun gets the target too; each pass re-narrows the object (class & 0x503)
            // and walks its manager with no test of the result.
            EquipTraverser trav(EQUIP_TYPE_GUN);
            while (true)
            {
                CObject* const obj = m_Object;
                CEqObj* const ship = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                CEquip* const equip = ship->GetEquipManager().Traverse(trav);
                if (equip == nullptr)
                    break;
                unsigned short hpID = equip->GetID();
                SetGunTarget(&hpID, targetRw, subID, playerID);
            }
        }
    }
    else if (local.ID == USER_FIRE_FORWARD)
    {
        ShipLeadAimFire();
    }
    return 1;
}

// Retail: 0x00545cc0
void CClientShipGameobj::PlayFireFailedSound()
{
    // The "fire failed" beep. A cooldown above zero (or unordered) returns.
    if (!(m_FireFailedCooldown <= 0.0f))
        return;

    // Looked up once.
    if (m_FireFailedSoundArch == nullptr)
    {
        m_FireFailedSoundArch = LookupClientSoundArch(&g_FireFailedSound);
        if (m_FireFailedSoundArch != nullptr)
            AcquireClientSoundArch(m_FireFailedSoundArch);
    }

    // No archetype -> only the cooldown.
    if (m_FireFailedSoundArch != nullptr)
    {
        if (m_FireFailedSound == nullptr)
        {
            // PlayClientSoundArch creates the source.
            PlayClientSoundArch(m_FireFailedSoundArch, nullptr, &m_FireFailedSound, 0);
            m_FireFailedCooldown = g_FireFailedDelay;
            return;
        }
        if (m_FireFailedSound->IsActive())
        {
            m_FireFailedSound->SetStartOffset(0);
            m_FireFailedCooldown = g_FireFailedDelay;
            return;
        }
        m_FireFailedSound->Start(m_FireFailedSoundArch, 0);
    }

    m_FireFailedCooldown = g_FireFailedDelay;
}

// Retail: 0x00546640
int CClientShipGameobj::SetThrottle(float throttle)
{
    // CShip::SetThrottle on the object narrowed by 0x503, no null test.
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetThrottle(throttle);
    return 0;
}

// Retail: 0x00546680
int CClientShipGameobj::SetAxisThrottle(Vector const& axisThrottle)
{
    // The CShip's steering.
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x005466c0
int CClientShipGameobj::SetNudgeVec(Vector const& nudgeVec)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetNudgeVec(nudgeVec);
    return 0;
}

// Retail: 0x00546700
int CClientShipGameobj::SetStrafeDir(StrafeDir dir)
{
    // No null test on the narrowed object.
    if (ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->GetStrafeDir() == dir)
        return 0;

    // An inactive engine is switched on first.
    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short engineID = engine->GetID();
        static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true,
                                                (int)GetPlayerConnectionID());
    }

    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetStrafeDir(dir);
    return 0;
}

// Retail: 0x00547140
int CClientShipGameobj::SetFormationLeader(IObjRW* leader)
{
    // The CShip's formation-leader BaseWatcher (BaseWatcher::Set compares, then
    // SetPointer).
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->SetFormationLeader(leader);
    return 0;
}

// Retail: 0x005470f0
int CClientShipGameobj::SetFormationOffset(Vector const& offset)
{
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->FormationOffset = offset;
    return 0;
}

// Retail: 0x00547190
int CClientShipGameobj::AddFormationFollower(IObjRW* follower)
{
    return (int)(
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AddFormationFollower(follower));
}

// Retail: 0x005471c0
int CClientShipGameobj::RemoveFormationFollower(IObjRW* follower)
{
    return (int)(
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->RemoveFormationFollower(follower));
}

// Retail: 0x005467e0
int CClientShipGameobj::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    // Cargo jettison. From this client the request goes
    // to the server.
    if (sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID())
    {
        JettisonCargoInfo info;
        info.ObjectID = GetID();
        info.ItemID = equipID;
        info.Count = (unsigned int)count;
        GetLocalServerInterface()->JettisonCargo(GetPlayerConnectionID(), info);
        return 0;
    }

    // From the server: remove the cargo, open the bay and schedule one more close (the order
    // of the additions kept).
    CEquip* const equip =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindByID(equipID);
    CECargo* const cargo = CECargo::Cast(equip);
    if (cargo == nullptr)
        return 0;
    cargo->RemoveFromStack((unsigned)count);
    float const bayTime = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->OpenBay();
    ++m_BayCloseCount;
    m_BayCloseTimer = (float)(
        ((double)bayTime + CShip::JETTISON_CLEARANCE_TIME) + m_BayCloseTimer);
    return 0;
}

// Retail: 0x005468e0
int CClientShipGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    // Nothing is null-tested except the CShip
    // narrowing's own chain, whose result is used untested.
    int const localID = (int)GetPlayerConnectionID();
    unsigned char local = 0;
    if (sourceClient == -1 || sourceClient == localID)
        local = 1;

    CEqObj* eqObj = GetEqObject();
    CShip* ship = nullptr;
    if (eqObj != nullptr &&
        IsObjectClass(eqObj, CObject::CLASS_SHIP))
        ship = static_cast<CShip*>(eqObj);

    unsigned short effectiveSub = subTarget;
    if (local != 0)
    {
        if (target != nullptr)
            HUDPostCommand(USER_TARGET_CHANGED, 0);
        IObjRW* current = ship->GetTarget();
        if (current != target)
            effectiveSub = SUBOBJ_ID_NONE;
    }

    if (SinglePlayer() && local == 0)
        return 0;

    // GetSubTarget is only asked when the target is unchanged.
    if (ship->GetTarget() == target && ship->GetSubTarget() == effectiveSub)
        return 0;

    ship->SetTarget(target);
    ship->SetSubTarget(effectiveSub);

    if (local == 0)
        return 0;

    SetTargetInfo info;
    std::memset(&info, 0, sizeof(info));
    info.ObjectID = HostObjectID(this);
    info.SubObjID = SUBOBJ_ID_NONE;
    info.TargetObjectID = TargetObjectID(target);
    info.TargetSubObjID = effectiveSub;
    InvokeServerSetTarget(info);
    return 0;
}

// Retail: 0x00546a10
int CClientShipGameobj::ToggleCruise(bool engage, bool instant, int sourceClient)
{
    // Cruise.
    bool const local =
        sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return -5;

    CEEngine* const engine = CEEngine::Cast(
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
        return -2;

    // Engaging from this client first stops the thrusters.
    if (engine->GetCruiseActive() != (unsigned char)engage)
    {
        changed = true;
        if (engage && local)
            static_cast<IObjAffect*>(this)->ToggleThrusters(false,
                                                    (int)GetPlayerConnectionID());
        engine->EngageCruise(engage, instant);
    }

    if (!changed || !local)
        return 0;

    ActivateCruiseInfo info;
    info.ObjectID = GetID();
    info.DisruptCruise = (unsigned char)instant;
    info.Activate = engage;
    GetLocalServerInterface()->ActivateCruise(GetPlayerConnectionID(), info);
    return 0;
}

// Retail: 0x00546b50
int CClientShipGameobj::ToggleThrusters(bool activate, int sourceClient)
{
    // The thrusters.
    bool const local =
        sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return -5;

    // The engine is not cast here.
    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    if (engine == nullptr)
        return -5;
    unsigned char const cruise = static_cast<CEEngine*>(engine)->GetCruiseActive();
    bool const engineActive = engine->IsActive();
    if (local)
    {
        if (activate && cruise != 0)
            return -5;
        if (activate && !engineActive)
        {
            unsigned short engineID = engine->GetID();
            static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true, sourceClient);
        }
    }

    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    for (;;)
    {
        CEquip* const thruster =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetEquipManager().Traverse(walk);
        if (thruster == nullptr)
            break;
        if (thruster->IsActive() == activate)
            continue;
        changed = true;
        thruster->Activate(activate);
    }

    if (!changed || !local)
        return 0;

    ActivateThrustersInfo info;
    info.ObjectID = GetID();
    info.Activate = activate;
    GetLocalServerInterface()->ActivateThrusters(GetPlayerConnectionID(), info);
    return 0;
}

// Retail: 0x00546df0
int CClientShipGameobj::RequestEvent(int requestType, unsigned const* targetID,
                                unsigned const* secondID, int flag, CRequestCB* callback)
{
    // GetID is called after both ids are read.
    m_PendingRequestCB = callback;
    unsigned const second = *secondID;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    GetLocalServerInterface()->RequestEvent(requestType, selfID, target, second,
                                (unsigned long)flag, GetPlayerConnectionID());
    return 0;
}

// Retail: 0x00546e40
int CClientShipGameobj::RequestCancel(int requestType, unsigned const* targetID, int arg3)
{
    m_PendingRequestCB = nullptr;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    GetLocalServerInterface()->RequestCancel(requestType, selfID, target, (unsigned long)arg3,
                                 GetPlayerConnectionID());
    return 0;
}

// Retail: 0x00546e90
int CClientShipGameobj::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                                     bool fastExit, float speed)
{
    // Only the exit ring is tested.
    if (exitRing == nullptr)
        return -4;

    // No null test on the narrowed CShip.
    IObjRW* const self = static_cast<IObjRW*>(this);
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    if (ship->GoTradelane(entranceRing, exitRing, self, fastExit, speed) != 0)
        return -5;

    // The ids are read in this order.
    GoTradelaneInfo info;
    info.ObjectID = self->GetID();
    info.TradelaneRing1 = entranceRing->GetID();
    info.TradelaneRing2 = exitRing->GetID();
    info.MidLane = fastExit;
    GetLocalServerInterface()->GoTradelane(GetPlayerConnectionID(), info);

    // TradeLaneShipGoHandler's result is not used.
    CClientGameobj* const entranceGo = ClientObjDB_FindObject(entranceRing->GetID(), (int)ClientGameobjKind::SOLAR);
    CClientGameobj* const exitGo = ClientObjDB_FindObject(exitRing->GetID(), (int)ClientGameobjKind::SOLAR);
    TradeLaneShipGoHandler(this, entranceGo, exitGo);
    return 0;
}

// Retail: 0x00546f80
int CClientShipGameobj::StopTradelane()
{
    // No null test on the narrowed CShip.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->StopTradelane();

    // The ship's own behavior manager (not null-tested) hears EVENT_TRADELANE -- the same block the
    // server's NotifyStopTradelane builds.
    IBehaviorManager* const behavior = static_cast<CEqObj*>(ship)->GetBehaviorInterface();
    BehaviorTradelaneEvent block;
    block.EnteringLane = 0;
    block.ExitRequested = 0;
    block.FastExit = 0;
    block.Speed = 0.0f;
    block.Field_0x08 = 0;
    block.ShipID = GetID();
    block.EntranceID = ship->GetTradelaneEntranceRing();
    block.ExitID = 0;
    BehaviorManagerEvent event;
    event.EventType = BehaviorManagerEvent::EVENT_TRADELANE;
    event.Data = &block;
    behavior->OnEvent(&event);

    // Evaluated exit ring first, then entrance, then the id.
    unsigned const exitID = ship->GetTradelaneExitRing();
    unsigned const entranceID = ship->GetTradelaneEntranceRing();
    unsigned const selfID = GetID();
    GetLocalServerInterface()->StopTradelane(GetPlayerConnectionID(), selfID, entranceID, exitID);

    TradeLaneShipStop(this);
    return 0;
}

// Retail: 0x00547250
int CClientShipGameobj::PlayShipVoice(int argA, int argB)
{
    // argB is not read. The player's ship only: the voice line for argA.
    (void)argB;
    if (GetPlayerObjRW() != this)
        return 0;
    unsigned voiceID = 0;
    switch (argA)
    {
    case SHIP_VOICE_DOCK_TOO_FAR:
        voiceID = g_ShipVoiceDockTooFarID;
        break;
    case SHIP_VOICE_TRADE_LANE_DISRUPTED:
        voiceID = g_ShipVoiceTradeLaneDisruptedID;
        break;
    case SHIP_VOICE_FORMATION_LOST:
        voiceID = g_ShipVoiceFormationLostID;
        break;
    default:
        return 0;
    }
    if (voiceID != 0)
        NNVoiceEnqueue(voiceID, 0);
    return 0;
}

// Retail: 0x00546d00
void CClientShipGameobj::RequestReturned(int result, int code, int extra)
{
    if (m_PendingRequestCB == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ShipSourceFile, 0x863,
              "stale request detected");
        return;
    }
    if (!m_PendingRequestCB->OnResult(result, code, extra))
        m_PendingRequestCB = nullptr;

    if (GetPlayerObjRW() != this)
        return;

    // The docking voice line.
    unsigned voiceID = 0;
    if (result == 0)
    {
        switch (code)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
            voiceID = g_ShipVoiceDockDeniedHostileID;
            break;
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
            voiceID = g_ShipVoiceDockDeniedLockedID;
            break;
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            voiceID = g_ShipVoiceCannotDockID;
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            voiceID = g_ShipVoiceWaitingToDockID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            voiceID = g_ShipVoiceDockGrantedID;
            break;
        default:
            return;
        }
    }
    else if (result == 2)
    {
        switch (code)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            voiceID = g_ShipVoiceCannotDockID;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            voiceID = g_ShipVoiceDockGrantedID;
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }
    if (voiceID != 0)
        NNVoiceEnqueue(voiceID, 0);
}

// Retail: 0x005471f0
int CClientShipGameobj::LaunchComplete(unsigned baseObjID)
{
    // IServer::LaunchComplete.
    unsigned const selfID = GetID();
    GetLocalServerInterface()->LaunchComplete(baseObjID, selfID);
    return 0;
}

// Retail: 0x00547220
int CClientShipGameobj::JumpInComplete(unsigned systemID)
{
    // IServer::JumpInComplete.
    unsigned const selfID = GetID();
    GetLocalServerInterface()->JumpInComplete(systemID, selfID);
    return 0;
}

// Retail: 0x00543b40
void CClientShipGameobj::RequestLand(CClientGameobj* dockGo, unsigned const* baseID)
{
    m_ShipFlags |= SHIP_FLAG_LANDING;

    if (dockGo != nullptr)
    {
        // CAction_Land with the dock's object narrowed to a CEqObj (null otherwise).
        CObject* const dockObject = dockGo->GetObject();
        CEqObj* dock = nullptr;
        if (dockObject != nullptr &&
            IsObjectClass(dockObject, CObject::CLASS_SOLAR))
            dock = static_cast<CEqObj*>(dockObject);
        m_Actions.Add(new CAction_Land(this, dock));

        Vector zero;
        zero = {0.0f, 0.0f, 0.0f};
        static_cast<IObjAffect*>(this)->SetAxisThrottle(zero);

        // The camera only follows the watched player ship.
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            return;

        // Unless the docking camera already has the view, it goes to the dock's "HPDockCam"
        // 'A' hardpoint (GetHardpoint returns 0 on success). A failed lookup leaves the camera
        // alone.
        if (!CSpaceApp::IsDockingCameraCurrent())
        {
            Transform csys;
            csys.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            csys.translation = {0.0f, 0.0f, 0.0f};
            char hardpointName[0x40];
            sprintf(hardpointName, "%s%c", "HPDockCam", 'A');
            if (dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0)
            {
                CloseRearAndTurretViewsForDocking();
                CSpaceApp::SetDockingCameraTransform(&csys);
            }
        }

        // Always: the docking camera's fade over three seconds.
        CSpaceApp::BeginDockingCameraSequence(3.0f);
        return;
    }

    // No dock.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        // The player's ship: an ERROR for base 0, the base asked for anyway, and the hard cut
        // to a covered screen.
        if (*baseID == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ShipSourceFile, 0x2a8,
                  "Cannot land on BASE_ID_NONE");
        }
        SetPendingLandBase(baseID);
        SetFadeImmediate(1.0f);
        return;
    }
    // Any other ship is marked for removal.
    MarkForRemoval(true);
}

// Retail: 0x005397f0
void CClientGameobj::SetOwnerPlayer(unsigned playerID)
{
    // No null test on the narrowed object.
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetOwnerPlayer(playerID);
}

// Retail: 0x005437d0
void CClientShipGameobj::SetJumpState(int state)
{
    // The player test is made afresh at every use, as in the original. No null test on the
    // narrowed CShip anywhere.
    switch (state)
    {
    case JUMP_STATE_NONE:
    {
        if (m_JumpEffect != nullptr)
        {
            delete m_JumpEffect;
            m_JumpEffect = nullptr;
        }
        // Leaving JUMP_STATE_ARRIVED on the player's ship.
        if (m_JumpState == JUMP_STATE_ARRIVED &&
            static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetControlExclusion(0);
            g_NNScreenUp = false;
        }
        break;
    }
    case JUMP_STATE_JUMP_OUT:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->StartJumpOut();
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            CSpaceApp::RequestCameraMode("player");
        // Control exclusion 7 (after a 0 when 7 is already set).
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
            if (ship->IsControlExcluded(7))
                ship->SetControlExclusion(0);
            ship->SetControlExclusion(7);
            g_NNScreenUp = true;
        }
        // Every ship drops its target.
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        break;
    }
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->EnterTunnel();
        IAction* const jumpOut = m_Actions.Find("JumpOut");
        if (jumpOut != nullptr)
            m_Actions.Remove(jumpOut);
        // Any ship but the player's is removed; in single player its CShip also gets an
        // AddRef/Release probe, and -- when that Release does not return 1 -- no owner and no
        // control exclusion.
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            break;

        MarkForRemoval(true);
        if (!SinglePlayer())
            break;

        CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        ship->SetJumpedOut(true);
        ship->AddRef();
        if (ship->Release() != 1)
        {
            ship->SetOwnerPlayer(0);
            ship->SetControlExclusion(0);
        }
        break;
    }
    case JUMP_STATE_JUMP_IN_TUNNEL:
    {
        // The effect's hook for this state is empty. The destination system becomes the
        // pending jump system.
        if (m_JumpEffect != nullptr)
        {
            unsigned const destSystem = m_JumpEffect->DestSystem;
            SetPendingJumpSystem(&destSystem, false);
        }
        break;
    }
    case JUMP_STATE_JUMP_IN:
    {
        // The player's character jumps in at the effect's exit frame and the effect's jump-in
        // hook runs; any other ship is just beamed there.
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect != nullptr)
        {
            if (GetID() == GetPlayerCharacterID())
            {
                float const speed = effect->JumpInTime;
                ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)
                    ->JumpIn(static_cast<IObjRW*>(this), effect->JumpInPosition,
                              effect->JumpInOrientation, speed);
                m_JumpEffect->StartJumpIn();
            }
            else
            {
                ObjectCast<CObject>(m_Object, CObject::CLASS_SHIP)
                    ->BeamObject(effect->JumpInPosition, effect->JumpInOrientation, false);
            }
        }
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        m_JumpInReady = 0;
        break;
    }
    case JUMP_STATE_ARRIVED:
    {
        // FinishJump with no null test; the player's character gets the arrival caption.
        m_JumpEffect->FinishJump();
        if (GetID() == GetPlayerCharacterID())
            NNArrivalTextShow();
        break;
    }
    default:
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ShipSourceFile, 0x272,
              "invalid jump state set in ship");
        break;
    }

    if (m_JumpEffect != nullptr)
        m_JumpEffect->Clock = 0.0f;
    m_JumpState = state;
}

// Retail: 0x00543530
void CClientShipGameobj::BeginJumpOut(CClientGameobj* gate)
{
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    // Null on a failed new.
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this, static_cast<CClientSolarGameobj*>(gate));

    unsigned gateType = 0;
    if (gate != nullptr)
        gate->GetType(gateType);

    SetJumpState(JUMP_STATE_JUMP_OUT);

    // CAction_JumpOut; the effect is not null-tested.
    m_Actions.Add(new CAction_JumpOut(this, m_JumpEffect->JumpOutTime,
                                   gateType));
}

// Retail: 0x00543630
void CClientShipGameobj::BeginJumpIn(Vector const* pos, Matrix const* orient)
{
    m_JumpInReady = 1;

    // The player's ship: its effect takes the exit frame and the active camera's cut flag is
    // raised. The original writes through the effect with no test; a switch-in through a gate
    // that no jump out started has none, and here the ship is then left alone.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        effect->JumpInPosition = *pos;
        effect->JumpInOrientation = *orient;
        CSpaceApp::RaiseActiveCameraCut();
        return;
    }

    // Any other ship gets a fresh no-gate effect (not null-tested).
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this);
    JumpShipEffect* const effect = m_JumpEffect;
    effect->JumpInPosition = *pos;
    effect->JumpInOrientation = *orient;
    SetJumpState(JUMP_STATE_JUMP_IN);
}

// Retail: 0x00543750
void CClientShipGameobj::RequestSystemSwitch(CClientGameobj* gate)
{
    // No null test on the narrowed gate.
    CSolar const* const solar = ObjectCast<CSolar>(gate->GetObject(), CObject::CLASS_SOLAR);
    unsigned const destSystem = solar->GetDestSystem();
    SetPendingJumpSystem(&destSystem, false);
}

// Retail: 0x005437a0
void CClientShipGameobj::AirlockIn(Vector const& pos, Matrix const& orient)
{
    // No null test on the narrowed object.
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AirlockIn(pos, orient);
}

// The launch camera's Csys: the orientation followed directly by the position, twelve floats.
static_assert(offsetof(Transform, translation) == 0x24, "Csys12: position after 3x3");
static_assert(sizeof(Transform) == 0x30, "Csys12: twelve floats");

// Retail: 0x00543d50
void CClientShipGameobj::LaunchFromDock(CClientGameobj* dockGo, int launchIndex)
{
    if (GetID() != GetPlayerCharacterID())
        return;

    CEqObj* dockEqObj = nullptr;
    if (dockGo != nullptr)
    {
        CObject* const dockObj = dockGo->GetObject();
        if (dockObj != nullptr &&
            IsObjectClass(dockObj, CObject::CLASS_EQ_OBJ))
            dockEqObj = static_cast<CEqObj*>(dockObj);
    }

    // No null test on the narrowed CShip.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->Launch(this, dockEqObj, launchIndex);

    StarSysSuppressPlayerCollisions(7.0);

    // The camera only follows the watched player ship.
    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
        return;

    // Initialised once, before the first lookup. Both GetHardpoint calls write into the same
    // pair, so a failed first lookup leaves whatever it wrote for the second.
    Transform csys;
    csys.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    csys.translation = {0.0f, 0.0f, 0.0f};

    char hardpointName[0x40];
    int const suffix = launchIndex + 'A';
    sprintf(hardpointName, "%s%c", "HPLaunchCam", suffix);

    // 0 is success. No null test on the dock here.
    bool found = dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0;
    if (!found)
    {
        sprintf(hardpointName, "%s%c", "HPDockCam", suffix);
        found = dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0;
    }

    CloseRearAndTurretViewsForDocking(); // on both arms
    if (found)
    {
        CSpaceApp::SetDockingCameraTransform(&csys);
    }
    else
    {
        CSpaceApp::RequestCameraMode("player");
    }
}

// Retail: 0x00549e30
void CloseRearAndTurretViewsForDocking()
{
    // The HUD status is read twice with no null test; each byte is compared with 1.
    if (GetHUDStatus()->RearView == 1)
        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
    if (GetHUDStatus()->TurretView == 1)
        HUDPostCommand(USER_AUTO_TURRET, 0);
}
