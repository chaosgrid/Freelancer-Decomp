// The ship game object (FClientShipGameobj): jump, dock and tradelane states, thrust and damage
// effects, voice messages, appearance lights, and the effect creation helpers they share.
//
// The class is declared in client_gameobj.h; the base classes are in client_gameobj.cpp and
// client_equipped_obj.cpp.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#include "Space/client_gameobj.h"

#include "Space/client_gameobj_internal.h"

#include "DALib.h"
#include "Space/Effects/cli_launcher.h"   // CliEffectListClear / FCliEquipFirePacket / fire-host ports
#include "Common/client_cliobj.h"       // Archetype::CliShipBayDoorSound (CliShip +0x58 / +0x5c)
#include "Space/client_debris.h"       // FindDebrisArch / CreateDebrisGameobjForObject (FUN_00533d10)
#include "Space/Effects/client_equip_fx.h"     // FClientGameobj::RebuildEquipFx / FClientGameobj::ClearEquipFx
#include "Space/Effects/client_explosion.h"    // Action_Explode (FUN_005361e0)
#include "Space/Effects/client_fuse.h"         // FFuseBurnNode
#include "Space/client_objdb.h"        // GetClientObjDb (DAT_00678a2c)
#include "common_csys.h"         // Transform (the launch camera's Csys)
#include "common_id.h"           // CreateID
#include "common_ini.h"          // INI_Reader (Solar ReadIni, FUN_005485c0)
#include "common_newchar.h"      // pub::StateGraph::get_state_graph
#include "server_pub.h"       // IServer (DAT_0067ecd0)
#include "server_cobject.h"      // DestroyType
#include "common_misc.h"         // SinglePlayer, GetFileSysPath (Common exports)
#include "dacom.h"               // FDUMP
#include "common_goods.h"        // FindHardpoint_PS / HardpointInfo
#include "common_physys.h"       // Collision::CalcCollisionDamage
#include "Space/Effects/effect_type_info.h"    // EffectTypeWithinPerf (FUN_004fd570)
#include "engine/engbase.h"
#include "Common/Graphics/fade_to_black.h"       // SetFadeImmediate (FUN_00412070)
#include "Common/Graphics/engine_light.h"        // FGameLight, EngineLight setters (FUN_00544230)
#include "Core/game_options.h"        // GetGameOption (FUN_005792b0)
#include "Core/globals.h"             // G_RenderSurfaceWidth (DAT_00610850)
#include "Common/Audio/sound_arch.h"     // LookupClientSoundArch (FUN_0042ae40), Source3D factory
#include "NeuroNet/nn_messaging.h"        // NnVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/nn_modal.h"            // G_bNnScreenUp (DAT_0067dcc8), NnArrivalTextShow (FUN_0045b310)
#include "Interface/event_handler.h" // HudPostCommand (FUN_005763b0)
#include "Space/HUD/hud_damage_indicator.h" // GetHudDamageIndicator (DAT_00674a10), FUN_004d6d40 / 004d6cd0
#include "Space/HUD/hud_status_core.h"     // GetHudStatus (DAT_00674aa0)
#include "Space/Effects/jump_effect.h"         // FJumpShipEffect (Ship +0x188, dtor FUN_00503a80)
#include "Space/Effects/gate_tunnel.h"         // FGateTunnel::Light (+0x2a8, Ship slot 97 LAB_00546480)
#include "Common/Graphics/part_cache.h"          // CopyTransform12 (FUN_00406880)
#include "render/IFLAppearance.h" // FUN_005462d0 / 00546380 / 00546400
#include "Space/HUD/hud_waypoint.h"        // GetHudWaypoint (DAT_00674bc8), FUN_004f4d20 / 004f4ca0
#include "Common/mouse.h"       // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "NeuroNet/Controls/nn_ui_pulse.h"         // G_NnPaletteViolet (DAT_00679b80)
#include "Interface/win3d_engine_submit.h" // FUN_00433f40 / FUN_00434630 (Solar waypoint marker)
#include "Space/client_land_action.h"  // Action_Land (FUN_00542b70)
#include "Space/Effects/particle_effect.h"     // FParticleEffect, FParticleEffect::Kill / Release
#include "Space/player_behavior.h"     // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"        // GetPlayerCharacterId (DAT_00673378), GetPlayerConnectionId
#include "render/rendcomp.h"     // IRenderer2 (Guided slot 112's extents / centre)
#include "Network/server_connect.h"      // GetLocalServerInterface (DAT_0067ecd0)
#include "soundmanager.h"        // ISoundSource
#include "Space/Cameras/space_camera.h"        // SetDockingCameraTransform / RequestSpaceCameraMode
#include "Space/space_scene_obj_draw.h" // FClientGameobj::PickLod (FUN_00539820)
#include "Space/space_app.h"         // SetPendingLandBase (FUN_00548ef0)
#include "Space/Environment/star_sphere.h"         // FStarSphere (Solar +0xe4)
#include "Space/Environment/star_sys.h"            // StarSysSuppressPlayerCollisions, GetAttitudeClass
#include "Space/Environment/texture_panels.h"      // TexturePanelsCreate / Load (Solar "ring", FUN_005485c0)
#include "Space/Effects/tradelane_fx.h"        // TradeLaneShipGoHandler (the LAB_00546e90 tail)
#include "Common/Graphics/vis_effect_arch.h"     // FindEffectArch / FEffectArch::AddRef / FEffectArch::Release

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
    char const kShipSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\ship.cpp";
}

// ===========================================================================
// Ship
// ===========================================================================

FClientShipGameobj::FClientShipGameobj()
    : FClientEquippedObj(EClientGameobjKind::Ship)
{
    // FUN_00543380, members in store order.
    BayCloseTimer = 0;
    BayCloseCount = 0;
    PendingRequestCB = nullptr;
    ThrusterSound = nullptr;
    AtmosphereBurnCompanion[0] = nullptr;
    AtmosphereBurnCompanion[1] = nullptr;
    AtmosphereBurnCompanion[2] = nullptr;
    AtmosphereBurnCompanion[3] = nullptr;
    PilotMeshArch = nullptr;
    PilotMeshHolder.Construct();                                         // FUN_00420d40
    PilotTransform.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    PilotTransform.Translation.x = 0.0f;
    PilotTransform.Translation.y = 0.0f;
    PilotTransform.Translation.z = 0.0f;
    FireFailedSoundArch = nullptr;
    FireFailedSound = nullptr;
    FireFailedCooldown = 0;
    bHullBreachWarned = 0;
    bJumpInReady = 0;
    TradeLaneRing = 0;
    int CompanionSlot = 0;
    for (CompanionSlot = 0; CompanionSlot < 4; ++CompanionSlot)
        TradeLaneShipCompanion[CompanionSlot] = nullptr;
    for (CompanionSlot = 0; CompanionSlot < 4; ++CompanionSlot)
        TradeLaneTunnelCompanion[CompanionSlot] = nullptr;
    TradeLaneFlags = 0;
    // Retail clears bits 0..1 and then stores 0 over the whole dword.
    ShipFlags = static_cast<unsigned char>(ShipFlags & ~(kShipFlagHullHit | kShipFlagShieldHit));
    JumpEffect = nullptr;
    ShipFlags = 0;
    Pad18d[0] = 0;
    Pad18d[1] = 0;
    Pad18d[2] = 0;
    JumpState = kJumpStateNone;
    // 1/32768 is DAT_005caeec.
    NebulaUpdateTimer = static_cast<float>(static_cast<double>(rand()) * 3.0517578125e-05);
}

FClientShipGameobj::~FClientShipGameobj()
{
    // FUN_005444a0. It runs with ESI = this + 0xc (the CBase sub-object), so retail's
    // ESI-relative offsets are 0xc below the gameobj offsets used here.
    PilotMeshHolder.Release(); // FUN_00420f70
    if (PilotMeshArch != nullptr)
    {
        PilotMeshArch->Release();
        PilotMeshArch = nullptr;
    }
    // The pointer is left as it is.
    if (FireFailedSoundArch != nullptr)
    {
        FireFailedSoundArch->Release();
    }
    if (FireFailedSound != nullptr)
    {
        FireFailedSound->Stop();
        FireFailedSound->Release();
        FireFailedSound = nullptr;
    }
    if (ThrusterSound != nullptr)
    {
        ThrusterSound->Stop();
        ThrusterSound->Release();
        ThrusterSound = nullptr;
    }
    // Dtor FUN_00503a80.
    if (JumpEffect != nullptr)
    {
        delete JumpEffect;
        JumpEffect = nullptr;
    }
    // The ObjDB disconnect happens in single player only for a ship the local player owns (a
    // failed narrow compares the player's own id and so passes), in multiplayer always; the
    // INotify disconnect always. No null test on the narrowed CEqObj.
    if (Object != nullptr)
    {
        bool bDisconnectDb = true;
        if (SinglePlayer())
        {
            CObject* const Owned = NarrowObject(this, CObject::ClassSimple);
            unsigned const Owner = (Owned != nullptr)
                                       ? static_cast<CSimple const*>(Owned)->OwnerPlayer
                                       : GetPlayerConnectionId();
            bDisconnectDb = Owner == GetPlayerConnectionId();
        }
        if (bDisconnectDb)
            static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->disconnect(GetClientObjDb());
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->disconnect(static_cast<INotify*>(this));
    }
    // The +0x160 member's destructor (FUN_00544710, inlined): +0x174 first, then +0x164.
    CliEffectCompanionClear(reinterpret_cast<FEffectCompanion*>(TradeLaneTunnelCompanion));
    CliEffectCompanionClear(reinterpret_cast<FEffectCompanion*>(TradeLaneShipCompanion));
    // (FUN_00420d10 on +0x108 only restores the holder's vptr.)
    CliEffectCompanionClear(reinterpret_cast<FEffectCompanion*>(AtmosphereBurnCompanion));
}

namespace
{
    char const kCreateEffectSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\createeffect.h";

    // EffectArch's constructor / destructor (FUN_0040e250 / FUN_0040e2a0), used for the stack
    // archetypes the notify handlers build, live with the registry in vis_effect_arch.cpp.
    // The stack archetype is EH state 0 of those frames, so its destructor also runs on the
    // unwind path: hence a scoped object.
    struct FScopedEffectArch
    {
        FScopedEffectArch()
        {
            Arch.Construct();
        }
        ~FScopedEffectArch()
        {
            Arch.Destruct();
        }
        FEffectArch Arch;

    private:
        FScopedEffectArch(FScopedEffectArch const&) = delete;
        FScopedEffectArch& operator=(FScopedEffectArch const&) = delete;
    };

    // The createeffect.h companion {Arch, sound, particle, light} (FUN_005154a0), EH state 1
    // of the same frames: cleared by FUN_00502d90 on both paths.
    struct FScopedEffectCompanion
    {
        explicit FScopedEffectCompanion(FEffectArch* Arch)
        {
            Slots.EffectArch = Arch;
            Slots.Sound = nullptr;
            Slots.Effect = nullptr;
            Slots.Light = nullptr;
        }
        ~FScopedEffectCompanion()
        {
            CliEffectCompanionClear(&Slots); // FUN_00502d90
        }
        FEffectCompanion Slots;

    private:
        FScopedEffectCompanion(FScopedEffectCompanion const&) = delete;
        FScopedEffectCompanion& operator=(FScopedEffectCompanion const&) = delete;
    };

    // FUN_00544230 (createeffect.h; thiscall on the effect factory DAT_00674c60, which it does
    // not read) -- start whatever the companion holds with Arch, drop what will not start, and
    // report whether anything is still alive.
    bool CreateEffectStart(void* Companion16, FEffectArch* Arch)
    {
        void** const Companion = static_cast<void**>(Companion16);

        FParticleEffect* const Particle = static_cast<FParticleEffect*>(Companion[2]);
        if (Particle != nullptr && Particle->FParticleEffect::Start(Arch) == 0)
        {
            Particle->Release();
            Companion[2] = nullptr;
        }

        // No sound archetype or a refusal releases the source.
        ISoundSource* const Sound = static_cast<ISoundSource*>(Companion[1]);
        if (Sound != nullptr)
        {
            Sound->SetLooping(static_cast<unsigned char>(Arch->Flags & 1u));
            if (Arch->SndEffect == nullptr || Sound->Start(Arch->SndEffect, 0) == 0)
            {
                Sound->Release();
                Companion[1] = nullptr;
            }
        }

        // Failure warns and releases; otherwise a named animation is attached -- the lookup
        // result is not null-tested.
        FGameLight* const Light = static_cast<FGameLight*>(Companion[3]);
        if (Light != nullptr)
        {
            Light->SetType(kLightPoint, true);
            Light->SetColorBytesAlt(&Arch->LgtColorR);
            Light->SetRadius(Arch->LgtRadius);
            if (!Light->FGameLight::Enable())
            {
                ID_String Name;
                Name.Id = Arch->NicknameId;
                FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: couldnt open light",
                      kCreateEffectSourceFile, 0xce, Name.get_string());
                Light->Release();
                Companion[3] = nullptr;
            }
            else if (Arch->LgtEffectLen != 0)
            {
                Light->AttachAnim(GameLightFindAnimByName(Arch->LgtEffect),
                                  Arch->LgtRangeScale, Arch->LgtTimeScale, 0.0f);
            }
        }

        // Alive: a particle without the deactivated bit, an active sound, or a light with no
        // animation keys.
        FParticleEffect* const LiveParticle = static_cast<FParticleEffect*>(Companion[2]);
        if (LiveParticle != nullptr && (LiveParticle->EffectFlags & kEffectFlagDeactivated) == 0u)
            return true;
        ISoundSource* const LiveSound = static_cast<ISoundSource*>(Companion[1]);
        if (LiveSound != nullptr && LiveSound->IsActive() != 0)
            return true;
        FGameLight* const LiveLight = static_cast<FGameLight*>(Companion[3]);
        if (LiveLight != nullptr && LiveLight->Anim.Keys == nullptr)
            return true;
        return false;
    }

    // The createeffect.h sequence the notify handlers inline (ship FUN_00545670, solar
    // FUN_005478f0 three times; the attach step is out of line as FUN_005480c0 in the solar
    // copies). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion is
    // copied into Go's effect list (FUN_004fcea0) -- slot 0 there keeps the address of the
    // caller's stack archetype, exactly as retail's does. The local companion is cleared
    // (FUN_00502d90) either way.
    void CreateEffectOnGameobj(FClientGameobj* Go, FEffectArch* Arch, long EngineIndex,
                               Transform const* Pose)
    {
        if (GetGameOption(kGameOptEffectsGroup) == 0)
            return;

        FScopedEffectCompanion Scoped(Arch); // FUN_005154a0; FUN_00502d90 at scope exit
        FEffectCompanion* const Companion = &Scoped.Slots;
        if (GetGameOption(kGameOptParticles) != 0 && Arch->VisEffect != nullptr &&
            Arch->VisEffect->Nickname[0] != '\0')
            Companion->Effect = ParticleEffectCreate();
        if (Arch->SndEffect != nullptr)
            Companion->Sound = CreateClientSoundSource3D();
        if (Arch->LgtRadius > 0.0f)
            Companion->Light = GameLightConstruct(static_cast<FGameLight*>(GameLightHeapAlloc(0x12c)));

        if (Companion->Effect != nullptr)
            Companion->Effect->Attach(Go, EngineIndex,
                                      Pose);
        if (Companion->Sound != nullptr)
            Companion->Sound->SetPose(EngineIndex, Pose);
        if (Companion->Light != nullptr)
            CliExplosionAttachLocalXform(Companion->Light, EngineIndex,
                                         Pose);

        if (CreateEffectStart(Companion, Arch))
            CliEffectListInsert(&Go->EffectList, Companion);
    }

    // FUN_00545670 case 2: the bay doors' sound at the hull's
    // HpBaySurface hardpoint -- bay_doors_open_snd when the event's byte is set, else
    // bay_doors_close_snd. It is the createeffect.h sequence inlined on a stack EffectArch
    // that carries only the sound.
    void ShipBayDoorSound(FClientShipGameobj* Go, bool bOpen)
    {
        // The CShip narrowing (class & 0x503) is not null-tested before +0x88 is read.
        CObject* const Obj = Go->Object;
        CShip* const Ship = (Obj != nullptr &&
                             (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassShip) == CObject::ClassShip)
                                ? static_cast<CShip*>(Obj)
                                : nullptr;
        Archetype::Ship const* const ShipArch =
            static_cast<Archetype::Ship const*>(Ship->Archetype);

        // The hardpoint in the object's own frame; an empty name or a miss leaves position
        // zero and orientation identity (the CRC word is not written).
        HardpointInfo Hp;
        long HpHandle = 0;
        char const* const HpName = ShipArch->HpBaySurface.Value;
        if (HpName[0] == '\0' || !FindHardpoint_PS(Go->get_index(), HpName, HpHandle, Hp))
        {
            Hp.Position.x = 0.0f;
            Hp.Position.y = 0.0f;
            Hp.Position.z = 0.0f;
            Hp.Orient.E[0][0] = 1.0f;
            Hp.Orient.E[0][1] = 0.0f;
            Hp.Orient.E[0][2] = 0.0f;
            Hp.Orient.E[1][0] = 0.0f;
            Hp.Orient.E[1][1] = 1.0f;
            Hp.Orient.E[1][2] = 0.0f;
            Hp.Orient.E[2][0] = 0.0f;
            Hp.Orient.E[2][1] = 0.0f;
            Hp.Orient.E[2][2] = 1.0f;
        }

        // The sound id is the CliShip companion's +0x58 / +0x5c.
        FScopedEffectArch Scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
        FEffectArch& Arch = Scoped.Arch;
        ID_String const* const SoundId = Archetype::CliShipBayDoorSound(ShipArch->Companion, bOpen);
        Arch.SndEffect = LookupClientSoundArch(SoundId);

        Transform Pose;
        Pose.Rotation.E[0][0] = Hp.Orient.E[0][0];
        Pose.Rotation.E[0][1] = Hp.Orient.E[0][1];
        Pose.Rotation.E[0][2] = Hp.Orient.E[0][2];
        Pose.Rotation.E[1][0] = Hp.Orient.E[1][0];
        Pose.Rotation.E[1][1] = Hp.Orient.E[1][1];
        Pose.Rotation.E[1][2] = Hp.Orient.E[1][2];
        Pose.Rotation.E[2][0] = Hp.Orient.E[2][0];
        Pose.Rotation.E[2][1] = Hp.Orient.E[2][1];
        Pose.Rotation.E[2][2] = Hp.Orient.E[2][2];
        Pose.Translation.x = Hp.Position.x;
        Pose.Translation.y = Hp.Position.y;
        Pose.Translation.z = Hp.Position.z;
        long const EngineIndex = Go->get_index();

        CreateEffectOnGameobj(Go, &Arch, EngineIndex, &Pose);
    }
}

void FClientShipGameobj::PlayCargoJettisonSound()
{
    // FUN_00543f50 -- the bay-door sequence of FUN_00545670 case 2 with SND_CARGO_JETTISONED
    // (the Common export) as the sound.
    if (SND_CARGO_JETTISONED.IsEmpty())
        return;

    // The narrowed CShip is not null-tested.
    CObject* const Obj = Object;
    CShip* const Ship =
        (Obj != nullptr && (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassShip) == CObject::ClassShip)
            ? static_cast<CShip*>(Obj)
            : nullptr;
    Archetype::Ship const* const ShipArch = static_cast<Archetype::Ship const*>(Ship->Archetype);
    HardpointInfo Hp;
    long HpHandle = 0;
    char const* const HpName = ShipArch->HpBaySurface.Value;
    if (HpName[0] == '\0' || !FindHardpoint_PS(get_index(), HpName, HpHandle, Hp))
    {
        Hp.Position.x = 0.0f;
        Hp.Position.y = 0.0f;
        Hp.Position.z = 0.0f;
        Hp.Orient = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    }

    FScopedEffectArch Scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
    FEffectArch& Arch = Scoped.Arch;
    Arch.SndEffect = LookupClientSoundArch(&SND_CARGO_JETTISONED);

    Transform Pose;
    Pose.Rotation.E[0][0] = Hp.Orient.E[0][0];
    Pose.Rotation.E[0][1] = Hp.Orient.E[0][1];
    Pose.Rotation.E[0][2] = Hp.Orient.E[0][2];
    Pose.Rotation.E[1][0] = Hp.Orient.E[1][0];
    Pose.Rotation.E[1][1] = Hp.Orient.E[1][1];
    Pose.Rotation.E[1][2] = Hp.Orient.E[1][2];
    Pose.Rotation.E[2][0] = Hp.Orient.E[2][0];
    Pose.Rotation.E[2][1] = Hp.Orient.E[2][1];
    Pose.Rotation.E[2][2] = Hp.Orient.E[2][2];
    Pose.Translation.x = Hp.Position.x;
    Pose.Translation.y = Hp.Position.y;
    Pose.Translation.z = Hp.Position.z;
    long const EngineIndex = get_index();

    CreateEffectOnGameobj(this, &Arch, EngineIndex, &Pose);
}

// The three NN voice lines the ship notify queues (static-init CreateID entries).
unsigned G_ShipVoiceCargoExpiredId = CreateID("cargo_expired");     // DAT_00678b58, LAB_00542910
unsigned G_ShipVoiceWeaponExpiredId = CreateID("weapon_expired");   // DAT_00678b54, LAB_00542930
unsigned G_ShipVoiceEngineCriticalId = CreateID("engine_critical"); // DAT_00678b4c, LAB_00542970
// DAT_00678b50, LAB_00542950 -- queued by slot 102 (LAB_00545f50) below 20% hull.
unsigned G_ShipVoiceHullBreachId = CreateID("hull_breach_imminent");
// The request-answer and IObjAffect slot 27 voice lines (static-init CreateID entries; readers
// FUN_00546d00 and FUN_00547250).
unsigned G_ShipVoiceTradeLaneDisruptedId = CreateID("nnvoice_trade_lane_disrupted"); // DAT_00678b34, LAB_00542a30
unsigned G_ShipVoiceDockGrantedId = CreateID("dock_granted");               // DAT_00678b30, LAB_00542a50
unsigned G_ShipVoiceDockDeniedHostileId = CreateID("dock_denied_hostile");  // DAT_00678b2c, LAB_00542a70
unsigned G_ShipVoiceDockDeniedLockedId = CreateID("dock_denied_locked");    // DAT_00678b28, LAB_00542a90
unsigned G_ShipVoiceCannotDockId = CreateID("cannot_dock");                 // DAT_00678b24, LAB_00542ab0
unsigned G_ShipVoiceWaitingToDockId = CreateID("waiting_to_dock");          // DAT_00678b20, LAB_00542ad0
unsigned G_ShipVoiceDockTooFarId = CreateID("nnv_dock_too_far");            // DAT_00678b1c, LAB_00542af0
unsigned G_ShipVoiceFormationLostId = CreateID("nnv_formation_lost");       // DAT_00678b10, LAB_00542b50

namespace
{
    // The collision group types of the engine nozzles.
    unsigned const kEngineGroupTypeMask =
        Archetype::CollisionGroup::kGroupTypeEngine | Archetype::CollisionGroup::kGroupTypePortEngine |
        Archetype::CollisionGroup::kGroupTypeMiddleEngine |
        Archetype::CollisionGroup::kGroupTypeStarboardEngine |
        Archetype::CollisionGroup::kGroupTypeTopEngine |
        Archetype::CollisionGroup::kGroupTypeBottomEngine;
}

void FClientShipGameobj::notify(Event Code, void* Param)
{
    // FUN_00545670 (INotify slot 0 on the +0xac sub-object), then always EquippedObj's notify.
    switch (static_cast<int>(Code))
    {
    case INotify::BayStateChanged:
        ShipBayDoorSound(this, *static_cast<unsigned char const*>(Param) != 0);
        break;
    case INotify::EquipExpired:
        // The player's ship only; FUN_00489e80 is the NN voice queue.
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NnVoiceEnqueue(G_ShipVoiceWeaponExpiredId, 0);
        break;
    case INotify::CargoExpired:
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            NnVoiceEnqueue(G_ShipVoiceCargoExpiredId, 0);
        break;
    case INotify::ArchGroupDamaged:
    {
        // The player's ship, a CArchGroup whose collision group type has an engine bit and
        // whose relative health is below double 0.05 (DAT_005d5b58; equal and NaN stop).
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            break;
        CArchGroup* const Group = static_cast<CArchGroup*>(Param);
        if (Group == nullptr)
            break;
        if ((Group->GetCollisionGroupType() & kEngineGroupTypeMask) == 0u)
            break;
        if (!(static_cast<double>(Group->GetRelativeHealth()) < 0.05))
            break;
        NnVoiceEnqueue(G_ShipVoiceEngineCriticalId, 0);
        break;
    }
    default:
        break;
    }
    FClientEquippedObj::notify(Code, Param);
}

namespace
{
    // FUN_005478f0 codes 0 and 1: the solar's open_sound (CliSolar +0x54) or close_sound
    // (+0x58) at the root, pose identity -- the same createeffect.h sequence as the ship's bay
    // doors, with FUN_005480c0 doing the attach.
    void SolarDoorSound(FClientSolarGameobj* Go, bool bOpen)
    {
        // The archetype is read through the 0x303 narrowing without a null test.
        CObject* const Obj = Go->Object;
        CObject* const Solar = (Obj != nullptr &&
                                (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassSolar) == CObject::ClassSolar)
                                   ? Obj
                                   : nullptr;
        FScopedEffectArch Scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
        FEffectArch& Arch = Scoped.Arch;
        ID_String const* const SoundId =
            Archetype::CliSolarDoorSound(Solar->Archetype->Companion, bOpen);
        Arch.SndEffect = LookupClientSoundArch(SoundId);

        Transform Pose = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};
        long const EngineIndex = Go->get_index();
        CreateEffectOnGameobj(Go, &Arch, EngineIndex, &Pose);
    }
}

void FClientSolarGameobj::notify(Event Code, void* Param)
{
    // FUN_005478f0 (INotify slot 0 on the +0xac sub-object). Codes 0, 1 and 0x11; every path
    // ends in EquippedObj's notify.
    int const Kind = static_cast<int>(Code);
    if (Kind == INotify::DockAnimEnded)
    {
        // The archetype is read through the narrowing without a null test.
        CObject* const Obj = Object;
        CObject* const Solar = (Obj != nullptr &&
                                (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassSolar) == CObject::ClassSolar)
                                   ? Obj
                                   : nullptr;
        Archetype::EqObj const* const SolarArch =
            static_cast<Archetype::EqObj const*>(Solar->Archetype);
        if (SolarArch->bDockingCamera)
            SolarDoorSound(this, *static_cast<unsigned char const*>(Param) != 0);
    }
    else if (Kind == INotify::SolarGateStateChanged)
    {
        // A sub-code in the first dword of Param -- 0, 2 and 3 (1 does nothing). The "has a
        // jump gate effect" test calls GetTypeBits twice, as retail does.
        int const Sub = *static_cast<int const*>(Param);
        if (Sub == 0)
        {
            // operator new(0xe0) + FUN_00502ba0; a failed allocation stores null.
            SolarDoorSound(this, true);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0u || (GetTypeBits() & OBJ_JUMP_HOLE) != 0u)
            {
                if (JumpGateEffect == nullptr)
                    JumpGateEffect = new (std::nothrow) FJumpGateEffect(this);
            }
        }
        else if (Sub == 2)
        {
            // FUN_00503380 sets the effect's +0x18 fire flag.
            SolarDoorSound(this, false);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0u || (GetTypeBits() & OBJ_JUMP_HOLE) != 0u)
            {
                if (JumpGateEffect != nullptr)
                    JumpGateEffect->Fire();
            }
        }
        else if (Sub == 3)
        {
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0u || (GetTypeBits() & OBJ_JUMP_HOLE) != 0u)
            {
                if (JumpGateEffect != nullptr)
                    delete JumpGateEffect;
                JumpGateEffect = nullptr;
            }
        }
    }
    else if (Kind == INotify::ShieldOfflineStateChanged)
    {
        // A trade lane ring (TypeBits bit 7) switches its lane (FUN_00516910) when its shield
        // goes offline or back online. No null test on
        // the narrowed object.
        CObject* const Obj = Object;
        CSimple const* const Simple =
            (Obj != nullptr && (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassSolar) == CObject::ClassSolar)
                ? static_cast<CSimple const*>(Obj)
                : nullptr;
        if ((Simple->TypeBits & OBJ_TRADELANE_RING) != 0u)
            bTradeLaneIdle =
                TradeLaneSolarLaneSwitch(this, *static_cast<unsigned char const*>(Param));
    }
    FClientEquippedObj::notify(Code, Param);
}

void FClientShipGameobj::create(Archetype::Root* Arch)
{
    // LAB_00546550
    CreateOpenConnect(this, CObject::ClassShip, Arch);
}

bool FClientShipGameobj::find(unsigned const& Id)
{
    // FUN_005465d0
    return FindAndConnect(this, CObject::ClassShip, Id);
}

void FClientShipGameobj::PostCreateInit()
{
    // FUN_005447b0
    FClientEquippedObj::PostCreateInit();
    ShipFlags = static_cast<unsigned char>(ShipFlags & ~(kShipFlagHullHit | kShipFlagShieldHit));
    SetJumpState(kJumpStateNone);

    // The ship companion's pilot_mesh (+0x64). No null test on the narrowed CShip.
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    AttachPilotMesh(&static_cast<Archetype::FCliShip const*>(Ship->Archetype->Companion)->PilotMesh);

    if (Ship->OwnerPlayer == GetPlayerConnectionId())
    {
        int const GraphId = pub::StateGraph::get_state_graph("Player", pub::StateGraph::LEADER);
        Ship->create_behavior_interface(static_cast<IObjRW*>(this), GraphId);
    }

    if (!Ship->is_launching() && !Ship->is_jumping())
        Ship->enable_collisions_r(true);
}

void FClientShipGameobj::AttachPilotMesh(ID_String const* PilotMesh)
{
    // FUN_00544380
    if (PilotMesh->IsEmpty())
        return;

    long Handle = 0;
    HardpointInfo PilotInfo;
    if (!FindHardpoint_PS(get_index(), "HpPilot", Handle, PilotInfo))
        return;

    PilotMeshArch = Archetype::GetSimple(PilotMesh->Id);
    if (PilotMeshArch == nullptr)
        return;
    PilotMeshArch->load();
    PilotMeshArch->Companion->Load(0);
    long const Instance = PilotMeshArch->create_instance(nullptr);
    if (Instance == -1)
        return;
    PilotMeshHolder.EngineInstance = Instance;

    // The result is not tested. Port deviation: retail reads its stack HardpointInfo whether
    // or not the lookup filled it; the port starts it zeroed so a miss reads zeros instead of
    // stale stack.
    HardpointInfo ConnectInfo = {};
    FindHardpoint_PS(Instance, "HpConnect", Handle, ConnectInfo);

    PilotTransform.Rotation = PilotInfo.Orient;
    PilotTransform.Translation.x = PilotInfo.Position.x - ConnectInfo.Position.x;
    PilotTransform.Translation.y = PilotInfo.Position.y - ConnectInfo.Position.y;
    PilotTransform.Translation.z = PilotInfo.Position.z - ConnectInfo.Position.z;
}

IObjRW* FClientShipGameobj::PickNextTarget(int ConnectionId)
{
    // FUN_005449f0. ConnectionId is pushed by the caller and never read.
    (void)ConnectionId;
    // Two bests: all candidates and the watch-listed ones.
    IObjRW* Nearest = nullptr;
    IObjRW* NearestListed = nullptr;
    float NearestDist = 1.0e9f;
    float NearestListedDist = 1.0e9f;

    // No null test on the narrowed CShip.
    CObject* Obj = const_cast<CObject*>(cobject());
    if (Obj == nullptr || (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
        Obj = nullptr;
    CShip* const Ship = static_cast<CShip*>(Obj);

    CEScanner* const Scanner = static_cast<CEScanner*>(Ship->EquipManager.FindFirst(EquipTypeScanner));
    if (Scanner == nullptr)
        return Nearest;

    for (int I = 0; I < Scanner->Scans.Count; ++I)
    {
        // The watched Watchable, back to its IObjRW (minus 8).
        IObjRW* const Other =
            static_cast<IObjRW*>(const_cast<Watchable*>(Scanner->Scans.Entries[I].target()));
        if (Other == nullptr)
            continue;
        bool bListed = false;
        if (!Ship->is_enemy(Other))
            continue;
        if (Other->is_dying())
            continue;
        // A CSimple counts only with TypeBits & 0x7f0000 or when its gameobj is watch-listed.
        CObject const* const OtherObj = Other->cobject();
        if (OtherObj != nullptr && (static_cast<unsigned>(OtherObj->ObjectClass) & CObject::ClassSimple) == CObject::ClassSimple)
        {
            FClientGameobj* const OtherGo = ClientObjDb_FindObject(Other->get_id(), 0);
            if (OtherGo != nullptr)
                bListed = OtherGo->bWatchListed != 0;
            if ((static_cast<CSimple const*>(OtherObj)->TypeBits & OBJ_SHIP_MASK) == 0 && !bListed)
                continue;
        }
        Vector const& Mine = get_position();
        Vector const& Theirs = Other->get_position();
        // x87 keeps the distance unrounded until it is stored as the new best.
        double const Dx = static_cast<double>(Theirs.x) - Mine.x;
        double const Dy = static_cast<double>(Theirs.y) - Mine.y;
        double const Dz = static_cast<double>(Theirs.z) - Mine.z;
        double const Dist = std::sqrt(Dx * Dx + Dz * Dz + Dy * Dy);
        if (Dist < NearestDist)
        {
            NearestDist = static_cast<float>(Dist);
            Nearest = Other;
        }
        if (bListed && Dist < NearestListedDist)
        {
            NearestListedDist = static_cast<float>(Dist);
            NearestListed = Other;
        }
    }

    if (NearestListed != nullptr)
        return NearestListed;
    return Nearest;
}

void FClientShipGameobj::SetTargetWithGuns(IObjRW* Target, unsigned short SubTarget)
{
    // FUN_00544b90
    static_cast<IObjAffect*>(this)->set_target(Target, SubTarget,
                                               static_cast<int>(GetPlayerConnectionId()));

    // The CShip is narrowed again on each pass and used with no null test. FUN_005351d0 is a
    // direct (non-virtual) call.
    CEquipTraverser Walk(EquipTypeGun);
    for (;;)
    {
        CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
        CEquip* const Gun = Ship->EquipManager.Traverse(Walk);
        if (Gun == nullptr)
            break;
        unsigned short const GunId = Gun->Id;
        FClientEquippedObj::set_gun_target(&GunId, Target, SubTarget,
                                    static_cast<int>(GetPlayerConnectionId()));
    }
}

bool FClientShipGameobj::RequestTractor(IObjRW* Target)
{
    // FUN_00544c30
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    CEquip* const Tractor = Ship->EquipManager.FindFirst(EquipTypeTractor);
    if (Tractor == nullptr)
        return false;

    unsigned short const TractorId = Tractor->Id;
    IObjAffect* const Affect = static_cast<IObjAffect*>(this);
    // Only a CLoot target is tractored; any other target nothing.
    if (Target != nullptr && !Tractor->IsDestroyed())
    {
        CObject const* const TargetObj = Target->cobject();
        if (TargetObj != nullptr &&
            (static_cast<unsigned>(TargetObj->ObjectClass) & CObject::ClassLoot) == CObject::ClassLoot)
        {
            Affect->tractor_single(&TractorId, Target, static_cast<int>(GetPlayerConnectionId()));
        }
        return true;
    }
    Affect->toggle_item(&TractorId, false, static_cast<int>(GetPlayerConnectionId()));
    return true;
}

// DAT_00613f58 / DAT_00613f5c / DAT_00613f60 (.data, read only by the ship update): the
// "fade the tunnel out" latch (initially set) and the two fade times.
unsigned char G_bJumpTunnelFadeOutPending = 1; // DAT_00613f58
float G_JumpTunnelFadeOutTime = 1.5f;          // DAT_00613f5c
float G_JumpTunnelFadeInTime = 1.5f;           // DAT_00613f60

// The three NN voice lines of the atmosphere / corona warning (static-init CreateID entries).
unsigned G_ShipVoiceDangerId = CreateID("danger");                           // DAT_00678b48, LAB_00542990
unsigned G_ShipVoiceEnteringSunCoronaId = CreateID("entering_sun_corona");   // DAT_00678b44, LAB_005429b0
unsigned G_ShipVoiceEnteringAtmosphereId = CreateID("entering_atmosphere");  // DAT_00678b40, LAB_005429d0

void FClientShipGameobj::update(float Dt)
{
    // FUN_00545050
    if (IsDead())
        return;

    // Kept for the whole function with no null test anywhere below.
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));

    // The player's ship follows the DISABLE_COLLIDE option (0x37), latched on first use
    // (DAT_00678b08, guard DAT_00678b0c).
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        static int SDisableCollide = GetGameOption(kGameOptDisableCollide);
        if (SDisableCollide != GetGameOption(kGameOptDisableCollide))
        {
            SDisableCollide = GetGameOption(kGameOptDisableCollide);
            Ship->enable_collisions_r(SDisableCollide == 0);
        }

        // Port-only, for `option = DISABLE_COLLIDE` of freelancer.ini [Developer]: the latch
        // above (0x005450ad..) acts only on a change after the first update, so a value set at
        // start-up never reaches it. While the option is non-zero, collisions of the player's
        // current ship are switched off whenever they are on. The shield is tested as well:
        // CEShield::Activate_Internal (FUN_0629cad0) switches the collisions of the shield's
        // attachment alone back on when the shield comes online again.
        if (GetGameOption(kGameOptDisableCollide) != 0)
        {
            CEShield const* const Shield =
                CEShield::cast(Ship->EquipManager.FindFirst(EquipTypeShield));
            CObject const* const ShieldObject =
                (Shield != nullptr && Shield->Attachment != nullptr)
                    ? Shield->Attachment->GetPhysicsOwner()
                    : nullptr;
            if (PhySys::GetCollisionState(Ship) ||
                (ShieldObject != nullptr && PhySys::GetCollisionState(ShieldObject)))
                Ship->enable_collisions_r(false);
        }
    }

    // The local player's objects run the full CObject::update; others, in multiplayer only,
    // the dumb one; in single player a foreign object is not updated here at all.
    CObject* const OwnerObject = NarrowObject(this, CObject::ClassSimple);
    unsigned const Owner = (OwnerObject != nullptr)
                               ? static_cast<CSimple const*>(OwnerObject)->OwnerPlayer
                               : GetPlayerConnectionId();
    if (Owner == GetPlayerConnectionId())
        Ship->update(Dt, CObject::UPDATE_DEFAULT);
    else if (!SinglePlayer())
        Ship->update(Dt, CObject::UPDATE_DUMB);

    FClientEquippedObj::update(Dt);

    // The bay-close countdown: a NaN goes on; the unrounded difference is compared; the CShip
    // is narrowed again for each close.
    if (BayCloseTimer != 0.0f)
    {
        double const Remaining = static_cast<double>(BayCloseTimer) - static_cast<double>(Dt);
        BayCloseTimer = static_cast<float>(Remaining);
        if (Remaining <= 0.0)
        {
            while (BayCloseCount > 0)
            {
                static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->close_bay();
                BayCloseCount = BayCloseCount - 1;
            }
            BayCloseTimer = 0.0f;
        }
    }

    // The jump.
    if (JumpState != kJumpStateNone && JumpEffect != nullptr)
    {
        FJumpShipEffect* const JumpFx = JumpEffect;
        // The step is clamped to 0.1f (DAT_005d3ee0); a NaN Dt is kept.
        float JumpDt = Dt;
        if (Dt > 0.1f)
            JumpDt = 0.1f;
        JumpFx->Clock = JumpFx->Clock + JumpDt;

        // In the tunnel, once, when no more than 1.5 s of JumpOutTunnelTime remain (greater
        // and NaN skip), the screen fades out to white (FUN_004122a0).
        if (G_bJumpTunnelFadeOutPending != 0 && JumpState == kJumpStateJumpOutTunnel &&
            static_cast<double>(JumpFx->JumpOutTunnelTime) -
                    static_cast<double>(JumpFx->Clock) <=
                static_cast<double>(G_JumpTunnelFadeOutTime))
        {
            G_bJumpTunnelFadeOutPending = 0;
            float const White[3] = {1.0f, 1.0f, 1.0f};
            FadeOutColoured(White, G_JumpTunnelFadeOutTime);
        }

        // Each state moves on once its time is below the clock (ordered "less" only).
        switch (JumpState)
        {
        case kJumpStateJumpOut:
            if (JumpFx->JumpOutTime < JumpFx->Clock)
                SetJumpState(kJumpStateJumpOutTunnel);
            break;
        case kJumpStateJumpOutTunnel:
            // The screen fades back in from white (FUN_004121d0, starting opaque).
            if (JumpFx->JumpOutTunnelTime < JumpFx->Clock)
            {
                G_bJumpTunnelFadeOutPending = 1;
                SetJumpState(kJumpStateJumpInTunnel);
                float const White[3] = {1.0f, 1.0f, 1.0f};
                FadeInColoured(White, G_JumpTunnelFadeInTime, true);
            }
            break;
        case kJumpStateJumpInTunnel:
            // Only once the jump in was ordered.
            if (JumpFx->JumpInTunnelTime < JumpFx->Clock && bJumpInReady != 0)
                SetJumpState(kJumpStateJumpIn);
            break;
        case kJumpStateJumpIn:
            if (JumpFx->JumpInTime < JumpFx->Clock)
                SetJumpState(kJumpStateArrived);
            break;
        case kJumpStateArrived:
            if (JumpFx->Clock > 1.0f)
                SetJumpState(kJumpStateNone);
            break;
        default:
            break;
        }

        // The effect, when it survived the switch (state 0 frees it), gets the same clamped
        // step (FUN_00503cd0).
        if (JumpEffect != nullptr)
            JumpEffect->Update(JumpDt);
    }

    // The object is not narrowed here.
    bool const bCollides = PhySys::GetCollisionState(Object);
    // The CSolar the ship is inside (CShip::update keeps it at +0x218); its type bits: 2
    // planet, 4 sun.
    CSolar* const Atmosphere = Ship->AtmosphereSolar;

    // The FUN_00503330 alive test, inlined here.
    if (CreateEffectCompanionAlive(AtmosphereBurnCompanion) != 0)
    {
        // It leaves the effect list once the ship stops colliding, leaves the atmosphere or is
        // landing (+0x18c bit 3).
        if (!bCollides || Atmosphere == nullptr || (ShipFlags & kShipFlagLanding) != 0)
            CliEffectListRemove(&EffectList, reinterpret_cast<FEffectCompanion*>(AtmosphereBurnCompanion));
    }
    else if (bCollides && Atmosphere != nullptr && (ShipFlags & kShipFlagLanding) == 0)
    {
        ID_String BurnEffect;
        BurnEffect.Id = CreateID("atmosphere_burn");
        Transform Local;
        for (int Row = 0; Row < 3; ++Row)
        {
            for (int Col = 0; Col < 3; ++Col)
                Local.Rotation.E[Row][Col] = (Row == Col) ? 1.0f : 0.0f;
        }
        Local.Translation.x = 0.0f;
        Local.Translation.y = 0.0f;
        Local.Translation.z = 0.0f;
        int const Index = static_cast<int>(get_index());
        if (!BurnEffect.IsEmpty())
            CliCreateEffectOneShot(FindEffectArch(&BurnEffect.Id), this, Index, &Local,
                                   reinterpret_cast<FEffectCompanion*>(AtmosphereBurnCompanion));

        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            unsigned const TypeBits = Atmosphere->TypeBits;
            if ((TypeBits & OBJ_SUN) != 0)
            {
                NnVoiceEnqueue(G_ShipVoiceDangerId, 0);
                NnVoiceEnqueue(G_ShipVoiceEnteringSunCoronaId, 0);
            }
            else if ((TypeBits & OBJ_PLANET) != 0)
            {
                NnVoiceEnqueue(G_ShipVoiceDangerId, 0);
                NnVoiceEnqueue(G_ShipVoiceEnteringAtmosphereId, 0);
            }
        }
    }

    // The thruster sound (class CliThrusterSound, vtable 005ddbfc; sound_arch.cpp) is
    // created the first time the CShip carries a thruster; a failed allocation stores null.
    if (ThrusterSound == nullptr && Ship->EquipManager.FindFirst(EquipTypeThruster) != nullptr)
        ThrusterSound = CreateClientThrusterSound(this);
    if (ThrusterSound != nullptr)
        TickClientThrusterSound(ThrusterSound, Dt);

    if (FireFailedCooldown > 0.0f)
        FireFailedCooldown = FireFailedCooldown - Dt;
}

void FClientShipGameobj::UpdateDrawLighting(FSpaceCamera* Camera)
{
    // LAB_00546480. Only the player's ship in the tunnel (jump states 2 / 3) lights itself.
    if ((JumpState == kJumpStateJumpOutTunnel || JumpState == kJumpStateJumpInTunnel) &&
        this == GetPlayerObjRW())
    {
        EngineLightClearRegisteredList(); // FUN_004101e0
        FJumpShipEffect* const Effect = JumpEffect;
        if (Effect == nullptr)
            return;
        // The jump_ambient bytes into D3DRS_AMBIENT.
        if (Effect->Ambient != nullptr)
            EngineLightSetAmbientRgbBytes(Effect->Ambient);
        if (Effect->Tunnel == nullptr)
            return;
        Vector Pos = get_position();
        FGameLight* const Light = Effect->Tunnel->Light;
        if (Light == nullptr)
            return;
        Light->SetPosition(&Pos);
        FEngineLight* const Lights[1] = {Light};
        EngineLightApplyList(Lights, 1u, Camera, &Pos.x);
        return;
    }
    FClientGameobj::UpdateDrawLighting(Camera);
}

namespace
{
    // FUN_005462d0 -- QI DALib::g_Engine for IFLAppearance into a smart-pointer local (EH frame
    // LAB_005c0f38), then Slot4 (+0x10).
    bool GetAppearanceInstanceValue(int Id, void** Out)
    {
        IFLAppearance* Ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::FLAppearance, reinterpret_cast<void**>(&Ifl)) < 0)
        {
            if (Ifl != nullptr)
                Ifl->Release();
            return false;
        }
        bool const bOk = Ifl->GetInstanceValue(Id, Out) >= 0;
        if (Ifl != nullptr)
            Ifl->Release();
        return bOk;
    }

    // FUN_00546380 -- the same QI around Slot6 (+0x18).
    void SetAppearanceDirectionalLight(float const* First, float const* Second)
    {
        IFLAppearance* Ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::FLAppearance, reinterpret_cast<void**>(&Ifl)) >= 0)
            Ifl->SetDirectionalLight(First, Second);
        if (Ifl != nullptr)
            Ifl->Release();
    }

    // FUN_00546400 -- the same around Slot7 (+0x1c).
    void SetAppearanceDirectionalLightEnabled(unsigned char Flag)
    {
        IFLAppearance* Ifl = nullptr;
        if (DALib::g_Engine->QueryInterface(Iids::FLAppearance, reinterpret_cast<void**>(&Ifl)) >= 0)
            Ifl->SetDirectionalLightEnabled(Flag);
        if (Ifl != nullptr)
            Ifl->Release();
    }
}

unsigned* FClientShipGameobj::SubmitDraw(unsigned* OutLod, FSpaceCamera* Camera, unsigned CachedLod,
                                      Transform const* Xform, void* Extra)
{
    // LAB_00546050 -- the ship draw. From the cockpit camera the player's own ship is not
    // drawn.
    if (IsFirstPersonCameraCurrent() && GetPlayerObjRW() == this)
    {
        *OutLod = 0xffff0000u;
        return OutLod;
    }

    // The pilot mesh. Retail tests the signed high word against 2 and then 1.
    unsigned short const LodLow = static_cast<unsigned short>(CachedLod & 0xffffu);
    short const LodHigh = static_cast<short>(CachedLod >> 16);
    if (GetGameOption(kGameOptShips) > 0 && LodLow >= 3 && LodHigh < 2 && LodHigh < 1 &&
        PilotMeshHolder.HasInstance())
    {
        // A cloaking ship passes its appearance value on to the pilot. No null test on the
        // narrowed object.
        CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        if (EqObj->CloakPercent > 0.0f)
        {
            GetAppearanceOverrideMaterial(3u, &Extra);
            // Retail leaves this local unwritten when the QI fails; zeroed here.
            void* Value = nullptr;
            GetAppearanceInstanceValue(static_cast<int>(get_index()), &Value);
            SetAppearanceInstanceValue(PilotMeshHolder.EngineInstance, Value);
        }

        UpdateDrawLighting(Camera);
        // ship.cpp's 3DMathEngine is DAT_00678b68.
        Transform const& ShipXform = reinterpret_cast<Transform const&>(get_orientation());
        Transform PilotXform;
        GetShipMathEngine()->MulTransform(PilotXform, ShipXform,
                                          PilotTransform);
        Transform Copy;
        CopyTransform12(&Copy, &PilotXform);
        PilotMeshHolder.SetMatrix(&Copy);
        DALib::g_Renderer->RenderInstance(Camera, PilotMeshHolder.EngineInstance, 1.0f, kDrawPickSwitch, nullptr, Extra);
    }

    SetAppearanceDirectionalLightEnabled(0);

    // With a star (FUN_0050c620's first node), the unit direction from the star to this ship
    // is the appearance's directional light; the reciprocal length is stored as a float.
    FStarSphereList* const Stars = StarSphereList();
    if (Stars != nullptr && Stars->Count != 0 && Stars->Sentinel->Next->Sphere != nullptr)
    {
        Vector StarPos;
        Stars->Sentinel->Next->Sphere->GetOwnerPosition(&StarPos);
        Vector const& Pos = get_position();
        double const Dz = static_cast<double>(Pos.z) - StarPos.z;
        double const Dy = static_cast<double>(Pos.y) - StarPos.y;
        double const Dx = static_cast<double>(Pos.x) - StarPos.x;
        float const White[3] = {1.0f, 1.0f, 1.0f};
        float const Inv = static_cast<float>(1.0 / std::sqrt(Dx * Dx + Dy * Dy + Dz * Dz));
        float const Dir[3] = {static_cast<float>(Dx * Inv), static_cast<float>(Dy * Inv),
                              static_cast<float>(Dz * Inv)};
        SetAppearanceDirectionalLight(Dir, White);
    }

    unsigned Lod = 0;
    unsigned* const Result =
        FClientEquippedObj::SubmitDraw(&Lod, Camera, CachedLod, Xform, Extra);
    *OutLod = *Result;
    return OutLod;
}

void FClientShipGameobj::ApplyDamageList(DamageList const& Damage)
{
    // LAB_00545f50. Damage of cause 6 on the player's ship drops cruise. No null test on the
    // narrowed object.
    if (Damage.Cause == DamageCause::CruiseDisrupter && this == GetPlayerObjRW())
    {
        static_cast<IObjAffect*>(this)->toggle_cruise(false, true,
                                                static_cast<int>(GetPlayerConnectionId()));
        IBehaviorManager* const Behavior =
            static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->get_behavior_interface();
        if (Behavior != nullptr)
            Behavior->update_current_behavior_cruise(false);
    }

    FClientEquippedObj::ApplyDamageList(Damage);

    // The player's ship below 0.2f health (DAT_005dfb40) queues "hull_breach_imminent" once,
    // unless the list is a destroyed one; at or above it the latch clears.
    if (this == GetPlayerObjRW())
    {
        CSimple* const Simple = static_cast<CSimple*>(NarrowObject(this, CObject::ClassShip));
        if (!(Simple->get_relative_health() < 0.2f))
        {
            bHullBreachWarned = 0;
            StarSysNoteDamage(this, &Damage);
            return;
        }
        if (bHullBreachWarned == 0 && !Damage.bDestroyed)
        {
            bHullBreachWarned = 1;
            NnVoiceEnqueue(G_ShipVoiceHullBreachId, 0);
        }
    }

    StarSysNoteDamage(this, &Damage); // FUN_00553250
}

void FClientShipGameobj::OnSurfaceCollisionHit(FClientCollisionRecord const* Contact, void const* B, FClientGameobj* Other,
                                 void const* D)
{
    // LAB_00545e90
    FClientEquippedObj::OnSurfaceCollisionHit(Contact, B, Other, D);
    // The player's damage-indicator arrow towards the contact point.
    if (this != GetPlayerObjRW())
        return;
    HUD_DamageIndicator* const Indicator = GetHudDamageIndicator();
    if (Indicator == nullptr)
        return;
    Indicator->FlashFromPosition(&Contact->Point);
}

void FClientShipGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_00545ed0
    FClientEquippedObj::OnMunitionHit(A, B, Munition);

    unsigned short const SubObj = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(B));
    if (SubObjectID::IsShieldEquipID(SubObj))
        ShipFlags |= kShipFlagShieldHit;
    else
        ShipFlags |= kShipFlagHullHit;

    if (this != GetPlayerObjRW())
        return;
    if (GetHudDamageIndicator() == nullptr)
        return;
    Vector const Velocity = Munition->get_velocity();
    GetHudDamageIndicator()->FlashAlongRay(&A->Point, &Velocity);
}

void FClientShipGameobj::Explode(Vector const* Pos)
{
    // LAB_00545d80. Retail inlines the companion's stop and release here.
    CliEffectCompanionArmStop(reinterpret_cast<FEffectCompanion*>(AtmosphereBurnCompanion));
    CliEffectCompanionClear(reinterpret_cast<FEffectCompanion*>(AtmosphereBurnCompanion));
    FClientEquippedObj::Explode(Pos);
}

void FClientShipGameobj::UpdateNebula(float Dt)
{
    // LAB_005455b0 -- the lazy nebula lookup.
    NebulaUpdateTimer += Dt;

    // In the tunnel: no nebula, no factor.
    if (JumpState == kJumpStateJumpOutTunnel || JumpState == kJumpStateJumpInTunnel)
    {
        CurrentNebula = nullptr;
        NebulaFogFactor = 0.0f;
        return;
    }

    // The refresh period: 1.0 for other ships; for the player's ship 0.1 while the fog factor
    // (+0x3c, a float) is strictly between 0.0 and 1.0, else 0.5.
    float Period = 1.0f;
    if (this == GetPlayerObjRW())
    {
        float const Factor = NebulaFogFactor;
        if (Factor > 0.0f && Factor < 1.0f)
            Period = 0.1f;
        else
            Period = 0.5f;
    }

    if (!(NebulaUpdateTimer > Period))
        return;

    // FUN_005553b0 with the previous nebula as the hint.
    FNebulaEffect* const Hint = CurrentNebula;
    FNebulaEffect* const Nebula =
        StarSysFindNebula(&get_position(), &NebulaFogFactor, Hint);
    CurrentNebula = Nebula;

    // The clock is reloaded, reduced on the FPU and stored once.
    double Clock = NebulaUpdateTimer;
    if (!(Clock > Period))
        return;
    do
    {
        Clock -= Period;
    } while (Clock > Period);
    NebulaUpdateTimer = static_cast<float>(Clock);
}

bool FClientShipGameobj::LightFuse(unsigned SourceId, ID_String const* FuseId,
                                 unsigned short SubObjId, float AtT, float Lifetime)
{
    // FUN_00545a90
    bool const bLit = FClientEquippedObj::LightFuse(SourceId, FuseId, SubObjId, AtT, Lifetime);
    if (!bLit)
        return bLit;
    if (FuseId->Id != DEATH_COMM_FUSE.Id)
        return bLit;

    // No null test on the narrowed ship.
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));

    // The formation followers (+0x1d4): a follower that is the player's ship hears event 7
    // with this ship's id. Its narrowed object is used without a null test.
    for (std::vector<FObjRWWatcher>::const_iterator It = Ship->FormationFollowers.begin();
         It != Ship->FormationFollowers.end(); ++It)
    {
        IObjRW* const Follower = It->get();
        if (Follower == nullptr || !IsPlayerShipId(Follower->get_id()))
            continue;
        CObject* const FollowerObj = const_cast<CObject*>(Follower->cobject());
        CEqObj* const FollowerShip =
            (FollowerObj != nullptr &&
             (static_cast<unsigned>(FollowerObj->ObjectClass) & CObject::ClassShip) == CObject::ClassShip)
                ? static_cast<CEqObj*>(FollowerObj)
                : nullptr;
        IBehaviorManager* const Behavior = FollowerShip->get_behavior_interface();
        if (Behavior == nullptr)
            continue;
        unsigned SelfId = get_id();
        FBehaviorManagerEvent Event;
        Event.Type = FBehaviorManagerEvent::kEventObjectDying;
        Event.Data = &SelfId;
        Behavior->OnEvent(&Event);
    }

    // The same over the follow followers (+0x1f8).
    for (std::vector<FObjRWWatcher>::const_iterator It = Ship->FollowFollowers.begin();
         It != Ship->FollowFollowers.end(); ++It)
    {
        IObjRW* const Follower = It->get();
        if (Follower == nullptr || !IsPlayerShipId(Follower->get_id()))
            continue;
        CObject* const FollowerObj = const_cast<CObject*>(Follower->cobject());
        CEqObj* const FollowerShip =
            (FollowerObj != nullptr &&
             (static_cast<unsigned>(FollowerObj->ObjectClass) & CObject::ClassShip) == CObject::ClassShip)
                ? static_cast<CEqObj*>(FollowerObj)
                : nullptr;
        IBehaviorManager* const Behavior = FollowerShip->get_behavior_interface();
        if (Behavior == nullptr)
            continue;
        unsigned SelfId = get_id();
        FBehaviorManagerEvent Event;
        Event.Type = FBehaviorManagerEvent::kEventObjectDying;
        Event.Data = &SelfId;
        Behavior->OnEvent(&Event);
    }

    // The player drops this ship as its target.
    FClientGameobj* const Player = static_cast<FClientGameobj*>(GetPlayerObjRW());
    if (Player == nullptr)
        return bLit;
    CObject* const PlayerObj = Player->Object;
    if (PlayerObj == nullptr ||
        (static_cast<unsigned>(PlayerObj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
        return bLit;
    IObjRW* const Target = static_cast<CShip*>(PlayerObj)->get_target();
    if (Target == nullptr)
        return bLit;
    if (Target->get_id() != get_id())
        return bLit;
    static_cast<IObjAffect*>(Player)->set_target(nullptr, SUBOBJ_ID_NONE,
                                                 static_cast<int>(GetPlayerConnectionId()));
    return bLit;
}

unsigned char FClientShipGameobj::HandleEquipMsg(FCliEquipFirePacket const* Packet)
{
    // FUN_00544d70 -- ported as FClientEquippedObj::ShipHandleEquipUpdate (cli_launcher.cpp).
    return ShipHandleEquipUpdate(Packet);
}

void FClientShipGameobj::PlayFireFailedSound()
{
    // LAB_00545cc0 -- the "fire failed" beep. A cooldown above zero (or unordered) returns.
    if (!(FireFailedCooldown <= 0.0f))
        return;

    // Looked up once.
    if (FireFailedSoundArch == nullptr)
    {
        FireFailedSoundArch = LookupClientSoundArch(&FIRE_FAILED_SOUND);
        if (FireFailedSoundArch != nullptr)
            AcquireClientSoundArch(FireFailedSoundArch);
    }

    // No archetype -> only the cooldown.
    if (FireFailedSoundArch != nullptr)
    {
        if (FireFailedSound == nullptr)
        {
            // FUN_00428680 creates the source.
            PlayClientSoundArch(FireFailedSoundArch, nullptr, &FireFailedSound, 0);
            FireFailedCooldown = FIRE_FAILED_DELAY;
            return;
        }
        if (FireFailedSound->IsActive())
        {
            FireFailedSound->SetStartOffset(0);
            FireFailedCooldown = FIRE_FAILED_DELAY;
            return;
        }
        FireFailedSound->Start(FireFailedSoundArch, 0);
    }

    FireFailedCooldown = FIRE_FAILED_DELAY;
}

int FClientShipGameobj::set_throttle(float Throttle)
{
    // LAB_00546640: CShip::set_throttle on the object narrowed by 0x503, no null test.
    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_throttle(Throttle);
    return 0;
}

int FClientShipGameobj::set_axis_throttle(Vector const& AxisThrottle)
{
    // LAB_00546680: the CShip's steering (+0x230).
    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->Steering.SetAxisThrottle(AxisThrottle);
    return 0;
}

int FClientShipGameobj::set_nudge_vec(Vector const& NudgeVec)
{
    // LAB_005466c0
    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_nudge_vec(NudgeVec);
    return 0;
}

int FClientShipGameobj::set_strafe_dir(StrafeDir Dir)
{
    // LAB_00546700 (IObjAffect slot 3). No null test on the narrowed object.
    if (static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->get_strafe_dir() == Dir)
        return 0;

    // An inactive engine is switched on first.
    CEquip* const Engine =
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->EquipManager.FindFirst(EquipTypeEngine);
    if (Engine != nullptr && !Engine->IsActive())
    {
        unsigned short EngineId = Engine->Id;
        static_cast<IObjAffect*>(this)->toggle_item(&EngineId, true,
                                                static_cast<int>(GetPlayerConnectionId()));
    }

    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_strafe_dir(Dir);
    return 0;
}

int FClientShipGameobj::set_formation_leader(IObjRW* Leader)
{
    // LAB_00547140: the CShip's +0x1b8 BaseWatcher (BaseWatcher::set is the inlined compare +
    // set_pointer).
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    Watchable const* const Target = (Leader != nullptr) ? static_cast<Watchable const*>(Leader)
                                                        : nullptr;
    Ship->FormationLeader.set(Target);
    return 0;
}

int FClientShipGameobj::set_formation_offset(Vector const& Offset)
{
    // LAB_005470f0
    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->FormationOffset = Offset;
    return 0;
}

int FClientShipGameobj::add_formation_follower(IObjRW* Follower)
{
    // LAB_00547190
    return static_cast<int>(
        static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->add_formation_follower(Follower));
}

int FClientShipGameobj::remove_formation_follower(IObjRW* Follower)
{
    // LAB_005471c0
    return static_cast<int>(
        static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->remove_formation_follower(Follower));
}

int FClientShipGameobj::jettison_cargo(unsigned short EquipId, int Count, int SourceClient)
{
    // FUN_005467e0 (IObjAffect slot 14) -- cargo jettison. From this client the request goes
    // to the server.
    if (SourceClient == -1 || static_cast<unsigned>(SourceClient) == GetPlayerConnectionId())
    {
        XJettisonCargo Info;
        Info.ObjectId = get_id();
        Info.ItemId = EquipId;
        Info.Count = static_cast<unsigned int>(Count);
        LocalServer()->JettisonCargo(GetPlayerConnectionId(), Info);
        return 0;
    }

    // From the server: remove the cargo, open the bay and schedule one more close (FADD order
    // kept).
    CEquip* const Equip =
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->EquipManager.FindByID(EquipId);
    CECargo* const Cargo = CECargo::cast(Equip);
    if (Cargo == nullptr)
        return 0;
    Cargo->RemoveFromStack(static_cast<unsigned>(Count));
    float const BayTime = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->open_bay();
    ++BayCloseCount;
    BayCloseTimer = static_cast<float>(
        (static_cast<double>(BayTime) + CShip::JETTISON_CLEARANCE_TIME) + BayCloseTimer);
    return 0;
}

int FClientShipGameobj::set_target(IObjRW* Target, unsigned short SubTarget, int SourceClient)
{
    // LAB_005468e0 -- ported as CliShipSetTarget (cli_launcher.cpp).
    return CliShipSetTarget(this, Target, SubTarget, SourceClient);
}

int FClientShipGameobj::toggle_cruise(bool bEngage, bool bArg2, int SourceClient)
{
    // LAB_00546a10 (IObjAffect slot 20) -- cruise.
    bool const bLocal =
        SourceClient == -1 || static_cast<unsigned>(SourceClient) == GetPlayerConnectionId();
    bool bChanged = false;
    if (SinglePlayer() && !bLocal)
        return -5;

    CEEngine* const Engine = CEEngine::cast(
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->EquipManager.FindFirst(EquipTypeEngine));
    if (Engine == nullptr)
        return -2;

    // Engaging from this client first stops the thrusters.
    if (Engine->bCruiseActive != static_cast<unsigned char>(bEngage))
    {
        bChanged = true;
        if (bEngage && bLocal)
            static_cast<IObjAffect*>(this)->toggle_thrusters(false,
                                                    static_cast<int>(GetPlayerConnectionId()));
        Engine->EngageCruise(bEngage, bArg2);
    }

    if (bChanged && bLocal)
    {
        XActivateCruise Info;
        Info.ObjectId = get_id();
        Info.bDisruptCruise = static_cast<unsigned char>(bArg2);
        Info.bActivate = bEngage;
        LocalServer()->ActivateCruise(GetPlayerConnectionId(), Info);
    }
    return 0;
}

int FClientShipGameobj::toggle_thrusters(bool bActivate, int SourceClient)
{
    // LAB_00546b50 (IObjAffect slot 21) -- the thrusters.
    bool const bLocal =
        SourceClient == -1 || static_cast<unsigned>(SourceClient) == GetPlayerConnectionId();
    bool bChanged = false;
    if (SinglePlayer() && !bLocal)
        return -5;

    // The engine is not cast here.
    CEquip* const Engine =
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->EquipManager.FindFirst(EquipTypeEngine);
    if (Engine == nullptr)
        return -5;
    unsigned char const bCruise = static_cast<CEEngine*>(Engine)->bCruiseActive;
    bool const bEngineActive = Engine->IsActive();
    if (bLocal)
    {
        if (bActivate && bCruise != 0)
            return -5;
        if (bActivate && !bEngineActive)
        {
            unsigned short EngineId = Engine->Id;
            static_cast<IObjAffect*>(this)->toggle_item(&EngineId, true, SourceClient);
        }
    }

    CEquipTraverser Walk(EquipTypeThruster);
    for (;;)
    {
        CEquip* const Thruster =
            static_cast<CEqObj*>(NarrowObject(this, CObject::ClassShip))->EquipManager.Traverse(Walk);
        if (Thruster == nullptr)
            break;
        if (Thruster->IsActive() == bActivate)
            continue;
        bChanged = true;
        Thruster->Activate(bActivate);
    }

    if (bChanged && bLocal)
    {
        XActivateThrusters Info;
        Info.ObjectId = get_id();
        Info.bActivate = bActivate;
        LocalServer()->ActivateThrusters(GetPlayerConnectionId(), Info);
    }
    return 0;
}

int FClientShipGameobj::request_event(int RequestType, unsigned const* TargetId,
                                unsigned const* SecondId, int bFlag, RequestCB* Callback)
{
    // LAB_00546df0. get_id is called after both ids are read.
    PendingRequestCB = Callback;
    unsigned const Second = *SecondId;
    unsigned const Target = *TargetId;
    unsigned const SelfId = get_id();
    LocalServer()->RequestEvent(RequestType, SelfId, Target, Second,
                                static_cast<unsigned long>(bFlag), GetPlayerConnectionId());
    return 0;
}

int FClientShipGameobj::request_cancel(int RequestType, unsigned const* TargetId, int Arg3)
{
    // LAB_00546e40
    PendingRequestCB = nullptr;
    unsigned const Target = *TargetId;
    unsigned const SelfId = get_id();
    LocalServer()->RequestCancel(RequestType, SelfId, Target, static_cast<unsigned long>(Arg3),
                                 GetPlayerConnectionId());
    return 0;
}

int FClientShipGameobj::go_tradelane(IObjInspect const* EntranceRing, IObjInspect const* ExitRing,
                                     bool bFastExit, float Speed)
{
    // LAB_00546e90 (IObjAffect slot 25). Only the exit ring is tested.
    if (ExitRing == nullptr)
        return -4;

    // No null test on the narrowed CShip.
    IObjRW* const Self = static_cast<IObjRW*>(this);
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    if (Ship->go_tradelane(EntranceRing, ExitRing, Self, bFastExit, Speed) != 0)
        return -5;

    // The ids are read in this order.
    XGoTradelane Info;
    Info.ObjectId = Self->get_id();
    Info.TradelaneRing1 = EntranceRing->get_id();
    Info.TradelaneRing2 = ExitRing->get_id();
    Info.bMidLane = bFastExit;
    LocalServer()->GoTradelane(GetPlayerConnectionId(), Info);

    // FUN_00515890's result is not used.
    FClientGameobj* const EntranceGo = ClientObjDb_FindObject(EntranceRing->get_id(), static_cast<int>(EClientGameobjKind::Solar));
    FClientGameobj* const ExitGo = ClientObjDb_FindObject(ExitRing->get_id(), static_cast<int>(EClientGameobjKind::Solar));
    TradeLaneShipGoHandler(this, EntranceGo, ExitGo);
    return 0;
}

int FClientShipGameobj::stop_tradelane()
{
    // LAB_00546f80 (IObjAffect slot 26). No null test on the narrowed CShip.
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    Ship->stop_tradelane();

    // The ship's own behavior manager (not null-tested) hears event 4 -- the same block the
    // server's notify_stop_tradelane builds.
    IBehaviorManager* const Behavior = static_cast<CEqObj*>(Ship)->get_behavior_interface();
    FBehaviorTradelaneEvent Block;
    Block.bEnteringLane = 0;
    Block.bExitRequested = 0;
    Block.bFastExit = 0;
    Block.Pad03 = 0;
    Block.Speed = 0.0f;
    Block.Field_0x08 = 0;
    Block.ShipId = get_id();
    Block.EntranceId = Ship->get_tradelane_entrance_ring();
    Block.ExitId = 0;
    FBehaviorManagerEvent Event;
    Event.Type = FBehaviorManagerEvent::kEventTradelane;
    Event.Data = &Block;
    Behavior->OnEvent(&Event);

    // Evaluated exit ring first, then entrance, then the id.
    unsigned const ExitId = Ship->get_tradelane_exit_ring();
    unsigned const EntranceId = Ship->get_tradelane_entrance_ring();
    unsigned const SelfId = get_id();
    LocalServer()->StopTradelane(GetPlayerConnectionId(), SelfId, EntranceId, ExitId);

    TradeLaneShipStop(this); // FUN_00515e20
    return 0;
}

int FClientShipGameobj::slot_6c(int ArgA, int ArgB)
{
    // FUN_00547250 (IObjAffect slot 27; ArgB is not read). The player's ship only: the voice
    // line for ArgA.
    (void)ArgB;
    if (GetPlayerObjRW() != this)
        return 0;
    unsigned VoiceId = 0;
    switch (ArgA)
    {
    case kShipVoiceDockTooFar:
        VoiceId = G_ShipVoiceDockTooFarId;
        break;
    case kShipVoiceTradeLaneDisrupted:
        VoiceId = G_ShipVoiceTradeLaneDisruptedId;
        break;
    case kShipVoiceFormationLost:
        VoiceId = G_ShipVoiceFormationLostId;
        break;
    default:
        return 0;
    }
    if (VoiceId != 0)
        NnVoiceEnqueue(VoiceId, 0);
    return 0;
}

void FClientShipGameobj::RequestReturned(int Result, int Code, int Extra)
{
    // FUN_00546d00
    if (PendingRequestCB == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s", kShipSourceFile, 0x863,
              "stale request detected");
        return;
    }
    if (!PendingRequestCB->OnResult(Result, Code, Extra))
        PendingRequestCB = nullptr;

    if (GetPlayerObjRW() != this)
        return;

    // The docking voice line.
    unsigned VoiceId = 0;
    if (Result == 0)
    {
        switch (Code)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
            VoiceId = G_ShipVoiceDockDeniedHostileId;
            break;
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
            VoiceId = G_ShipVoiceDockDeniedLockedId;
            break;
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            VoiceId = G_ShipVoiceCannotDockId;
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            VoiceId = G_ShipVoiceWaitingToDockId;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            VoiceId = G_ShipVoiceDockGrantedId;
            break;
        default:
            return;
        }
    }
    else if (Result == 2)
    {
        switch (Code)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            VoiceId = G_ShipVoiceCannotDockId;
            break;
        case DOCK_HOST_RESPONSE_PROCEED:
            VoiceId = G_ShipVoiceDockGrantedId;
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }
    if (VoiceId != 0)
        NnVoiceEnqueue(VoiceId, 0);
}

int FClientShipGameobj::launch_complete(unsigned BaseObjId)
{
    // LAB_005471f0: IServer::LaunchComplete.
    unsigned const SelfId = get_id();
    LocalServer()->LaunchComplete(BaseObjId, SelfId);
    return 0;
}

int FClientShipGameobj::jump_in_complete(unsigned SystemId)
{
    // LAB_00547220: IServer::JumpInComplete.
    unsigned const SelfId = get_id();
    LocalServer()->JumpInComplete(SystemId, SelfId);
    return 0;
}

void FClientShipGameobj::RequestLand(FClientGameobj* DockGo, unsigned const* BaseId)
{
    // FUN_00543b40
    ShipFlags |= kShipFlagLanding;

    if (DockGo != nullptr)
    {
        // Action_Land (FUN_00542b70) with the dock's object narrowed to a CEqObj (null
        // otherwise).
        CObject* const DockObject = DockGo->Object;
        CEqObj* Dock = nullptr;
        if (DockObject != nullptr &&
            (static_cast<unsigned>(DockObject->ObjectClass) & CObject::ClassSolar) == CObject::ClassSolar)
            Dock = static_cast<CEqObj*>(DockObject);
        Actions.add(new Action_Land(this, Dock));

        Vector Zero;
        Zero.x = 0.0f;
        Zero.y = 0.0f;
        Zero.z = 0.0f;
        static_cast<IObjAffect*>(this)->set_axis_throttle(Zero);

        // The camera only follows the watched player ship.
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
            return;

        // Unless the docking camera already has the view, it goes to the dock's "HPDockCam"
        // 'A' hardpoint (get_hardpoint returns 0 on success). A failed lookup leaves the camera
        // alone.
        if (!IsDockingCameraCurrent())
        {
            Transform Csys;
            Csys.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            Csys.Translation.x = 0.0f;
            Csys.Translation.y = 0.0f;
            Csys.Translation.z = 0.0f;
            char HardpointName[0x40];
            sprintf(HardpointName, "%s%c", "HPDockCam", 'A');
            if (DockGo->get_hardpoint(HardpointName, &Csys.Translation, &Csys.Rotation) == 0)
            {
                CloseRearAndTurretViewsForDocking();
                SetDockingCameraTransform(&Csys);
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
        if (*BaseId == 0)
        {
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s", kShipSourceFile, 0x2a8,
                  "Cannot land on BASE_ID_NONE");
        }
        SetPendingLandBase(BaseId);
        SetFadeImmediate(1.0f);
        return;
    }
    // Any other ship: slot 87 with true.
    MarkForRemoval(true);
}

void FClientGameobj::SetOwnerPlayer(unsigned PlayerId)
{
    // FUN_005397f0: no null test on the narrowed object.
    static_cast<CSimple*>(NarrowObject(this, CObject::ClassSimple))->SetOwnerPlayer(PlayerId);
}

void FClientShipGameobj::SetJumpState(int State)
{
    // FUN_005437d0. The player test is made afresh at every use, as retail does. No null test
    // on the narrowed CShip anywhere.
    switch (State)
    {
    case kJumpStateNone:
    {
        if (JumpEffect != nullptr)
        {
            delete JumpEffect;
            JumpEffect = nullptr;
        }
        // Leaving state 5 on the player's ship.
        if (JumpState == kJumpStateArrived &&
            static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_control_exclusion(0);
            G_bNnScreenUp = false; // DAT_0067dcc8
        }
        break;
    }
    case kJumpStateJumpOut:
    {
        if (JumpEffect != nullptr)
            JumpEffect->StartJumpOut(); // FUN_00503ea0
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
            RequestSpaceCameraMode("player");
        // Control exclusion 7 (after a 0 when 7 is already set).
        if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
        {
            CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
            if (Ship->is_control_excluded(7))
                Ship->set_control_exclusion(0);
            Ship->set_control_exclusion(7);
            G_bNnScreenUp = true; // DAT_0067dcc8
        }
        // Every ship drops its target.
        static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_target(nullptr);
        break;
    }
    case kJumpStateJumpOutTunnel:
    {
        if (JumpEffect != nullptr)
            JumpEffect->EnterTunnel(); // FUN_00504210
        IAction* const JumpOut = Actions.find("JumpOut");
        if (JumpOut != nullptr)
            Actions.remove(JumpOut);
        // Any ship but the player's is removed; in single player its CShip also gets an
        // AddRef/Release probe, and -- when that Release does not return 1 -- no owner and no
        // control exclusion.
        if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
        {
            MarkForRemoval(true);
            if (SinglePlayer())
            {
                CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
                Ship->bJumpedOut = 1;               // +0x214
                Ship->AddRef();
                if (Ship->Release() != 1)
                {
                    Ship->SetOwnerPlayer(0);
                    Ship->set_control_exclusion(0);
                }
            }
        }
        break;
    }
    case kJumpStateJumpInTunnel:
    {
        // Retail first calls the effect's hook, which the linker folded into an empty function
        // (0x00401e90) -- nothing to do. The destination system (+0xa4) becomes the pending
        // jump system (FUN_00548ed0).
        if (JumpEffect != nullptr)
        {
            unsigned const DestSystem = JumpEffect->DestSystem;
            SetPendingJumpSystem(&DestSystem, false);
        }
        break;
    }
    case kJumpStateJumpIn:
    {
        // The player's character jumps in at the effect's exit frame and the effect's jump-in
        // hook runs; any other ship is just beamed there.
        FJumpShipEffect* const Effect = JumpEffect;
        if (Effect != nullptr)
        {
            if (get_id() == GetPlayerCharacterId())
            {
                float const Speed = Effect->JumpInTime;
                static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))
                    ->jump_in(static_cast<IObjRW*>(this), Effect->JumpInPosition,
                              Effect->JumpInOrientation, Speed);
                JumpEffect->StartJumpIn();
            }
            else
            {
                NarrowObject(this, CObject::ClassShip)
                    ->beam_object(Effect->JumpInPosition, Effect->JumpInOrientation, false);
            }
        }
        static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->set_target(nullptr);
        bJumpInReady = 0;
        break;
    }
    case kJumpStateArrived:
    {
        // FUN_00504640 with no null test; the player's character gets the arrival caption
        // (FUN_0045b310).
        JumpEffect->FinishJump();
        if (get_id() == GetPlayerCharacterId())
            NnArrivalTextShow();
        break;
    }
    default:
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s", kShipSourceFile, 0x272,
              "invalid jump state set in ship");
        break;
    }

    if (JumpEffect != nullptr)
        JumpEffect->Clock = 0.0f;
    JumpState = State;
}

void FClientShipGameobj::BeginJumpOut(FClientGameobj* Gate)
{
    // FUN_00543530
    if (JumpEffect != nullptr)
    {
        delete JumpEffect;
        JumpEffect = nullptr;
    }
    // operator new(0xdc) + FUN_00503440; null on a failed new.
    JumpEffect = new (std::nothrow) FJumpShipEffect(this, static_cast<FClientSolarGameobj*>(Gate));

    unsigned GateType = 0;
    if (Gate != nullptr)
        Gate->get_type(GateType);

    SetJumpState(kJumpStateJumpOut);

    // Action_JumpOut (FUN_00542f10); the effect is not null-tested.
    Actions.add(new Action_JumpOut(this, JumpEffect->JumpOutTime,
                                   GateType));
}

void FClientShipGameobj::BeginJumpIn(Vector const* Pos, Matrix const* Orient)
{
    // FUN_00543630
    bJumpInReady = 1;

    // The player's ship: its effect takes the exit frame and the active camera's cut flag is
    // raised (FUN_0054bd50). Retail writes through the effect with no test (FUN_00543630); a
    // switch-in through a gate that no jump out started has none, and the port then leaves the
    // ship alone.
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW())
    {
        FJumpShipEffect* const Effect = JumpEffect;
        if (Effect == nullptr)
            return;
        Effect->JumpInPosition = *Pos;
        Effect->JumpInOrientation = *Orient;
        RaiseActiveSpaceCameraCut();
        return;
    }

    // Any other ship gets a fresh no-gate effect (FUN_005038c0; not null-tested).
    if (JumpEffect != nullptr)
    {
        delete JumpEffect;
        JumpEffect = nullptr;
    }
    JumpEffect = new (std::nothrow) FJumpShipEffect(this);
    FJumpShipEffect* const Effect = JumpEffect;
    Effect->JumpInPosition = *Pos;
    Effect->JumpInOrientation = *Orient;
    SetJumpState(kJumpStateJumpIn);
}

void FClientShipGameobj::RequestSystemSwitch(FClientGameobj* Gate)
{
    // FUN_00543750: no null test on the narrowed gate.
    CSolar const* const Solar = static_cast<CSolar const*>(NarrowObject(Gate, CObject::ClassSolar));
    unsigned const DestSystem = Solar->DestSystem;
    SetPendingJumpSystem(&DestSystem, false);
}

void FClientShipGameobj::AirlockIn(Vector const& Pos, Matrix const& Orient)
{
    // FUN_005437a0: no null test on the narrowed object.
    static_cast<CShip*>(NarrowObject(this, CObject::ClassShip))->airlock_in(Pos, Orient);
}

// The launch camera's Csys: the orientation followed directly by the position --
// FUN_0054bb90's twelve floats.
static_assert(offsetof(Transform, Translation) == 0x24, "Csys12: position after 3x3");
static_assert(sizeof(Transform) == 0x30, "Csys12: twelve floats");

void FClientShipGameobj::LaunchFromDock(FClientGameobj* DockGo, int LaunchIndex)
{
    // FUN_00543d50
    if (get_id() != GetPlayerCharacterId())
        return;

    CEqObj* DockEqObj = nullptr;
    if (DockGo != nullptr)
    {
        CObject* const DockObj = DockGo->Object;
        if (DockObj != nullptr &&
            (static_cast<unsigned>(DockObj->ObjectClass) & CObject::ClassEqObj) == CObject::ClassEqObj)
            DockEqObj = static_cast<CEqObj*>(DockObj);
    }

    // No null test on the narrowed CShip.
    CShip* const Ship = static_cast<CShip*>(NarrowObject(this, CObject::ClassShip));
    Ship->launch(this, DockEqObj, LaunchIndex);

    StarSysSuppressPlayerCollisions(7.0);

    // The camera only follows the watched player ship.
    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
        return;

    // Initialised once, before the first lookup. Both get_hardpoint calls write into the same
    // pair, so a failed first lookup leaves whatever it wrote for the second.
    Transform Csys;
    Csys.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    Csys.Translation.x = 0.0f;
    Csys.Translation.y = 0.0f;
    Csys.Translation.z = 0.0f;

    char HardpointName[0x40];
    int const Suffix = LaunchIndex + 'A';
    sprintf(HardpointName, "%s%c", "HPLaunchCam", Suffix);

    // 0 is success. No null test on the dock here.
    bool bFound = DockGo->get_hardpoint(HardpointName, &Csys.Translation, &Csys.Rotation) == 0;
    if (!bFound)
    {
        sprintf(HardpointName, "%s%c", "HPDockCam", Suffix);
        bFound = DockGo->get_hardpoint(HardpointName, &Csys.Translation, &Csys.Rotation) == 0;
    }

    CloseRearAndTurretViewsForDocking(); // on both arms
    if (bFound)
    {
        SetDockingCameraTransform(&Csys);
    }
    else
    {
        RequestSpaceCameraMode("player");
    }
}

void CloseRearAndTurretViewsForDocking()
{
    // FUN_00549e30. DAT_00674aa0 is read twice with no null test; each byte is compared with 1.
    if (GetHudStatus()->bRearView == 1)
        HudPostCommand(USER_REARVIEW_CAMERA_MODE_OFF, 0);
    if (GetHudStatus()->bTurretView == 1)
        HudPostCommand(USER_AUTO_TURRET, 0);
}
