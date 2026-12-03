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
#include "ClientSolarGameobj.h" // CClientSolarGameobj (the jump gate solar)

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"   // GameobjEffectListStorage::Clear / CliEquipFirePacket / fire-host ports
#include "Common/CliArch.h"       // Archetype::CliShipBayDoorSound (CliShip +0x54 / +0x58, retail +0x58 / +0x5c)
#include "Debris.h"       // FindDebrisArch / CreateDebrisGameobjForObject (FUN_00533d10)
#include "Space/Effects/ClientEquipFX.h"     // CClientGameobj::RebuildEquipFX / CClientGameobj::ClearEquipFX
#include "Space/Effects/Action_Explode.h"    // Action_Explode (FUN_005361e0)
#include "Space/Effects/ClientFuse.h"         // FuseBurnNode
#include "ClientObjDB.h"        // GetClientObjDB (DAT_00678a2c)
#include "Common/Csys.h"         // Transform (the launch camera's Csys)
#include "Common/FLIDMaker.h"           // CreateID
#include "Common/INIReader.h"          // INI_Reader (Solar ReadINI, FUN_005485c0)
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"  // pub::StateGraph::GetStateGraph
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"      // DestroyType
#include "Common/CmnMisc.h"         // SinglePlayer, GetFileSysPath (Common exports)
#include "DACOM/DACOM.h"               // FDUMP
#include "Common/Constants.h"
#include "Common/PhySys.h"       // Collision::CalcCollisionDamage
#include "Space/Effects/EffectTypes.h"    // EffectTypeWithinPerf (FUN_004fd570)
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"       // SetFadeImmediate (FUN_00412070)
#include "Common/Graphics/EngineLight.h"        // m_EngineLight setters (FUN_00544230)
#include "Common/Graphics/GameLight.h"           // CGameLight, GameLightConstruct / GameLightHeapAlloc
#include "Core/GameOptions.h"        // GetGameOption (FUN_005792b0)
#include "Core/FrameTimer.h"           // ShouldSkipLocalServerTick (FUN_0042d740)
#include "Common/Audio/ClientSoundArch.h"     // LookupClientSoundArch (FUN_0042ae40), Source3D factory
#include "NeuroNet/NNMessaging.h"        // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/NNModal.h"            // g_NNScreenUp (DAT_0067dcc8), NNArrivalTextShow (FUN_0045b310)
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/HUD_DamageIndicator.h" // GetHUDDamageIndicator (DAT_00674a10), FUN_004d6d40 / 004d6cd0
#include "Space/HUD/HUD_Status.h"     // GetHUDStatus (DAT_00674aa0)
#include "Space/Effects/JumpEffect.h"         // JumpShipEffect (Ship +0x188, dtor FUN_00503a80)
#include "Space/Effects/GateTunnel.h"         // CGateTunnel::Light (+0x2a8, Ship slot 97 LAB_00546480)
#include "Common/Graphics/PartCache.h"          // CopyTransform12 (FUN_00406880)
#include "Render/IFLAppearance.h" // FUN_005462d0 / 00546380 / 00546400
#include "Space/HUD/HUD_Waypoint.h"        // GetHUDWaypoint (DAT_00674bc8), FUN_004f4d20 / 004f4ca0
#include "Common/Mouse.h"       // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "Interface/Controls/UIPulse.h"         // g_NNPaletteViolet (DAT_00679b80)
#include "Interface/Win3DEngineSubmit.h" // FUN_00433f40 / FUN_00434630 (Solar waypoint marker)
#include "Space/ActionLand.h"  // Action_Land (FUN_00542b70)
#include "Space/Effects/ParticleEffect.h"     // CParticleEffect, CParticleEffect::Kill / Release
#include "Space/PlayerBehavior.h"     // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"        // GetPlayerCharacterID (DAT_00673378), GetPlayerConnectionID
#include "RendComp/RendComp.h"     // IRenderer2 (Guided slot 112's extents / centre)
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0)
#include "SoundManager/SoundManager.h"        // ISoundSource
#include "Space/Cameras/SpaceCamera.h"        // SetDockingCameraTransform / RequestSpaceCameraMode
#include "Space/SceneObjDraw.h" // CClientGameobj::PickLOD (FUN_00539820)
#include "Space/SpaceApp.h"         // SetPendingLandBase (FUN_00548ef0)
#include "Space/Environment/StarSphere.h"         // CStarSphere (Solar +0xe4)
#include "Space/Environment/StarSys.h"            // StarSysSuppressPlayerCollisions, GetAttitudeClass
#include "Space/Environment/TexturePanels.h"      // TexturePanelsCreate / Load (Solar "ring", FUN_005485c0)
#include "Space/Effects/TradeLaneRingRuntime.h"        // TradeLaneShipGoHandler (the LAB_00546e90 tail)
#include "Common/Graphics/VisEffectArch.h"     // FindEffectArch / EffectArch::AddRef / EffectArch::Release

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

namespace
{
    // .rdata:005dff40 -- FUN_00543b40's FDUMP file argument.
    char const g_ShipSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\ship.cpp";
}

// ===========================================================================
// Ship
// ===========================================================================

CClientShipGameobj::CClientShipGameobj()
    : CClientEquippedObj(ClientGameobjKind::SHIP)
{
    // FUN_00543380, members in store order.
    m_BayCloseTimer = 0;
    m_BayCloseCount = 0;
    m_PendingRequestCB = nullptr;
    m_ThrusterSound = nullptr;
    m_AtmosphereBurnCompanion[0] = nullptr;
    m_AtmosphereBurnCompanion[1] = nullptr;
    m_AtmosphereBurnCompanion[2] = nullptr;
    m_AtmosphereBurnCompanion[3] = nullptr;
    m_PilotMeshArch = nullptr;
    m_PilotMeshHolder.Construct();                                         // FUN_00420d40
    m_PilotTransform.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    m_PilotTransform.translation = {0.0f, 0.0f, 0.0f};
    m_FireFailedSoundArch = nullptr;
    m_FireFailedSound = nullptr;
    m_FireFailedCooldown = 0;
    m_HullBreachWarned = 0;
    m_JumpInReady = 0;
    m_TradeLaneRing = 0;
    int companionSlot = 0;
    for (companionSlot = 0; companionSlot < 4; ++companionSlot)
        m_TradeLaneShipCompanion[companionSlot] = nullptr;
    for (companionSlot = 0; companionSlot < 4; ++companionSlot)
        m_TradeLaneTunnelCompanion[companionSlot] = nullptr;
    m_TradeLaneFlags = 0;
    // Retail clears bits 0..1 and then stores 0; its store is a dword that also covers the
    // three padding bytes behind the flags.
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    m_JumpEffect = nullptr;
    m_ShipFlags = 0;
    m_JumpState = JUMP_STATE_NONE;
    // 1/32768 is DAT_005caeec.
    m_NebulaUpdateTimer = (float)((double)rand() * 3.0517578125e-05);
}

CClientShipGameobj::~CClientShipGameobj()
{
    // FUN_005444a0. It runs with ESI = this + 0xc (the CBase sub-object), so retail's
    // ESI-relative offsets are 0xc below the gameobj offsets used here.
    m_PilotMeshHolder.Release(); // FUN_00420f70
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
    // Dtor FUN_00503a80.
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
                                       ? static_cast<CSimple const*>(owned)->m_OwnerPlayer
                                       : GetPlayerConnectionID();
            disconnectDB = owner == GetPlayerConnectionID();
        }
        if (disconnectDB)
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
    // The +0x160 member's destructor (FUN_00544710, inlined): +0x174 first, then +0x164.
    reinterpret_cast<EffectCompanion*>(m_TradeLaneTunnelCompanion)->Clear();
    reinterpret_cast<EffectCompanion*>(m_TradeLaneShipCompanion)->Clear();
    // (FUN_00420d10 on +0x108 only restores the holder's vptr.)
    reinterpret_cast<EffectCompanion*>(m_AtmosphereBurnCompanion)->Clear();
}

namespace
{
    char const g_CreateEffectSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\createeffect.h";

    // EffectArch's constructor / destructor (FUN_0040e250 / FUN_0040e2a0), used for the stack
    // archetypes the notify handlers build, live with the registry in VisEffectArch.cpp.
    // The stack archetype is EH state 0 of those frames, so its destructor also runs on the
    // unwind path: hence a scoped object.
    struct ScopedEffectArch
    {
        ScopedEffectArch()
        {
            arch.Construct();
        }
        ~ScopedEffectArch()
        {
            arch.Destruct();
        }
        EffectArch arch;

    private:
        ScopedEffectArch(ScopedEffectArch const&) = delete;
        ScopedEffectArch& operator=(ScopedEffectArch const&) = delete;
    };

    // The createeffect.h companion {Arch, sound, particle, light} (FUN_005154a0), EH state 1
    // of the same frames: cleared by FUN_00502d90 on both paths.
    struct ScopedEffectCompanion
    {
        explicit ScopedEffectCompanion(EffectArch* arch)
        {
            slots.m_EffectArch = arch;
            slots.m_Sound = nullptr;
            slots.m_Effect = nullptr;
            slots.m_Light = nullptr;
        }
        ~ScopedEffectCompanion()
        {
            slots.Clear(); // FUN_00502d90
        }
        EffectCompanion slots;

    private:
        ScopedEffectCompanion(ScopedEffectCompanion const&) = delete;
        ScopedEffectCompanion& operator=(ScopedEffectCompanion const&) = delete;
    };

    // FUN_00544230 (createeffect.h; thiscall on the effect factory DAT_00674c60, which it does
    // not read) -- start whatever the companion holds with Arch, drop what will not start, and
    // report whether anything is still alive.
    bool CreateEffectStart(void* companion16, EffectArch* arch)
    {
        void** const companion = static_cast<void**>(companion16);

        CParticleEffect* const particle = static_cast<CParticleEffect*>(companion[2]);
        if (particle != nullptr && particle->CParticleEffect::Start(arch) == 0)
        {
            particle->Release();
            companion[2] = nullptr;
        }

        // No sound archetype or a refusal releases the source.
        ISoundSource* const sound = static_cast<ISoundSource*>(companion[1]);
        if (sound != nullptr)
        {
            sound->SetLooping((unsigned char)(arch->m_Flags & 1));
            if (arch->m_SndEffect == nullptr || sound->Start(arch->m_SndEffect, 0) == 0)
            {
                sound->Release();
                companion[1] = nullptr;
            }
        }

        // Failure warns and releases; otherwise a named animation is attached -- the lookup
        // result is not null-tested.
        CGameLight* const light = static_cast<CGameLight*>(companion[3]);
        if (light != nullptr)
        {
            light->SetType(LIGHT_POINT, true);
            light->SetColorBytesAlt(&arch->m_LgtColorR);
            light->SetRadius(arch->m_LgtRadius);
            if (!light->CGameLight::Enable())
            {
                IDString name;
                name.m_ID = arch->m_NicknameID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt open light",
                      g_CreateEffectSourceFile, 0xce, name.GetString());
                light->Release();
                companion[3] = nullptr;
            }
            else if (arch->m_LgtEffectLen != 0)
            {
                light->AttachAnim(GameLightFindAnimByName(arch->m_LgtEffect),
                                  arch->m_LgtRangeScale, arch->m_LgtTimeScale, 0.0f);
            }
        }

        // Alive: a particle without the deactivated bit, an active sound, or a light with no
        // animation keys.
        CParticleEffect* const liveParticle = static_cast<CParticleEffect*>(companion[2]);
        if (liveParticle != nullptr && (liveParticle->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            return true;
        ISoundSource* const liveSound = static_cast<ISoundSource*>(companion[1]);
        if (liveSound != nullptr && liveSound->IsActive() != 0)
            return true;
        CGameLight* const liveLight = static_cast<CGameLight*>(companion[3]);
        if (liveLight != nullptr && liveLight->m_Anim.m_Keys == nullptr)
            return true;
        return false;
    }

    // The createeffect.h sequence the notify handlers inline (ship FUN_00545670, solar
    // FUN_005478f0 three times; the attach step is out of line as FUN_005480c0 in the solar
    // copies). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion is
    // copied into Go's effect list (FUN_004fcea0) -- slot 0 there keeps the address of the
    // caller's stack archetype, exactly as retail's does. The local companion is cleared
    // (FUN_00502d90) either way.
    void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                               Transform const* pose)
    {
        if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
            return;

        ScopedEffectCompanion scoped(arch); // FUN_005154a0; FUN_00502d90 at scope exit
        EffectCompanion* const companion = &scoped.slots;
        if (GetGameOption(GAME_OPT_PARTICLES) != 0 && arch->m_VisEffect != nullptr &&
            arch->m_VisEffect->m_Nickname[0] != '\0')
            companion->m_Effect = ParticleEffectCreate();
        if (arch->m_SndEffect != nullptr)
            companion->m_Sound = CreateClientSoundSource3D();
        if (arch->m_LgtRadius > 0.0f)
            companion->m_Light = GameLightConstruct(static_cast<CGameLight*>(GameLightHeapAlloc(0x12c)));

        if (companion->m_Effect != nullptr)
            companion->m_Effect->Attach(go, engineIndex,
                                      pose);
        if (companion->m_Sound != nullptr)
            companion->m_Sound->SetPose(engineIndex, pose);
        if (companion->m_Light != nullptr)
            companion->m_Light->AttachLocalXform(engineIndex,
                                               pose);

        if (CreateEffectStart(companion, arch))
            go->m_EffectList.Insert(companion);
    }

    // FUN_00545670 case 2: the bay doors' sound at the hull's
    // m_HPBaySurface hardpoint -- bay_doors_open_snd when the event's byte is set, else
    // bay_doors_close_snd. It is the createeffect.h sequence inlined on a stack EffectArch
    // that carries only the sound.
    void ShipBayDoorSound(CClientShipGameobj* go, bool open)
    {
        // The CShip narrowing (class & 0x503) is not null-tested before +0x88 is read.
        CObject* const obj = go->m_Object;
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        Archetype::CShipArchetype const* const shipArch =
            static_cast<Archetype::CShipArchetype const*>(ship->m_Archetype);

        // The hardpoint in the object's own frame; an empty name or a miss leaves position
        // zero and orientation identity (the CRC word is not written).
        HardpointInfo hp;
        long hpHandle = 0;
        char const* const hpName = shipArch->m_HPBaySurface.m_Value;
        if (hpName[0] == '\0' || !FindHardpointPS(go->GetIndex(), hpName, hpHandle, hp))
        {
            hp.position = {0.0f, 0.0f, 0.0f};
            MatrixSetIdentity(hp.orient);
        }

        // The sound id is the CliShip companion's +0x54 / +0x58 (retail +0x58 / +0x5c).
        ScopedEffectArch scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
        EffectArch& arch = scoped.arch;
        IDString const* const soundID = Archetype::CliShipBayDoorSound(shipArch->m_Companion, open);
        arch.m_SndEffect = LookupClientSoundArch(soundID);

        Transform pose;
        pose.rotation.e[0][0] = hp.orient.e[0][0];
        pose.rotation.e[0][1] = hp.orient.e[0][1];
        pose.rotation.e[0][2] = hp.orient.e[0][2];
        pose.rotation.e[1][0] = hp.orient.e[1][0];
        pose.rotation.e[1][1] = hp.orient.e[1][1];
        pose.rotation.e[1][2] = hp.orient.e[1][2];
        pose.rotation.e[2][0] = hp.orient.e[2][0];
        pose.rotation.e[2][1] = hp.orient.e[2][1];
        pose.rotation.e[2][2] = hp.orient.e[2][2];
        pose.translation = hp.position;
        long const engineIndex = go->GetIndex();

        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
}

void CClientShipGameobj::PlayCargoJettisonSound()
{
    // FUN_00543f50 -- the bay-door sequence of FUN_00545670 case 2 with SND_CARGO_JETTISONED
    // (the Common export) as the sound.
    if (g_SndCargoJettisoned.IsEmpty())
        return;

    // The narrowed CShip is not null-tested.
    CObject* const obj = m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
    Archetype::CShipArchetype const* const shipArch = static_cast<Archetype::CShipArchetype const*>(ship->m_Archetype);
    HardpointInfo hp;
    long hpHandle = 0;
    char const* const hpName = shipArch->m_HPBaySurface.m_Value;
    if (hpName[0] == '\0' || !FindHardpointPS(GetIndex(), hpName, hpHandle, hp))
    {
        hp.position = {0.0f, 0.0f, 0.0f};
        hp.orient = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    }

    ScopedEffectArch scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
    EffectArch& arch = scoped.arch;
    arch.m_SndEffect = LookupClientSoundArch(&g_SndCargoJettisoned);

    Transform pose;
    pose.rotation.e[0][0] = hp.orient.e[0][0];
    pose.rotation.e[0][1] = hp.orient.e[0][1];
    pose.rotation.e[0][2] = hp.orient.e[0][2];
    pose.rotation.e[1][0] = hp.orient.e[1][0];
    pose.rotation.e[1][1] = hp.orient.e[1][1];
    pose.rotation.e[1][2] = hp.orient.e[1][2];
    pose.rotation.e[2][0] = hp.orient.e[2][0];
    pose.rotation.e[2][1] = hp.orient.e[2][1];
    pose.rotation.e[2][2] = hp.orient.e[2][2];
    pose.translation = hp.position;
    long const engineIndex = GetIndex();

    CreateEffectOnGameobj(this, &arch, engineIndex, &pose);
}

// The three NN voice lines the ship notify queues (static-init CreateID entries).
unsigned g_ShipVoiceCargoExpiredID = CreateID("cargo_expired");     // DAT_00678b58, LAB_00542910
unsigned g_ShipVoiceWeaponExpiredID = CreateID("weapon_expired");   // DAT_00678b54, LAB_00542930
unsigned g_ShipVoiceEngineCriticalID = CreateID("engine_critical"); // DAT_00678b4c, LAB_00542970
// DAT_00678b50, LAB_00542950 -- queued by slot 102 (LAB_00545f50) below 20% hull.
unsigned g_ShipVoiceHullBreachID = CreateID("hull_breach_imminent");
// The request-answer and IObjAffect slot 27 voice lines (static-init CreateID entries; readers
// FUN_00546d00 and FUN_00547250).
unsigned g_ShipVoiceTradeLaneDisruptedID = CreateID("nnvoice_trade_lane_disrupted"); // DAT_00678b34, LAB_00542a30
unsigned g_ShipVoiceDockGrantedID = CreateID("dock_granted");               // DAT_00678b30, LAB_00542a50
unsigned g_ShipVoiceDockDeniedHostileID = CreateID("dock_denied_hostile");  // DAT_00678b2c, LAB_00542a70
unsigned g_ShipVoiceDockDeniedLockedID = CreateID("dock_denied_locked");    // DAT_00678b28, LAB_00542a90
unsigned g_ShipVoiceCannotDockID = CreateID("cannot_dock");                 // DAT_00678b24, LAB_00542ab0
unsigned g_ShipVoiceWaitingToDockID = CreateID("waiting_to_dock");          // DAT_00678b20, LAB_00542ad0
unsigned g_ShipVoiceDockTooFarID = CreateID("nnv_dock_too_far");            // DAT_00678b1c, LAB_00542af0
unsigned g_ShipVoiceFormationLostID = CreateID("nnv_formation_lost");       // DAT_00678b10, LAB_00542b50

namespace
{
    // The collision group types of the engine nozzles.
    unsigned const ENGINE_GROUP_TYPE_MASK =
        Archetype::CollisionGroup::GROUP_TYPE_ENGINE | Archetype::CollisionGroup::GROUP_TYPE_PORT_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_TOP_ENGINE |
        Archetype::CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE;
}

void CClientShipGameobj::Notify(Event code, void* param)
{
    // FUN_00545670 (INotify slot 0 on the +0xac sub-object), then always EquippedObj's notify.
    switch ((int)code)
    {
    case INotify::BAY_STATE_CHANGED:
        ShipBayDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
        break;
    case INotify::EQUIP_EXPIRED:
        // The player's ship only; FUN_00489e80 is the NN voice queue.
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceWeaponExpiredID, 0);
        break;
    case INotify::CARGO_EXPIRED:
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NNVoiceEnqueue(g_ShipVoiceCargoExpiredID, 0);
        break;
    case INotify::ARCH_GROUP_DAMAGED:
    {
        // The player's ship, a CArchGroup whose collision group type has an engine bit and
        // whose relative health is below double 0.05 (DAT_005d5b58; equal and NaN stop).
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

namespace
{
    // FUN_005478f0 codes 0 and 1: the solar's open_sound (CliSolar +0x54) or close_sound
    // (+0x58) at the root, pose identity -- the same createeffect.h sequence as the ship's bay
    // doors, with FUN_005480c0 doing the attach.
    void SolarDoorSound(CClientSolarGameobj* go, bool open)
    {
        // The archetype is read through the 0x303 narrowing without a null test.
        CObject* const obj = go->m_Object;
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        ScopedEffectArch scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
        EffectArch& arch = scoped.arch;
        IDString const* const soundID =
            Archetype::CliSolarDoorSound(solar->m_Archetype->m_Companion, open);
        arch.m_SndEffect = LookupClientSoundArch(soundID);

        Transform pose = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};
        long const engineIndex = go->GetIndex();
        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
}

void CClientSolarGameobj::Notify(Event code, void* param)
{
    // FUN_005478f0 (INotify slot 0 on the +0xac sub-object). Codes 0, 1 and 0x11; every path
    // ends in EquippedObj's notify.
    int const kind = (int)code;
    if (kind == INotify::DOCK_ANIM_ENDED)
    {
        // The archetype is read through the narrowing without a null test.
        CObject* const obj = m_Object;
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        Archetype::CEqObjArchetype const* const solarArch =
            static_cast<Archetype::CEqObjArchetype const*>(solar->m_Archetype);
        if (solarArch->m_DockingCamera)
            SolarDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
    }
    else if (kind == INotify::SOLAR_GATE_STATE_CHANGED)
    {
        // A sub-code in the first dword of Param -- 0, 2 and 3 (1 does nothing). The "has a
        // jump gate effect" test calls GetTypeBits twice, as retail does.
        int const sub = *static_cast<int const*>(param);
        if (sub == 0)
        {
            // operator new(0xe0) + FUN_00502ba0; a failed allocation stores null.
            SolarDoorSound(this, true);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect == nullptr)
                    m_JumpGateEffect = new (std::nothrow) JumpGateEffect(this);
            }
        }
        else if (sub == 2)
        {
            // FUN_00503380 sets the effect's +0x18 fire flag.
            SolarDoorSound(this, false);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect != nullptr)
                    m_JumpGateEffect->Fire();
            }
        }
        else if (sub == 3)
        {
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect != nullptr)
                    delete m_JumpGateEffect;
                m_JumpGateEffect = nullptr;
            }
        }
    }
    else if (kind == INotify::SHIELD_OFFLINE_STATE_CHANGED)
    {
        // A trade lane ring (TypeBits bit 7) switches its lane (FUN_00516910) when its shield
        // goes offline or back online. No null test on
        // the narrowed object.
        CObject* const obj = m_Object;
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SOLAR);
        if ((simple->m_TypeBits & OBJ_TRADELANE_RING) != 0)
            m_TradeLaneIdle =
                TradeLaneSolarLaneSwitch(this, *static_cast<unsigned char const*>(param));
    }
    CClientEquippedObj::Notify(code, param);
}

void CClientShipGameobj::Create(Archetype::CRootArchetype* arch)
{
    // LAB_00546550
    CreateOpenConnect(this, CObject::CLASS_SHIP, arch);
}

bool CClientShipGameobj::Find(unsigned const& id)
{
    // FUN_005465d0
    return FindAndConnect(this, CObject::CLASS_SHIP, id);
}

void CClientShipGameobj::PostCreateInit()
{
    // FUN_005447b0
    CClientEquippedObj::PostCreateInit();
    m_ShipFlags = (unsigned char)(m_ShipFlags & ~(SHIP_FLAG_HULL_HIT | SHIP_FLAG_SHIELD_HIT));
    SetJumpState(JUMP_STATE_NONE);

    // The ship companion's pilot_mesh (+0x64). No null test on the narrowed CShip.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    AttachPilotMesh(&static_cast<Archetype::CCliShipArchetype const*>(ship->m_Archetype->m_Companion)->m_PilotMesh);

    if (ship->m_OwnerPlayer == GetPlayerConnectionID())
    {
        int const graphID = pub::StateGraph::GetStateGraph("Player", pub::StateGraph::LEADER);
        ship->CreateBehaviorInterface(static_cast<IObjRW*>(this), graphID);
    }

    if (!ship->IsLaunching() && !ship->IsJumping())
        ship->EnableCollisionsR(true);
}

void CClientShipGameobj::AttachPilotMesh(IDString const* pilotMesh)
{
    // FUN_00544380
    if (pilotMesh->IsEmpty())
        return;

    long handle = 0;
    HardpointInfo pilotInfo;
    if (!FindHardpointPS(GetIndex(), "HpPilot", handle, pilotInfo))
        return;

    m_PilotMeshArch = Archetype::GetSimple(pilotMesh->m_ID);
    if (m_PilotMeshArch == nullptr)
        return;
    m_PilotMeshArch->Load();
    m_PilotMeshArch->m_Companion->Load(0);
    long const instance = m_PilotMeshArch->CreateInstance(nullptr);
    if (instance == -1)
        return;
    m_PilotMeshHolder.m_EngineInstance = instance;

    // The result is not tested. Port deviation: retail reads its stack HardpointInfo whether
    // or not the lookup filled it; the port starts it zeroed so a miss reads zeros instead of
    // stale stack.
    HardpointInfo connectInfo = {};
    FindHardpointPS(instance, "HpConnect", handle, connectInfo);

    m_PilotTransform.rotation = pilotInfo.orient;
    m_PilotTransform.translation.x = pilotInfo.position.x - connectInfo.position.x;
    m_PilotTransform.translation.y = pilotInfo.position.y - connectInfo.position.y;
    m_PilotTransform.translation.z = pilotInfo.position.z - connectInfo.position.z;
}

IObjRW* CClientShipGameobj::PickNextTarget(int connectionID)
{
    // FUN_005449f0. ConnectionId is pushed by the caller and never read.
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

    CEScanner* const scanner = static_cast<CEScanner*>(ship->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nearest;

    for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
    {
        // The watched Watchable, back to its IObjRW (minus 8).
        IObjRW* const other =
            static_cast<IObjRW*>(const_cast<CWatchable*>(scanner->m_Scans.m_Entries[i].Target()));
        if (other == nullptr)
            continue;
        bool listed = false;
        if (!ship->IsEnemy(other))
            continue;
        if (other->IsDying())
            continue;
        // A CSimple counts only with TypeBits & 0x7f0000 or when its gameobj is watch-listed.
        CObject const* const otherObj = other->Cobject();
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
        {
            CClientGameobj* const otherGo = ClientObjDB_FindObject(other->GetID(), 0);
            if (otherGo != nullptr)
                listed = otherGo->m_WatchListed != 0;
            if ((static_cast<CSimple const*>(otherObj)->m_TypeBits & OBJ_SHIP_MASK) == 0 && !listed)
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

void CClientShipGameobj::SetTargetWithGuns(IObjRW* target, unsigned short subTarget)
{
    // FUN_00544b90
    static_cast<IObjAffect*>(this)->SetTarget(target, subTarget,
                                               (int)GetPlayerConnectionID());

    // The CShip is narrowed again on each pass and used with no null test. FUN_005351d0 is a
    // direct (non-virtual) call.
    EquipTraverser walk(EQUIP_TYPE_GUN);
    for (;;)
    {
        CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
        CEquip* const gun = ship->m_EquipManager.Traverse(walk);
        if (gun == nullptr)
            break;
        unsigned short const gunID = gun->m_ID;
        CClientEquippedObj::SetGunTarget(&gunID, target, subTarget,
                                    (int)GetPlayerConnectionID());
    }
}

bool CClientShipGameobj::RequestTractor(IObjRW* target)
{
    // FUN_00544c30
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    CEquip* const tractor = ship->m_EquipManager.FindFirst(EQUIP_TYPE_TRACTOR);
    if (tractor == nullptr)
        return false;

    unsigned short const tractorID = tractor->m_ID;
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

// DAT_00613f58 / DAT_00613f5c / DAT_00613f60 (.data, read only by the ship update): the
// "fade the tunnel out" latch (initially set) and the two fade times.
unsigned char g_JumpTunnelFadeOutPending = 1; // DAT_00613f58
float g_JumpTunnelFadeOutTime = 1.5f;          // DAT_00613f5c
float g_JumpTunnelFadeInTime = 1.5f;           // DAT_00613f60

// The three NN voice lines of the atmosphere / corona warning (static-init CreateID entries).
unsigned g_ShipVoiceDangerID = CreateID("danger");                           // DAT_00678b48, LAB_00542990
unsigned g_ShipVoiceEnteringSunCoronaID = CreateID("entering_sun_corona");   // DAT_00678b44, LAB_005429b0
unsigned g_ShipVoiceEnteringAtmosphereID = CreateID("entering_atmosphere");  // DAT_00678b40, LAB_005429d0

void CClientShipGameobj::Update(float dt)
{
    // FUN_00545050
    if (IsDead())
        return;

    // Kept for the whole function with no null test anywhere below.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    // The player's ship follows the DISABLE_COLLIDE option (0x37), latched on first use
    // (DAT_00678b08, guard DAT_00678b0c).
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        static int sDisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
        if (sDisableCollide != GetGameOption(GAME_OPT_DISABLE_COLLIDE))
        {
            sDisableCollide = GetGameOption(GAME_OPT_DISABLE_COLLIDE);
            ship->EnableCollisionsR(sDisableCollide == 0);
        }

        // Port-only, for `option = DISABLE_COLLIDE` of freelancer.ini [Developer]: the latch
        // above (0x005450ad..) acts only on a change after the first update, so a value set at
        // start-up never reaches it. While the option is non-zero, collisions of the player's
        // current ship are switched off whenever they are on. The shield is tested as well:
        // CEShield::Activate_Internal (FUN_0629cad0) switches the collisions of the shield's
        // attachment alone back on when the shield comes online again.
        if (GetGameOption(GAME_OPT_DISABLE_COLLIDE) != 0)
        {
            CEShield const* const shield =
                CEShield::Cast(ship->m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD));
            CObject const* const shieldObject =
                (shield != nullptr && shield->m_Attachment != nullptr)
                    ? shield->m_Attachment->GetPhysicsOwner()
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
                               ? static_cast<CSimple const*>(ownerObject)->m_OwnerPlayer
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
        // The step is clamped to 0.1f (DAT_005d3ee0); a NaN Dt is kept.
        float jumpDt = dt;
        if (dt > 0.1f)
            jumpDt = 0.1f;
        jumpFX->m_Clock = jumpFX->m_Clock + jumpDt;

        // In the tunnel, once, when no more than 1.5 s of JumpOutTunnelTime remain (greater
        // and NaN skip), the screen fades out to white (FUN_004122a0).
        if (g_JumpTunnelFadeOutPending != 0 && m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL &&
            static_cast<double>(jumpFX->m_JumpOutTunnelTime) -
                    static_cast<double>(jumpFX->m_Clock) <=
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
            if (jumpFX->m_JumpOutTime < jumpFX->m_Clock)
                SetJumpState(JUMP_STATE_JUMP_OUT_TUNNEL);
            break;
        case JUMP_STATE_JUMP_OUT_TUNNEL:
            // The screen fades back in from white (FUN_004121d0, starting opaque).
            if (jumpFX->m_JumpOutTunnelTime < jumpFX->m_Clock)
            {
                g_JumpTunnelFadeOutPending = 1;
                SetJumpState(JUMP_STATE_JUMP_IN_TUNNEL);
                float const white[3] = {1.0f, 1.0f, 1.0f};
                FadeInColoured(white, g_JumpTunnelFadeInTime, true);
            }
            break;
        case JUMP_STATE_JUMP_IN_TUNNEL:
            // Only once the jump in was ordered.
            if (jumpFX->m_JumpInTunnelTime < jumpFX->m_Clock && m_JumpInReady != 0)
                SetJumpState(JUMP_STATE_JUMP_IN);
            break;
        case JUMP_STATE_JUMP_IN:
            if (jumpFX->m_JumpInTime < jumpFX->m_Clock)
                SetJumpState(JUMP_STATE_ARRIVED);
            break;
        case JUMP_STATE_ARRIVED:
            if (jumpFX->m_Clock > 1.0f)
                SetJumpState(JUMP_STATE_NONE);
            break;
        default:
            break;
        }

        // The effect, when it survived the switch (state 0 frees it), gets the same clamped
        // step (FUN_00503cd0).
        if (m_JumpEffect != nullptr)
            m_JumpEffect->Update(jumpDt);
    }

    // The object is not narrowed here.
    bool const collides = PhySys::GetCollisionState(m_Object);
    // The CSolar the ship is inside (CShip::update keeps it at +0x218); its type bits: 2
    // planet, 4 sun.
    CSolar* const atmosphere = ship->GetAtmosphereSolar();

    // The FUN_00503330 alive test, inlined here.
    if (CreateEffectCompanionAlive(m_AtmosphereBurnCompanion) != 0)
    {
        // It leaves the effect list once the ship stops colliding, leaves the atmosphere or is
        // landing (+0x18c bit 3).
        if (!collides || atmosphere == nullptr || (m_ShipFlags & SHIP_FLAG_LANDING) != 0)
            m_EffectList.Remove(reinterpret_cast<EffectCompanion*>(m_AtmosphereBurnCompanion));
    }
    else if (collides && atmosphere != nullptr && (m_ShipFlags & SHIP_FLAG_LANDING) == 0)
    {
        IDString burnEffect;
        burnEffect.m_ID = CreateID("atmosphere_burn");
        Transform local;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                local.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        local.translation = {0.0f, 0.0f, 0.0f};
        int const index = (int)GetIndex();
        if (!burnEffect.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&burnEffect.m_ID), this, index, &local,
                                   reinterpret_cast<EffectCompanion*>(m_AtmosphereBurnCompanion));

        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            unsigned const typeBits = atmosphere->m_TypeBits;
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

    // The thruster sound (class CliThrusterSound, vtable 005ddbfc; ClientSoundArch.cpp) is
    // created the first time the CShip carries a thruster; a failed allocation stores null.
    if (m_ThrusterSound == nullptr && ship->m_EquipManager.FindFirst(EQUIP_TYPE_THRUSTER) != nullptr)
        m_ThrusterSound = CreateClientThrusterSound(this);
    if (m_ThrusterSound != nullptr)
        TickClientThrusterSound(m_ThrusterSound, dt);

    if (m_FireFailedCooldown > 0.0f)
        m_FireFailedCooldown = m_FireFailedCooldown - dt;
}

void CClientShipGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    // LAB_00546480. Only the player's ship in the tunnel (jump states 2 / 3) lights itself.
    if ((m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL) &&
        this == GetPlayerObjRW())
    {
        EngineLightClearRegisteredList(); // FUN_004101e0
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        // The jump_ambient bytes into D3DRS_AMBIENT.
        if (effect->m_Ambient != nullptr)
            EngineLightSetAmbientRGBBytes(effect->m_Ambient);
        if (effect->m_Tunnel == nullptr)
            return;
        Vector pos = GetPosition();
        CGameLight* const light = effect->m_Tunnel->m_Light;
        if (light == nullptr)
            return;
        light->SetPosition(&pos);
        CEngineLight* const lights[1] = {light};
        EngineLightApplyList(lights, 1, camera, &pos.x);
        return;
    }
    CClientGameobj::UpdateDrawLighting(camera);
}

namespace
{
    // FUN_005462d0 -- QI DALib::g_Engine for IFLAppearance into a smart-pointer local (EH frame
    // LAB_005c0f38), then Slot4 (+0x10).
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

    // FUN_00546380 -- the same QI around Slot6 (+0x18).
    void SetAppearanceDirectionalLight(float const* first, float const* second)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLight(first, second);
        if (ifl != nullptr)
            ifl->Release();
    }

    // FUN_00546400 -- the same around Slot7 (+0x1c).
    void SetAppearanceDirectionalLightEnabled(unsigned char flag)
    {
        IFLAppearance* ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) >= 0)
            ifl->SetDirectionalLightEnabled(flag);
        if (ifl != nullptr)
            ifl->Release();
    }
}

unsigned* CClientShipGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // LAB_00546050 -- the ship draw. From the cockpit camera the player's own ship is not
    // drawn.
    if (IsFirstPersonCameraCurrent() && GetPlayerObjRW() == this)
    {
        *outLOD = 0xffff0000;
        return outLOD;
    }

    // The pilot mesh. Retail tests the signed high word against 2 and then 1.
    unsigned short const lodLow = (unsigned short)(cachedLOD & 0xffff);
    short const lodHigh = (short)(cachedLOD >> 16);
    if (GetGameOption(GAME_OPT_SHIPS) > 0 && lodLow >= 3 && lodHigh < 2 && lodHigh < 1 &&
        m_PilotMeshHolder.HasInstance())
    {
        // A cloaking ship passes its appearance value on to the pilot. No null test on the
        // narrowed object.
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (eqObj->m_CloakPercent > 0.0f)
        {
            GetAppearanceOverrideMaterial(3, &extra);
            // Retail leaves this local unwritten when the QI fails; zeroed here.
            void* value = nullptr;
            GetAppearanceInstanceValue((int)GetIndex(), &value);
            SetAppearanceInstanceValue(m_PilotMeshHolder.m_EngineInstance, value);
        }

        UpdateDrawLighting(camera);
        // ship.cpp's 3DMathEngine is DAT_00678b68.
        Transform const& shipXform = reinterpret_cast<Transform const&>(GetOrientation());
        Transform pilotXform;
        GetShipMathEngine()->MulTransform(pilotXform, shipXform,
                                          m_PilotTransform);
        Transform copy;
        CopyTransform12(&copy, &pilotXform);
        m_PilotMeshHolder.SetMatrix(&copy);
        DALib::g_Renderer->RenderInstance(camera, m_PilotMeshHolder.m_EngineInstance, 1.0f, DRAW_PICK_SWITCH, nullptr, extra);
    }

    SetAppearanceDirectionalLightEnabled(0);

    // With a star (FUN_0050c620's first node), the unit direction from the star to this ship
    // is the appearance's directional light; the reciprocal length is stored as a float.
    StarSphereList* const stars = GetStarSphereList();
    if (stars != nullptr && stars->count != 0 && stars->sentinel->next->sphere != nullptr)
    {
        Vector starPos;
        stars->sentinel->next->sphere->GetOwnerPosition(&starPos);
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

void CClientShipGameobj::ApplyDamageList(DamageList const& damage)
{
    // LAB_00545f50. Damage of cause 6 on the player's ship drops cruise. No null test on the
    // narrowed object.
    if (damage.m_Cause == DamageCause::CRUISE_DISRUPTER && this == GetPlayerObjRW())
    {
        static_cast<IObjAffect*>(this)->ToggleCruise(false, true,
                                                (int)GetPlayerConnectionID());
        IBehaviorManager* const behavior =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->GetBehaviorInterface();
        if (behavior != nullptr)
            behavior->UpdateCurrentBehaviorCruise(false);
    }

    CClientEquippedObj::ApplyDamageList(damage);

    // The player's ship below 0.2f health (DAT_005dfb40) queues "hull_breach_imminent" once,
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
        if (m_HullBreachWarned == 0 && !damage.m_Destroyed)
        {
            m_HullBreachWarned = 1;
            NNVoiceEnqueue(g_ShipVoiceHullBreachID, 0);
        }
    }

    StarSysNoteDamage(this, &damage); // FUN_00553250
}

void CClientShipGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // LAB_00545e90
    CClientEquippedObj::OnSurfaceCollisionHit(contact, b, other, d);
    // The player's damage-indicator arrow towards the contact point.
    if (this != GetPlayerObjRW())
        return;
    CHUD_DamageIndicator* const indicator = GetHUDDamageIndicator();
    if (indicator == nullptr)
        return;
    indicator->FlashFromPosition(&contact->point);
}

void CClientShipGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_00545ed0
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
    GetHUDDamageIndicator()->FlashAlongRay(&a->point, &velocity);
}

void CClientShipGameobj::Explode(Vector const* pos)
{
    // LAB_00545d80. Retail inlines the companion's stop and release here.
    CliEffectCompanionArmStop(reinterpret_cast<EffectCompanion*>(m_AtmosphereBurnCompanion));
    reinterpret_cast<EffectCompanion*>(m_AtmosphereBurnCompanion)->Clear();
    CClientEquippedObj::Explode(pos);
}

void CClientShipGameobj::UpdateNebula(float dt)
{
    // LAB_005455b0 -- the lazy nebula lookup.
    m_NebulaUpdateTimer += dt;

    // In the tunnel: no nebula, no factor.
    if (m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL || m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL)
    {
        m_CurrentNebula = nullptr;
        m_NebulaFogFactor = 0.0f;
        return;
    }

    // The refresh period: 1.0 for other ships; for the player's ship 0.1 while the fog factor
    // (+0x3c, a float) is strictly between 0.0 and 1.0, else 0.5.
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

    // FUN_005553b0 with the previous nebula as the hint.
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

bool CClientShipGameobj::LightFuse(unsigned sourceID, IDString const* fuseID,
                                 unsigned short subObjID, float atT, float lifetime)
{
    // FUN_00545a90
    bool const lit = CClientEquippedObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID->m_ID != g_DeathCommFuse.m_ID)
        return lit;

    // No null test on the narrowed ship.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);

    // The formation followers (+0x1d4): a follower that is the player's ship hears event 7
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
        event.type = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.data = &selfID;
        behavior->OnEvent(&event);
    }

    // The same over the follow followers (+0x1f8).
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
        event.type = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        event.data = &selfID;
        behavior->OnEvent(&event);
    }

    // The player drops this ship as its target.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    if (player == nullptr)
        return lit;
    CObject* const playerObj = player->m_Object;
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

unsigned char CClientShipGameobj::HandleEquipMsg(CliEquipFirePacket const* packet)
{
    // FUN_00544d70 -- ported as CClientEquippedObj::ShipHandleEquipUpdate (below).
    return ShipHandleEquipUpdate(packet);
}

void CClientEquippedObj::ShipPreprocessEquipUpdate(CliEquipFirePacket* packet)
{
    // FUN_00544e70. Ops 0x1a / 0x1b -> 0x19 + the next launcher. `this`, its +0xc face and the
    // object are tested; the packet is not. Retail's Op == 1 test (byte +0x25 AND 0x700 ==
    // 0x200) can never be true, so it is not ported.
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

    if (packet->op == USER_NEXT_ITEM)
    {
        packet->op = USER_ACTIVATE_ITEM;
        EquipTraverser trav(LAUNCHER_MASK);
        EquipManager* mgr = &ship->m_EquipManager;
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
            hp = next->m_ID;
        // +0x14 = 3, the id zero-extended into the +0x10 dword.
        packet->activateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
        packet->hardpointID = hp;
        packet->hardpointIDHigh = 0;
        return;
    }

    if (packet->op != USER_PREV_ITEM)
        return;

    packet->op = USER_ACTIVATE_ITEM;
    EquipTraverser trav(LAUNCHER_MASK);
    EquipManager* mgr = &ship->m_EquipManager;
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
        hp = next->m_ID;
    // +0x14 = 3, the id zero-extended into the +0x10 dword.
    packet->activateSubOp = ACTIVATE_SUB_OP_EXCLUSIVE;
    packet->hardpointID = hp;
    packet->hardpointIDHigh = 0;
}

void CClientEquippedObj::ShipLeadAimFire()
{
    // FUN_00544880. Nothing is null-tested except the CShip narrowing's own chain, whose result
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

    // get_tgt_lead_fire_pos on the CShip narrowing, untested.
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
        // DAT_005dd55c.
        dirX = static_cast<float>(static_cast<double>(dirX) * static_cast<double>(1e10f));
        dirY = static_cast<float>(static_cast<double>(dirY) * static_cast<double>(1e10f));
        dirZ = static_cast<float>(static_cast<double>(dirZ) * static_cast<double>(1e10f));
    }

    // Fire everything (Host+4 slot 0x34, no hardpoints) at dir + position.
    Vector const& pos = inspect->GetPosition();
    Vector aim;
    aim.z = static_cast<float>(static_cast<double>(dirZ) + pos.z);
    aim.y = static_cast<float>(static_cast<double>(dirY) + pos.y);
    aim.x = static_cast<float>(static_cast<double>(dirX) + pos.x);
    int const playerID = (int)GetPlayerConnectionID();
    CliShipFireWeapons(static_cast<IObjAffect*>(this), nullptr, 0, &aim, playerID);
}

unsigned char CClientEquippedObj::ShipHandleEquipUpdate(CliEquipFirePacket const* packet)
{
    // FUN_00544d70. Neither `this` nor the packet is tested.
    if (ShouldSkipLocalServerTick())
        return 1;

    CliEquipFirePacket local = *packet;
    ShipPreprocessEquipUpdate(&local);
    unsigned char const handled = CClientEquippedObj::HandleEquipMsg(&local);
    if (handled != 0)
        return 1;

    if (local.op == USER_SET_TARGET)
    {
        // +0x14 = sub id.
        unsigned const targetID = local.objectID;
        unsigned short const subID = (unsigned short)local.activateSubOp;
        CClientGameobj* targetGo = ClientObjDB_FindObject(targetID, 0);
        if (targetGo != nullptr)
        {
            IObjRW* targetRw = static_cast<IObjRW*>(targetGo);
            int const playerID = (int)GetPlayerConnectionID();

            // Host+4 vt+0x48 = LAB_005468e0 (CShip set_target + net).
            CliShipSetTarget(static_cast<IObjAffect*>(this), targetRw, subID, playerID);

            // Every gun gets the target too; each pass re-narrows the object (class & 0x503)
            // and walks its manager with no test of the result.
            EquipTraverser trav(EQUIP_TYPE_GUN);
            while (true)
            {
                CObject* const obj = m_Object;
                CEqObj* const ship = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                CEquip* const equip = ship->m_EquipManager.Traverse(trav);
                if (equip == nullptr)
                    break;
                unsigned short hpID = equip->m_ID;
                CliEquippedObjSetGunTarget(static_cast<IObjAffect*>(this), &hpID, targetRw, subID, playerID);
            }
        }
    }
    else if (local.op == USER_FIRE_FORWARD)
    {
        ShipLeadAimFire();
    }
    return 1;
}

void CClientShipGameobj::PlayFireFailedSound()
{
    // LAB_00545cc0 -- the "fire failed" beep. A cooldown above zero (or unordered) returns.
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
            // FUN_00428680 creates the source.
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

int CClientShipGameobj::SetThrottle(float throttle)
{
    // LAB_00546640: CShip::set_throttle on the object narrowed by 0x503, no null test.
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetThrottle(throttle);
    return 0;
}

int CClientShipGameobj::SetAxisThrottle(Vector const& axisThrottle)
{
    // LAB_00546680: the CShip's steering (+0x230).
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetAxisThrottle(axisThrottle);
    return 0;
}

int CClientShipGameobj::SetNudgeVec(Vector const& nudgeVec)
{
    // LAB_005466c0
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetNudgeVec(nudgeVec);
    return 0;
}

int CClientShipGameobj::SetStrafeDir(StrafeDir dir)
{
    // LAB_00546700 (IObjAffect slot 3). No null test on the narrowed object.
    if (ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->GetStrafeDir() == dir)
        return 0;

    // An inactive engine is switched on first.
    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE);
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short engineID = engine->m_ID;
        static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true,
                                                (int)GetPlayerConnectionID());
    }

    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetStrafeDir(dir);
    return 0;
}

int CClientShipGameobj::SetFormationLeader(IObjRW* leader)
{
    // LAB_00547140: the CShip's +0x1b8 BaseWatcher (BaseWatcher::set is the inlined compare +
    // set_pointer).
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->SetFormationLeader(leader);
    return 0;
}

int CClientShipGameobj::SetFormationOffset(Vector const& offset)
{
    // LAB_005470f0
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetFormationOffset(offset);
    return 0;
}

int CClientShipGameobj::AddFormationFollower(IObjRW* follower)
{
    // LAB_00547190
    return (int)(
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AddFormationFollower(follower));
}

int CClientShipGameobj::RemoveFormationFollower(IObjRW* follower)
{
    // LAB_005471c0
    return (int)(
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->RemoveFormationFollower(follower));
}

int CClientShipGameobj::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    // FUN_005467e0 (IObjAffect slot 14) -- cargo jettison. From this client the request goes
    // to the server.
    if (sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID())
    {
        JettisonCargoInfo info;
        info.objectID = GetID();
        info.itemID = equipID;
        info.count = (unsigned int)count;
        LocalServer()->JettisonCargo(GetPlayerConnectionID(), info);
        return 0;
    }

    // From the server: remove the cargo, open the bay and schedule one more close (FADD order
    // kept).
    CEquip* const equip =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->m_EquipManager.FindByID(equipID);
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

int CClientShipGameobj::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    // LAB_005468e0 -- ported as CliShipSetTarget (CliLauncher.cpp).
    return CliShipSetTarget(this, target, subTarget, sourceClient);
}

int CClientShipGameobj::ToggleCruise(bool engage, bool arg2, int sourceClient)
{
    // LAB_00546a10 (IObjAffect slot 20) -- cruise.
    bool const local =
        sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return -5;

    CEEngine* const engine = CEEngine::Cast(
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
        return -2;

    // Engaging from this client first stops the thrusters.
    if (engine->m_CruiseActive != (unsigned char)engage)
    {
        changed = true;
        if (engage && local)
            static_cast<IObjAffect*>(this)->ToggleThrusters(false,
                                                    (int)GetPlayerConnectionID());
        engine->EngageCruise(engage, arg2);
    }

    if (!changed || !local)
        return 0;

    ActivateCruiseInfo info;
    info.objectID = GetID();
    info.disruptCruise = (unsigned char)arg2;
    info.activate = engage;
    LocalServer()->ActivateCruise(GetPlayerConnectionID(), info);
    return 0;
}

int CClientShipGameobj::ToggleThrusters(bool activate, int sourceClient)
{
    // LAB_00546b50 (IObjAffect slot 21) -- the thrusters.
    bool const local =
        sourceClient == -1 || (unsigned)sourceClient == GetPlayerConnectionID();
    bool changed = false;
    if (SinglePlayer() && !local)
        return -5;

    // The engine is not cast here.
    CEquip* const engine =
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE);
    if (engine == nullptr)
        return -5;
    unsigned char const cruise = static_cast<CEEngine*>(engine)->m_CruiseActive;
    bool const engineActive = engine->IsActive();
    if (local)
    {
        if (activate && cruise != 0)
            return -5;
        if (activate && !engineActive)
        {
            unsigned short engineID = engine->m_ID;
            static_cast<IObjAffect*>(this)->ToggleItem(&engineID, true, sourceClient);
        }
    }

    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    for (;;)
    {
        CEquip* const thruster =
            ObjectCast<CEqObj>(m_Object, CObject::CLASS_SHIP)->m_EquipManager.Traverse(walk);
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
    info.objectID = GetID();
    info.activate = activate;
    LocalServer()->ActivateThrusters(GetPlayerConnectionID(), info);
    return 0;
}

int CClientShipGameobj::RequestEvent(int requestType, unsigned const* targetID,
                                unsigned const* secondID, int flag, CRequestCB* callback)
{
    // LAB_00546df0. get_id is called after both ids are read.
    m_PendingRequestCB = callback;
    unsigned const second = *secondID;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    LocalServer()->RequestEvent(requestType, selfID, target, second,
                                (unsigned long)flag, GetPlayerConnectionID());
    return 0;
}

int CClientShipGameobj::RequestCancel(int requestType, unsigned const* targetID, int arg3)
{
    // LAB_00546e40
    m_PendingRequestCB = nullptr;
    unsigned const target = *targetID;
    unsigned const selfID = GetID();
    LocalServer()->RequestCancel(requestType, selfID, target, (unsigned long)arg3,
                                 GetPlayerConnectionID());
    return 0;
}

int CClientShipGameobj::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                                     bool fastExit, float speed)
{
    // LAB_00546e90 (IObjAffect slot 25). Only the exit ring is tested.
    if (exitRing == nullptr)
        return -4;

    // No null test on the narrowed CShip.
    IObjRW* const self = static_cast<IObjRW*>(this);
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    if (ship->GoTradelane(entranceRing, exitRing, self, fastExit, speed) != 0)
        return -5;

    // The ids are read in this order.
    GoTradelaneInfo info;
    info.objectID = self->GetID();
    info.tradelaneRing1 = entranceRing->GetID();
    info.tradelaneRing2 = exitRing->GetID();
    info.midLane = fastExit;
    LocalServer()->GoTradelane(GetPlayerConnectionID(), info);

    // FUN_00515890's result is not used.
    CClientGameobj* const entranceGo = ClientObjDB_FindObject(entranceRing->GetID(), (int)ClientGameobjKind::SOLAR);
    CClientGameobj* const exitGo = ClientObjDB_FindObject(exitRing->GetID(), (int)ClientGameobjKind::SOLAR);
    TradeLaneShipGoHandler(this, entranceGo, exitGo);
    return 0;
}

int CClientShipGameobj::StopTradelane()
{
    // LAB_00546f80 (IObjAffect slot 26). No null test on the narrowed CShip.
    CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
    ship->StopTradelane();

    // The ship's own behavior manager (not null-tested) hears event 4 -- the same block the
    // server's NotifyStopTradelane builds.
    IBehaviorManager* const behavior = static_cast<CEqObj*>(ship)->GetBehaviorInterface();
    BehaviorTradelaneEvent block;
    block.enteringLane = 0;
    block.exitRequested = 0;
    block.fastExit = 0;
    block.speed = 0.0f;
    block.Field_0x08 = 0;
    block.shipID = GetID();
    block.entranceID = ship->GetTradelaneEntranceRing();
    block.exitID = 0;
    BehaviorManagerEvent event;
    event.type = BehaviorManagerEvent::EVENT_TRADELANE;
    event.data = &block;
    behavior->OnEvent(&event);

    // Evaluated exit ring first, then entrance, then the id.
    unsigned const exitID = ship->GetTradelaneExitRing();
    unsigned const entranceID = ship->GetTradelaneEntranceRing();
    unsigned const selfID = GetID();
    LocalServer()->StopTradelane(GetPlayerConnectionID(), selfID, entranceID, exitID);

    TradeLaneShipStop(this); // FUN_00515e20
    return 0;
}

int CClientShipGameobj::Slot6C(int argA, int argB)
{
    // FUN_00547250 (IObjAffect slot 27; ArgB is not read). The player's ship only: the voice
    // line for ArgA.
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

void CClientShipGameobj::RequestReturned(int result, int code, int extra)
{
    // FUN_00546d00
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

int CClientShipGameobj::LaunchComplete(unsigned baseObjID)
{
    // LAB_005471f0: IServer::LaunchComplete.
    unsigned const selfID = GetID();
    LocalServer()->LaunchComplete(baseObjID, selfID);
    return 0;
}

int CClientShipGameobj::JumpInComplete(unsigned systemID)
{
    // LAB_00547220: IServer::JumpInComplete.
    unsigned const selfID = GetID();
    LocalServer()->JumpInComplete(systemID, selfID);
    return 0;
}

void CClientShipGameobj::RequestLand(CClientGameobj* dockGo, unsigned const* baseID)
{
    // FUN_00543b40
    m_ShipFlags |= SHIP_FLAG_LANDING;

    if (dockGo != nullptr)
    {
        // Action_Land (FUN_00542b70) with the dock's object narrowed to a CEqObj (null
        // otherwise).
        CObject* const dockObject = dockGo->m_Object;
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
        // 'A' hardpoint (get_hardpoint returns 0 on success). A failed lookup leaves the camera
        // alone.
        if (!IsDockingCameraCurrent())
        {
            Transform csys;
            csys.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            csys.translation = {0.0f, 0.0f, 0.0f};
            char hardpointName[0x40];
            sprintf(hardpointName, "%s%c", "HPDockCam", 'A');
            if (dockGo->GetHardpoint(hardpointName, &csys.translation, &csys.rotation) == 0)
            {
                CloseRearAndTurretViewsForDocking();
                SetDockingCameraTransform(&csys);
            }
        }

        // Always: the docking camera's fade over DAT_005dfb34 seconds.
        BeginDockingCameraSequence(3.0f);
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
    // Any other ship: slot 87 with true.
    MarkForRemoval(true);
}

void CClientGameobj::SetOwnerPlayer(unsigned playerID)
{
    // FUN_005397f0: no null test on the narrowed object.
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetOwnerPlayer(playerID);
}

void CClientShipGameobj::SetJumpState(int state)
{
    // FUN_005437d0. The player test is made afresh at every use, as retail does. No null test
    // on the narrowed CShip anywhere.
    switch (state)
    {
    case JUMP_STATE_NONE:
    {
        if (m_JumpEffect != nullptr)
        {
            delete m_JumpEffect;
            m_JumpEffect = nullptr;
        }
        // Leaving state 5 on the player's ship.
        if (m_JumpState == JUMP_STATE_ARRIVED &&
            static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetControlExclusion(0);
            g_NNScreenUp = false; // DAT_0067dcc8
        }
        break;
    }
    case JUMP_STATE_JUMP_OUT:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->StartJumpOut(); // FUN_00503ea0
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            RequestSpaceCameraMode("player");
        // Control exclusion 7 (after a 0 when 7 is already set).
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            CShip* const ship = ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP);
            if (ship->IsControlExcluded(7))
                ship->SetControlExclusion(0);
            ship->SetControlExclusion(7);
            g_NNScreenUp = true; // DAT_0067dcc8
        }
        // Every ship drops its target.
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        break;
    }
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    {
        if (m_JumpEffect != nullptr)
            m_JumpEffect->EnterTunnel(); // FUN_00504210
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
        ship->SetJumpedOut(true);               // +0x214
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
        // Retail first calls the effect's hook, which the linker folded into an empty function
        // (0x00401e90) -- nothing to do. The destination system (+0xa4) becomes the pending
        // jump system (FUN_00548ed0).
        if (m_JumpEffect != nullptr)
        {
            unsigned const destSystem = m_JumpEffect->m_DestSystem;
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
                float const speed = effect->m_JumpInTime;
                ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)
                    ->JumpIn(static_cast<IObjRW*>(this), effect->m_JumpInPosition,
                              effect->m_JumpInOrientation, speed);
                m_JumpEffect->StartJumpIn();
            }
            else
            {
                ObjectCast<CObject>(m_Object, CObject::CLASS_SHIP)
                    ->BeamObject(effect->m_JumpInPosition, effect->m_JumpInOrientation, false);
            }
        }
        ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->SetTarget(nullptr);
        m_JumpInReady = 0;
        break;
    }
    case JUMP_STATE_ARRIVED:
    {
        // FUN_00504640 with no null test; the player's character gets the arrival caption
        // (FUN_0045b310).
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
        m_JumpEffect->m_Clock = 0.0f;
    m_JumpState = state;
}

void CClientShipGameobj::BeginJumpOut(CClientGameobj* gate)
{
    // FUN_00543530
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    // operator new(0xdc) + FUN_00503440; null on a failed new.
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this, static_cast<CClientSolarGameobj*>(gate));

    unsigned gateType = 0;
    if (gate != nullptr)
        gate->GetType(gateType);

    SetJumpState(JUMP_STATE_JUMP_OUT);

    // CAction_JumpOut (FUN_00542f10); the effect is not null-tested.
    m_Actions.Add(new CAction_JumpOut(this, m_JumpEffect->m_JumpOutTime,
                                   gateType));
}

void CClientShipGameobj::BeginJumpIn(Vector const* pos, Matrix const* orient)
{
    // FUN_00543630
    m_JumpInReady = 1;

    // The player's ship: its effect takes the exit frame and the active camera's cut flag is
    // raised (FUN_0054bd50). Retail writes through the effect with no test (FUN_00543630); a
    // switch-in through a gate that no jump out started has none, and the port then leaves the
    // ship alone.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        JumpShipEffect* const effect = m_JumpEffect;
        if (effect == nullptr)
            return;
        effect->m_JumpInPosition = *pos;
        effect->m_JumpInOrientation = *orient;
        RaiseActiveSpaceCameraCut();
        return;
    }

    // Any other ship gets a fresh no-gate effect (FUN_005038c0; not null-tested).
    if (m_JumpEffect != nullptr)
    {
        delete m_JumpEffect;
        m_JumpEffect = nullptr;
    }
    m_JumpEffect = new (std::nothrow) JumpShipEffect(this);
    JumpShipEffect* const effect = m_JumpEffect;
    effect->m_JumpInPosition = *pos;
    effect->m_JumpInOrientation = *orient;
    SetJumpState(JUMP_STATE_JUMP_IN);
}

void CClientShipGameobj::RequestSystemSwitch(CClientGameobj* gate)
{
    // FUN_00543750: no null test on the narrowed gate.
    CSolar const* const solar = ObjectCast<CSolar>(gate->m_Object, CObject::CLASS_SOLAR);
    unsigned const destSystem = solar->m_DestSystem;
    SetPendingJumpSystem(&destSystem, false);
}

void CClientShipGameobj::AirlockIn(Vector const& pos, Matrix const& orient)
{
    // FUN_005437a0: no null test on the narrowed object.
    ObjectCast<CShip>(m_Object, CObject::CLASS_SHIP)->AirlockIn(pos, orient);
}

// The launch camera's Csys: the orientation followed directly by the position --
// FUN_0054bb90's twelve floats.
static_assert(offsetof(Transform, translation) == 0x24, "Csys12: position after 3x3");
static_assert(sizeof(Transform) == 0x30, "Csys12: twelve floats");

void CClientShipGameobj::LaunchFromDock(CClientGameobj* dockGo, int launchIndex)
{
    // FUN_00543d50
    if (GetID() != GetPlayerCharacterID())
        return;

    CEqObj* dockEqObj = nullptr;
    if (dockGo != nullptr)
    {
        CObject* const dockObj = dockGo->m_Object;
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

    // Initialised once, before the first lookup. Both get_hardpoint calls write into the same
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
        SetDockingCameraTransform(&csys);
    }
    else
    {
        RequestSpaceCameraMode("player");
    }
}

void CloseRearAndTurretViewsForDocking()
{
    // FUN_00549e30. DAT_00674aa0 is read twice with no null test; each byte is compared with 1.
    if (GetHUDStatus()->m_RearView == 1)
        HUDPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
    if (GetHUDStatus()->m_TurretView == 1)
        HUDPostCommand(USER_AUTO_TURRET, 0);
}
