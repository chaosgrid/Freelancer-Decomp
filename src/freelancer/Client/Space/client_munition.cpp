// The projectile game objects (munition, beam, mine, countermeasure, guided), the loot game
// object and the watch list of game objects the HUD reads.
//
// The classes are declared in client_gameobj.h; the base classes are in client_gameobj.cpp.
//
// Retail: freelancer.exe, Client\space\Munition.cpp and Loot.cpp.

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

// ===========================================================================
// Projectile
// ===========================================================================

FClientProjectileGameobj::FClientProjectileGameobj(EClientGameobjKind Kind)
    : FClientSimpleGameobj(Kind)
{
    // FUN_00542550
    ConstEffectDelay = -1.0f;
    OneShotCompanion.EffectArch = nullptr;
    OneShotCompanion.Sound = nullptr;
    OneShotCompanion.Effect = nullptr;
    OneShotCompanion.Light = nullptr;
}

FClientProjectileGameobj::~FClientProjectileGameobj()
{
    // FUN_005425f0: retail releases the companion in the destructor body and again in the
    // member's own destructor.
    CliEffectCompanionClear(&OneShotCompanion);
    CliEffectCompanionClear(&OneShotCompanion);
}

namespace
{
    // The const_effect start shared by Projectile slots 92 and 93: the effect under the
    // companion's +0x58 id, into OneShotCompanion. The id is tested for emptiness first, as
    // both slots do right before the call.
    void ProjectileStartConstEffect(FClientProjectileGameobj* Self, ID_String const* Effect,
                                    long EngineIndex, Transform const& Xform)
    {
        if (Effect->IsEmpty())
            return;
        CliCreateEffectOneShot(FindEffectArch(&Effect->Id), Self, EngineIndex,
                               &Xform,
                               &Self->OneShotCompanion);
    }
}

void FClientProjectileGameobj::PostCreateInit()
{
    // FUN_005426e0
    FClientGameobj::PostCreateInit();
    // No null test on the narrowed object.
    Archetype::ICliObj* const Companion = NarrowObject(this, CObject::ClassProjectile)->Archetype->Companion;
    ID_String const* const Effect = Archetype::CliProjConstEffect(Companion);
    if (Effect->IsEmpty())
        return;
    // A delay other than exactly 0 (NaN included) is armed.
    float const Delay = Archetype::CliProjConstEffectDelay(Companion);
    if (!(Delay == 0.0f))
    {
        ConstEffectDelay = Delay;
        return;
    }
    Transform Xform;
    GetConstEffectTransform(&Xform);
    long const EngineIndex = get_index();
    ProjectileStartConstEffect(this, Effect, EngineIndex, Xform);
}

void FClientProjectileGameobj::update(float Dt)
{
    // FUN_00542790
    if (IsDead())
        return;
    FClientGameobj::update(Dt);
    // A delay below 0 (or NaN) is not armed.
    if (!(ConstEffectDelay >= 0.0f))
        return;
    // Go on only at or below 0 (not NaN).
    ConstEffectDelay = ConstEffectDelay - Dt;
    if (!(ConstEffectDelay <= 0.0f))
        return;
    ConstEffectDelay = -1.0f;
    Transform Xform;
    GetConstEffectTransform(&Xform);
    // No null test on the narrowed object.
    Archetype::ICliObj* const Companion = NarrowObject(this, CObject::ClassProjectile)->Archetype->Companion;
    long const EngineIndex = get_index();
    ProjectileStartConstEffect(this, Archetype::CliProjConstEffect(Companion), EngineIndex,
                               Xform);
}

void FClientProjectileGameobj::OnSurfaceCollisionHit(FClientCollisionRecord const* Contact, void const* B,
                                       FClientGameobj* Other, void const* D)
{
    // FUN_0053d4f0: empty.
    (void)Contact;
    (void)B;
    (void)Other;
    (void)D;
}

void FClientProjectileGameobj::Explode(Vector const* Pos)
{
    // FUN_00542870
    CliEffectListRemove(&EffectList, &OneShotCompanion);
    FClientGameobj::Explode(Pos);
}

void FClientProjectileGameobj::GetConstEffectTransform(Transform* Out)
{
    // LAB_005428a0
    Out->Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    Out->Translation.x = 0.0f;
    Out->Translation.y = 0.0f;
    Out->Translation.z = 0.0f;
}

// ===========================================================================
// Munition
// ===========================================================================

FClientMunitionGameobj::FClientMunitionGameobj(EClientGameobjKind Kind)
    : FClientProjectileGameobj(Kind)
{
    // FUN_0052e100
}

FClientMunitionGameobj::~FClientMunitionGameobj()
{
    // The thunk FUN_0053d470 -> FUN_005425f0: nothing of its own.
}

void FClientMunitionGameobj::OnCollision(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other,
                                     void const* D)
{
    // FUN_0053ed80
    Other->OnMunitionHit(A, D, this);
    ReportCollisionToServer(A, B, Other, D);
}

// ===========================================================================
// Beam
// ===========================================================================

FClientBeamGameobj::FClientBeamGameobj()
    : FClientMunitionGameobj(EClientGameobjKind::Beam)
{
    // Inlined in FUN_0052dde0. FUN_005154a0 with four nulls.
    Companion.EffectArch = nullptr;
    Companion.Sound = nullptr;
    Companion.Effect = nullptr;
    Companion.Light = nullptr;
    BeamAlloc = nullptr;
}

FClientBeamGameobj::~FClientBeamGameobj()
{
    // FUN_0053f1e0: the companion is released, then the beam effect, then the companion again
    // by its member destructor.
    CliEffectCompanionClear(&Companion);
    if (BeamAlloc != nullptr)
    {
        BeamAlloc->Release();
        BeamAlloc = nullptr;
    }
    CliEffectCompanionClear(&Companion);
}

void FClientBeamGameobj::create(Archetype::Root* Arch)
{
    // FUN_0053f2f0. No null test on the narrowed object.
    CreateOfClass(CObject::ClassBeam, Arch);
    NarrowObject(this, CObject::ClassBeam)->open(Arch);
}

bool FClientBeamGameobj::find(unsigned const& Id)
{
    // FUN_0053f330
    (void)Id;
    return false;
}

void FClientBeamGameobj::update(float Dt)
{
    // LAB_0053f610
    FClientProjectileGameobj::update(Dt);
    // No null test; result dropped.
    NarrowObject(this, CObject::ClassProjectile)->update(Dt, CObject::UPDATE_DEFAULT);
    if (IsExploding())
        return;
    // A NaN life also expires the beam.
    CProjectile const* const Projectile = static_cast<CProjectile const*>(NarrowObject(this, CObject::ClassProjectile));
    if (!(Projectile->Lifetime >= 0.0f))
        MarkForRemoval(true);
}

void FClientBeamGameobj::OnCollision(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other,
                                 void const* D)
{
    // LAB_0053f690
    if (IsExploding())
        return;
    Other->OnMunitionHit(A, D, this);
    ReportCollisionToServer(A, B, Other, D);
    bool const bOtherIsPlayer = static_cast<IObjRW*>(Other) == GetPlayerObjRW();
    // The CBeam's velocity (+0xf8) zeroed -- no null test.
    CBeam* const BeamObj = static_cast<CBeam*>(NarrowObject(this, CObject::ClassBeam));
    BeamObj->Velocity.x = 0.0f;
    BeamObj->Velocity.y = 0.0f;
    BeamObj->Velocity.z = 0.0f;
    if (BeamAlloc != nullptr)
    {
        BeamAlloc->SetHitFlags(true, bOtherIsPlayer); // FUN_004fc8f0
        BeamAlloc->Release();
        BeamAlloc = nullptr;
    }
    CliEffectListRemove(&EffectList, &Companion);
    FClientProjectileGameobj::Explode(&A->Point);
}

void FClientBeamGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_0053f780: empty.
    (void)A;
    (void)B;
    (void)Munition;
}

void FClientBeamGameobj::ReportCollisionToServer(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other,
                                 void const* D)
{
    // LAB_0053f790. B is not read.
    (void)B;
    // In multiplayer only the player's own shots report (owner against DAT_00673378; no null
    // test on the narrowed object).
    if (!SinglePlayer())
    {
        CProjectile const* const Shot = static_cast<CProjectile const*>(NarrowObject(this, CObject::ClassProjectile));
        if (Shot->OwnerId != GetPlayerCharacterId())
            return;
    }
    CObject* const Obj = NarrowObject(this, CObject::ClassProjectile);
    Vector const* const HitPos = &A->Point;
    SSPMunitionCollisionInfo Info;
    Info.ProjectileArchId = Obj->Archetype->Nickname.Id;
    Info.AttackerId = static_cast<CProjectile const*>(Obj)->OwnerId;
    Info.ObjectId = Other->get_id();
    // The low word of D, the sub-object that was hit. Retail never writes +0x0e.
    Info.SubObjId = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(D));
    Info.Pad_0x0e = 0;
    std::memcpy(&Info.HitPosX, &HitPos->x, sizeof(float));
    std::memcpy(&Info.HitPosY, &HitPos->y, sizeof(float));
    std::memcpy(&Info.HitPosZ, &HitPos->z, sizeof(float));
    // IServer slot 53, no null test.
    LocalServer()->SPMunitionCollision(Info, GetPlayerConnectionId());
}

unsigned FClientBeamGameobj::GetTypeBits() const
{
    // LAB_0052e130
    return OBJ_BULLET;
}

// ===========================================================================
// Mine / CounterMeasure / Guided / Loot -- shared bodies
// ===========================================================================

namespace
{
    // .rdata:005df7e0 / 005df858 -- the FDUMP file arguments of Loot slot 92 and Guided slot
    // 112.
    char const kLootSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Loot.cpp";
    char const kMunitionSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\Munition.cpp";

    // The object-update tail of Loot / Mine / Guided / CounterMeasure slot 93. This
    // connection's own object runs UPDATE_DEFAULT; anyone else's runs UPDATE_DUMB, and only in
    // multiplayer. A failed owner narrow counts as this connection's. The Mask-narrowed object
    // is used with no null test.
    void GameobjOwnerUpdate(FClientGameobj* Self, unsigned Mask, float Dt)
    {
        CObject* const Owned = NarrowObject(Self, CObject::ClassSimple);
        unsigned const Owner = (Owned != nullptr) ? static_cast<CSimple const*>(Owned)->OwnerPlayer
                                                  : GetPlayerConnectionId();
        if (Owner == GetPlayerConnectionId())
        {
            NarrowObject(Self, Mask)->update(Dt, CObject::UPDATE_DEFAULT);
            return;
        }
        if (SinglePlayer())
            return;
        NarrowObject(Self, Mask)->update(Dt, CObject::UPDATE_DUMB);
    }

    // FUN_0053ea60 (Dt unread) -- Mine, CounterMeasure and Guided slot 110. Only an
    // exactly-zero +0x34 goes on (NaN does not).
    void ProjectileLazyNebula(FClientGameobj* Self)
    {
        if (!(Self->NebulaUpdateTimer == 0.0f))
            return;
        FNebulaEffect* const Nebula = StarSysFindNebula(&Self->get_position(), &Self->NebulaFogFactor, nullptr);
        Self->CurrentNebula = Nebula;
        Self->NebulaUpdateTimer = 1.0f;
    }

    // LAB_0053eaa0 -- Mine and Guided slot 105: only a munition whose object is a CBeam goes on
    // to GameObject's slot 105.
    bool IsBeamMunition(FClientGameobj const* Munition)
    {
        if (Munition == nullptr)
            return false;
        return NarrowObject(Munition, CObject::ClassBeam) != nullptr;
    }
}

// ---- Mine ------------------------------------------------------------------

FClientMineGameobj::FClientMineGameobj()
    : FClientProjectileGameobj(EClientGameobjKind::Mine)
{
    // Inlined in FUN_0053ca40.
}

FClientMineGameobj::~FClientMineGameobj()
{
    // FUN_0053d440: Projectile's body; nothing of Mine's own.
}

Vector FClientMineGameobj::get_velocity() const
{
    // LAB_0053eae0: a destroyed mine (Flags bit 2) answers {0,0,0}.
    if ((Flags & 4u) != 0)
    {
        Vector Zero;
        Zero.x = 0.0f;
        Zero.y = 0.0f;
        Zero.z = 0.0f;
        return Zero;
    }
    return IObjInspectImpl::get_velocity();
}

void FClientMineGameobj::create(Archetype::Root* Arch)
{
    // FUN_0053e930
    CreateOfClass(CObject::ClassMine, Arch);
    NarrowObject(this, CObject::ClassMine)->open(Arch);
}

bool FClientMineGameobj::find(unsigned const& Id)
{
    // FUN_0053e970
    Object = CObject::Find(Id, CObject::ClassMine);
    advise(true);
    return Object != nullptr;
}

void FClientMineGameobj::update(float Dt)
{
    // FUN_0053e9a0
    FClientProjectileGameobj::update(Dt);
    GameobjOwnerUpdate(this, CObject::ClassMine, Dt);
}

void FClientMineGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_0053eaa0
    if (!IsBeamMunition(Munition))
        return;
    FClientGameobj::OnMunitionHit(A, B, Munition);
}

void FClientMineGameobj::UpdateNebula(float Dt)
{
    // FUN_0053ea60
    (void)Dt;
    ProjectileLazyNebula(this);
}

// ---- CounterMeasure ----------------------------------------------------------

FClientCounterMeasureGameobj::FClientCounterMeasureGameobj()
    : FClientProjectileGameobj(EClientGameobjKind::CounterMeasure)
{
    // Inlined in FUN_0053cd70.
}

FClientCounterMeasureGameobj::~FClientCounterMeasureGameobj()
{
    // FUN_0053d440: Projectile's body.
}

void FClientCounterMeasureGameobj::create(Archetype::Root* Arch)
{
    // FUN_0052ff90
    CreateOfClass(CObject::ClassCounterMeasure, Arch);
    NarrowObject(this, CObject::ClassCounterMeasure)->open(Arch);
}

bool FClientCounterMeasureGameobj::find(unsigned const& Id)
{
    // FUN_0052ffd0
    Object = CObject::Find(Id, CObject::ClassCounterMeasure);
    advise(true);
    return Object != nullptr;
}

void FClientCounterMeasureGameobj::update(float Dt)
{
    // FUN_00530000
    FClientProjectileGameobj::update(Dt);
    GameobjOwnerUpdate(this, CObject::ClassCounterMeasure, Dt);
}

void FClientCounterMeasureGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_0053f780: empty.
    (void)A;
    (void)B;
    (void)Munition;
}

void FClientCounterMeasureGameobj::UpdateNebula(float Dt)
{
    // FUN_0053ea60
    (void)Dt;
    ProjectileLazyNebula(this);
}

// ---- Guided ----------------------------------------------------------------

FClientGuidedGameobj::FClientGuidedGameobj()
    : FClientMunitionGameobj(EClientGameobjKind::Guided)
{
    // Inlined in FUN_0053d080: Projectile's ctor; Munition's ctor FUN_0052e100 adds only its
    // vtables, which Guided's overwrite at once.
}

FClientGuidedGameobj::~FClientGuidedGameobj()
{
    // FUN_0053d440: Projectile's body.
}

void FClientGuidedGameobj::create(Archetype::Root* Arch)
{
    // FUN_0053ec30
    CreateOfClass(CObject::ClassGuided, Arch);
    NarrowObject(this, CObject::ClassGuided)->open(Arch);
}

bool FClientGuidedGameobj::find(unsigned const& Id)
{
    // FUN_0053ec70
    Object = CObject::Find(Id, CObject::ClassGuided);
    advise(true);
    return Object != nullptr;
}

void FClientGuidedGameobj::update(float Dt)
{
    // FUN_0053ecb0
    FClientProjectileGameobj::update(Dt);
    GameobjOwnerUpdate(this, CObject::ClassGuided, Dt);
}

void FClientGuidedGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_0053eaa0 -- Mine's slot 105.
    if (!IsBeamMunition(Munition))
        return;
    FClientGameobj::OnMunitionHit(A, B, Munition);
}

void FClientGuidedGameobj::ReportCollisionToServer(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other,
                                   void const* D)
{
    // LAB_0053ee00. B is not read.
    (void)B;
    // In multiplayer only a collision with an object this connection owns reports.
    if (!SinglePlayer())
    {
        CObject* const OtherObj = NarrowObject(Other, CObject::ClassSimple);
        unsigned const Owner = (OtherObj != nullptr)
                                   ? static_cast<CSimple const*>(OtherObj)->OwnerPlayer
                                   : GetPlayerConnectionId();
        if (Owner != GetPlayerConnectionId())
            return;
    }
    // No null test on the narrowed object.
    CObject* const Obj = NarrowObject(this, CObject::ClassProjectile);
    Vector const* const HitPos = &A->Point;
    SSPMunitionCollisionInfo Info;
    Info.AttackerId = static_cast<CProjectile const*>(Obj)->OwnerId;
    Info.ProjectileArchId = Obj->Archetype->Nickname.Id;
    Info.ObjectId = Other->get_id();
    Info.SubObjId = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(D));
    Info.Pad_0x0e = 0; // retail never writes +0x0e
    std::memcpy(&Info.HitPosX, &HitPos->x, sizeof(float));
    std::memcpy(&Info.HitPosY, &HitPos->y, sizeof(float));
    std::memcpy(&Info.HitPosZ, &HitPos->z, sizeof(float));
    LocalServer()->SPMunitionCollision(Info, GetPlayerConnectionId());
}

void FClientGuidedGameobj::Explode(Vector const* Pos)
{
    // FUN_0053edc0. The const_effect particle is let go (no owner, no part) at this gameobj's
    // frame. Slot 4 (get_orientation) is ICF-folded with slot 3 (get_transform) in retail
    // (both are Common 0x5F1F0), so the pointer it hands over is the object's whole Transform.
    FEffectBase* const Particle = OneShotCompanion.Effect;
    if (Particle != nullptr)
    {
        Transform const& Frame = get_transform();
        Particle->Attach(nullptr, -1, &Frame);
    }
    FClientProjectileGameobj::Explode(Pos);
}

void FClientGuidedGameobj::UpdateNebula(float Dt)
{
    // FUN_0053ea60
    (void)Dt;
    ProjectileLazyNebula(this);
}

unsigned FClientGuidedGameobj::GetTypeBits() const
{
    // LAB_0053d430
    return OBJ_GUIDED;
}

void FClientGuidedGameobj::GetConstEffectTransform(Transform* Out)
{
    // LAB_0053f030
    Transform Local;
    Local.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    Local.Translation.x = 0.0f;
    Local.Translation.y = 0.0f;
    Local.Translation.z = 0.0f;

    // The CliMunition companion's HP_trail_parent (+0x60); no null test on the narrowed
    // object.
    char const* const TrailParent =
        Archetype::CliMunitionHpTrailParent(NarrowObject(this, CObject::ClassProjectile)->Archetype->Companion);
    if (TrailParent[0] != '\0')
    {
        long Handle = -1;
        HardpointInfo Hp;
        if (FindHardpoint_PS(get_index(), TrailParent, Handle, Hp))
        {
            // The renderer is not asked.
            Local.Translation = Hp.Position;
            Local.Rotation = Hp.Orient;
            *Out = Local;
            return;
        }
        // The text is read again for the error; then on to the renderer.
        char const* const TrailParentAgain =
            Archetype::CliMunitionHpTrailParent(NarrowObject(this, CObject::ClassProjectile)->Archetype->Companion);
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s: Missing HP_trail_parent(%s).",
              kMunitionSourceFile, 0xe1, Object->get_archetype()->Nickname.get_string(),
              TrailParentAgain);
    }

    // The archetype mesh's bounds on the renderer: when both answer, the translation is
    // {centre x, centre y, extents[4]}.
    float Extents[6];
    const ArchetypeIndex MeshId =
        (Object->get_archetype()->EngineIndex);
    if (DALib::g_Renderer->GetBounds(MeshId, 1.0f, Extents) != 0)
    {
        Vector Center;
        const ArchetypeIndex MeshIdAgain =
            (Object->get_archetype()->EngineIndex);
        if (DALib::g_Renderer->GetCentroid(MeshIdAgain, 1.0f, &Center) != 0)
        {
            Local.Translation.x = Center.x;
            Local.Translation.y = Center.y;
            Local.Translation.z = Extents[4];
        }
    }
    *Out = Local;
}

int FClientGuidedGameobj::set_target(IObjRW* Target, unsigned short SubTarget, int SourceClient)
{
    // LAB_0053eed0 (`this` is the IObjAffect sub-object in retail). The narrowed object is
    // used with no null test.
    CGuided* const Guided = static_cast<CGuided*>(NarrowObject(this, CObject::ClassGuided));
    // A munition with no seeker (+0x90) answers -3.
    Archetype::Munition const* const MunArch =
        static_cast<Archetype::Munition const*>(Guided->Archetype);
    if (MunArch->Seeker == 0)
        return -3;

    // The watcher (+0xf0) holds the target's Watchable, IObjRW + 8.
    Watchable const* const Watched = Guided->TargetWatch.target();
    IObjRW const* const Current =
        (Watched != nullptr)
            ? reinterpret_cast<IObjRW const*>(reinterpret_cast<unsigned char const*>(Watched) - 8)
            : nullptr;
    if (Current == Target && Guided->SubTarget == SubTarget)
        return 0;

    bool const bOwnRequest =
        (SourceClient == -1) || (static_cast<unsigned>(SourceClient) == GetPlayerConnectionId());
    // In single player a foreign request changes nothing.
    if (SinglePlayer() && !bOwnRequest)
        return 0;

    // The seeker is re-read before each of the two stores.
    if (static_cast<Archetype::Munition const*>(Guided->Archetype)->Seeker != 0)
    {
        Watchable const* const NewWatched =
            (Target != nullptr) ? reinterpret_cast<Watchable const*>(
                                      reinterpret_cast<unsigned char const*>(Target) + 8)
                                : nullptr;
        Guided->TargetWatch.set(NewWatched);
    }
    if (static_cast<Archetype::Munition const*>(Guided->Archetype)->Seeker != 0)
        Guided->SubTarget = SubTarget;

    // This connection's request goes to the server (IServer slot 4). Retail never writes the
    // pad words.
    if (bOwnRequest)
    {
        XSetTarget Info;
        Info.ObjectId = get_id();
        Info.SubObjId = SUBOBJ_ID_NONE;
        Info.Pad_0x06 = 0;
        Info.TargetObjectId = (Target != nullptr) ? Target->get_id() : 0u;
        Info.TargetSubObjId = SubTarget;
        Info.Pad_0x0e = 0;
        LocalServer()->SetTarget(GetPlayerConnectionId(), Info);
    }
    return 0;
}

// ---- Loot ------------------------------------------------------------------

FClientLootGameobj::FClientLootGameobj()
    : FClientSimpleGameobj(EClientGameobjKind::Loot)
{
    // FUN_0053e470
    TractoredExplosionArch = nullptr;
}

FClientLootGameobj::~FClientLootGameobj()
{
    // FUN_0053e4e0 (ESI = this + 0xc).
    if (TractoredExplosionArch != nullptr)
        ExplosionArchRelease(TractoredExplosionArch);
}

void FClientLootGameobj::create(Archetype::Root* Arch)
{
    // LAB_0053e550
    CreateOfClass(CObject::ClassLoot, Arch);
    NarrowObject(this, CObject::ClassLoot)->open(Arch);
}

bool FClientLootGameobj::find(unsigned const& Id)
{
    // LAB_0053e5a0
    Object = CObject::Find(Id, CObject::ClassLoot);
    advise(true);
    return Object != nullptr;
}

void FClientLootGameobj::PostCreateInit()
{
    // LAB_0053e5e0
    FClientGameobj::PostCreateInit();
    // The crate's +0x68 tractored_explosion; no null test on the narrowed object.
    Archetype::Equipment const* const Crate =
        static_cast<Archetype::Equipment const*>(NarrowObject(this, CObject::ClassLoot)->get_archetype());
    ID_String const* const ExplosionId = &Crate->TractoredExplosion;
    if (!ExplosionId->IsEmpty())
    {
        TractoredExplosionArch = Archetype::GetExplosion(*ExplosionId);
        if (TractoredExplosionArch != nullptr)
        {
            ExplosionArchAddRef(TractoredExplosionArch);
        }
        else
        {
            // The id's string is fetched first.
            char const* const ExplName = ExplosionId->get_string();
            char const* const ArchName = Object->get_archetype()->Nickname.get_string();
            FDUMP(kFdumpWarning,
                  "%s(%d) : *** WARNING: Archtype(%s) tractored_explosion(%s) not found.",
                  kLootSourceFile, 0x47, ArchName, ExplName);
        }
    }
    // FUN_005553b0
    FNebulaEffect* const Nebula =
        StarSysFindNebula(&get_position(), &NebulaFogFactor, nullptr);
    CurrentNebula = Nebula;
}

void FClientLootGameobj::update(float Dt)
{
    // FUN_0053e6a0
    FClientGameobj::update(Dt);
    GameobjOwnerUpdate(this, CObject::ClassLoot, Dt);
}

void FClientLootGameobj::ApplyDamageList(DamageList const& Damage)
{
    // FUN_0053e770: multiplayer only.
    if (SinglePlayer())
        return;
    for (std::list<DamageEntry>::const_iterator It = Damage.Entries.begin();
         It != Damage.Entries.end(); ++It)
    {
        if (It->SubObjId == SUBOBJ_ID_ROOT)
        {
            static_cast<CSimple*>(NarrowObject(this, CObject::ClassLoot))->set_hit_pts(It->HitPts);
            continue;
        }
        // Any other entry: only a value above 0 becomes the contents' hit points; 0, below and
        // NaN cost a unit and refill from the contents archetype's hit_pts.
        CLoot* const Loot = static_cast<CLoot*>(NarrowObject(this, CObject::ClassLoot));
        if (It->HitPts > 0.0f)
        {
            Loot->ContentsHitPts = It->HitPts;
        }
        else
        {
            Loot->Units = Loot->Units - 1u;
            Loot->ContentsHitPts = Loot->ContentsArch->HitPts;
        }
    }
}

void FClientLootGameobj::Destroy(int DestroyType)
{
    // LAB_0053e8a0
    if (DestroyType != DESTROY_TRACTORED)
    {
        FClientSimpleGameobj::Destroy(DestroyType);
        return;
    }
    // Tractored in.
    if (TractoredExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    Actions.add(Action_Explode::Create(TractoredExplosionArch, this, &get_position()));
}

namespace
{
    // DAT_0066d33c / DAT_0066d340. The static initialiser LAB_0045a7e0 allocates the empty
    // list head and registers LAB_0045a820 with atexit, which destroys every node's watcher
    // (FUN_005154f0) and frees the head; a static std::list does both.
    std::list<BaseWatcher> G_GameobjWatchList;

    // The IObjRW a list watcher points at: its Watchable sub-object sits at IObjRW+8, and a
    // watcher with nothing behind it compares as null.
    IObjRW const* WatchedGameobj(BaseWatcher const& Watcher)
    {
        Watchable const* const Target = Watcher.target();
        if (Target == nullptr)
            return nullptr;
        return reinterpret_cast<IObjRW const*>(reinterpret_cast<unsigned char const*>(Target) - 8);
    }

    // FUN_0045aa10(out, first, last, &Obj): the first node from first up to last whose
    // watched object equals Obj. Retail builds a temporary BaseWatcher on Obj for every node
    // and compares the two targets minus eight; comparing against Obj itself is the same test.
    std::list<BaseWatcher>::iterator FindWatchedGameobj(IObjRW const* Obj)
    {
        std::list<BaseWatcher>::iterator It = G_GameobjWatchList.begin();
        for (; It != G_GameobjWatchList.end(); ++It)
        {
            if (WatchedGameobj(*It) == Obj)
                break;
        }
        return It;
    }
}

void GameobjWatchListAdd(IObjRW* Obj)
{
    // FUN_0045a890: push_back unless already watched (FUN_0045aad0 is the node copy).
    if (FindWatchedGameobj(Obj) != G_GameobjWatchList.end())
        return;
    // BaseWatcher(IObjRW*) is not a Common export, so the node is default-constructed and then
    // pointed at Obj+8 the way that constructor does it (set on an empty watcher is
    // set_pointer).
    G_GameobjWatchList.emplace_back();
    if (Obj != nullptr)
    {
        Watchable const* const Target =
            reinterpret_cast<Watchable const*>(reinterpret_cast<unsigned char const*>(Obj) + 8);
        G_GameobjWatchList.back().set(Target);
    }
}

void GameobjWatchListRemove(IObjRW* Obj)
{
    // FUN_0045a990 (watcher release FUN_005154f0).
    std::list<BaseWatcher>::iterator const It = FindWatchedGameobj(Obj);
    if (It == G_GameobjWatchList.end())
        return;
    G_GameobjWatchList.erase(It);
}

std::list<BaseWatcher> const& GameobjWatchList()
{
    return G_GameobjWatchList;
}
