// The client game object base: FClientGameobj (the object every ship, solar, loot and
// projectile wraps), its effect list, FClientSimpleGameobj, and the explosion archetype
// reference counting.
//
// The classes are declared in client_gameobj.h. EquippedObj and Solar are in
// client_equipped_obj.cpp,
// the ship in client_ship_gameobj.cpp, projectiles, munitions and loot in client_munition.cpp;
// equipment effect wrappers are in Effects/client_equip_fx.cpp, drawing is in
// space_scene_obj_draw.cpp.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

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
    char const kGameobjSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gameobj.cpp";
}

// ===========================================================================
// GameObject effect list (+0x28)
// ===========================================================================

FGameobjEffectListStorage::FGameobjEffectListStorage(unsigned char InAllocatorByte)
{
    // Inlined in FUN_005392d0.
    AllocatorByte = InAllocatorByte;
    FEffectListNode* const NewHead =
        static_cast<FEffectListNode*>(::operator new(sizeof(FEffectListNode)));
    NewHead->Next = NewHead;
    NewHead->Prev = NewHead;
    Head = NewHead;
    Count = 0;
}

FEffectListNode* FGameobjEffectListStorage::Erase(FEffectListNode* Where)
{
    // FUN_0053aab0. Next is read before the unlink; the companion teardown is FUN_00502d90's
    // sequence inlined.
    FEffectListNode* const Node = Where;
    FEffectListNode* const Next = Node->Next;
    Node->Prev->Next = Node->Next;
    Node->Next->Prev = Node->Prev;
    CliEffectCompanionClear(&Node->Companion);
    ::operator delete(Node);
    Count = Count - 1;
    return Next;
}

FGameobjEffectListStorage::~FGameobjEffectListStorage()
{
    // FUN_0053aa40 (also inlined in FUN_005393e0 and FUN_005394b0).
    FEffectListNode* const ListHead = Head;
    FEffectListNode* Node = ListHead->Next;
    while (Node != ListHead)
        Node = Erase(Node);
    ::operator delete(Head);
    Head = nullptr;
    Count = 0;
}

FGameobjEffectList::~FGameobjEffectList()
{
    // FUN_005393e0: FUN_004fd0d0(0) under EH state 0 (its unwind action is FUN_0053aa40, the
    // storage destructor), then the storage destructor (the base) on the normal path.
    CliEffectListClear(this, nullptr);
}

void FClientGameobj::CreateOfClass(CObject::Class ObjectClass, Archetype::Root* Arch)
{
    // FUN_00539bc0. create_instance's return value is dropped (the engine stores the id at
    // CObject+4 through IEngineInstance::initialize_instance). No null tests. open is NOT part
    // of it -- the caller does that afterwards.
    Object = CObject::Alloc(ObjectClass);
    Arch->create_instance(static_cast<IEngineInstance*>(Object));
    DALib::Engine->UpdateInstance(Object->EngineInstanceId, 0u,
                                  nullptr);
    advise(true);
}

// The create tail FUN_005477d0 (solar, 0x303) and LAB_00546550 (ship, 0x503) share. No
// null test on the narrowed object.
void CreateOpenConnect(FClientEquippedObj* Self, CObject::Class ObjectClass,
                       Archetype::Root* Arch)
{
    Self->CreateOfClass(ObjectClass, Arch);
    unsigned const Mask = static_cast<unsigned>(ObjectClass);
    NarrowObject(Self, Mask)->open(Arch);
    static_cast<CEqObj*>(NarrowObject(Self, Mask))->connect(static_cast<INotify*>(Self));
}

namespace
{
    // DAT_00613e60 (.data, 3; read only by FUN_00539f90): how many HitEffects slots it scans.
    constexpr int kHitEffectSlotCount = 3;
    // The replace-by-lowest ceiling (an immediate in FUN_00539f90).
    constexpr float kHitEffectReplaceCeiling = 100.0f;
    static_assert(sizeof(FClientGameobj::HitEffects) / sizeof(FClientGameobj::HitEffects[0]) ==
                      kHitEffectSlotCount,
                  "HitEffects holds DAT_00613e60 slots");

    // The companion of the object's archetype, or null -- CObject::get_archetype called twice
    // with a null test on the object and on the archetype, as slots 104 / 105 do.
    Archetype::ICliObj* CompanionOfObjectArchetype(CObject* Obj)
    {
        if (Obj == nullptr || Obj->get_archetype() == nullptr)
            return nullptr;
        return Obj->get_archetype()->Companion;
    }

    // The hit-effect placement shared by FUN_00539f90 and FUN_0053a230: GetDirectionMatrix on
    // {the object's orientation, zero translation} and the object-space direction; the result's
    // columns taken in the order 0, -2, 1; the object-space point as the translation. No null
    // test on the object.
    void BuildHitEffectTransform(Transform* Out, CObject* Obj, Vector const& Direction,
                                 Vector const& LocalPos)
    {
        Transform Basis;
        Basis.Rotation = Obj->Orientation;
        Basis.Translation.x = 0.0f;
        Basis.Translation.y = 0.0f;
        Basis.Translation.z = 0.0f;
        Vector Target;
        Target.x = Direction.x;
        Target.y = Direction.y;
        Target.z = Direction.z;
        Matrix const Facing = GetDirectionMatrix(Basis, Target);
        int Row = 0;
        for (Row = 0; Row < 3; ++Row)
        {
            Out->Rotation.E[Row][0] = Facing.E[Row][0];
            Out->Rotation.E[Row][1] = -Facing.E[Row][2];
            Out->Rotation.E[Row][2] = Facing.E[Row][1];
        }
        Out->Translation = LocalPos;
    }
}

// ===========================================================================
// GameObject
// ===========================================================================

FClientGameobj::FClientGameobj(EClientGameobjKind Kind)
    // The effect list is a member (EH state 1 -> 2); from here on an exception destroys it
    // through FUN_005393e0.
    : EffectList(static_cast<unsigned char>(static_cast<int>(Kind)))
{
    // FUN_005392d0. ListNext / ListPrev (+0x14 / +0x18), CachedAttitude (+0x9c) and
    // bWatchListed (+0xa8) are not written: the ObjDB link, FUN_0053a960 and the derived
    // constructors set them.
    unsigned char const KindByte = static_cast<unsigned char>(static_cast<int>(Kind));
    ManagerKind = Kind;

    // Only the low nibble of the flag byte is cleared; the rest keeps whatever the allocation
    // held.
    Flags = static_cast<unsigned char>(Flags & 0xf0u);
    NebulaUpdateTimer = 0.0f;
    CurrentNebula = nullptr;
    NebulaFogFactor = 0.0f;
    ExplosionArch = nullptr;
    // HudLabel: FUN_004144b0 -- FFontString's own constructor, run as a member.
    HudLabelSurfaceWidth = 0;
    SoundAllocatorByte = KindByte;
    SoundsBegin = nullptr;
    SoundsEnd = nullptr;
    SoundsCap = nullptr;
    bFactionDiscovered = 0;
    AttitudeCountdown = -1;
    HitEffects[0] = nullptr;
    HitEffects[1] = nullptr;
    HitEffects[2] = nullptr;
}

FClientGameobj::~FClientGameobj()
{
    // FUN_005394b0 (this = the CBase sub-object).
    HudLabel.ClearContents(); // FUN_004144f0

    // The count is taken once; a null begin counts as empty.
    int const SoundCount = (SoundsBegin == nullptr) ? 0 : static_cast<int>(SoundsEnd - SoundsBegin);
    for (int Index = 0; Index < SoundCount; ++Index)
    {
        ISoundSource* const Source = SoundsBegin[Index].Source;
        if (Source == nullptr)
            continue;
        Source->Stop();
        SoundsBegin[Index].Source->Release();
    }

    for (int Index = 0; Index < 3; ++Index)
    {
        FParticleEffect* const Effect = HitEffects[Index];
        if (Effect == nullptr)
            continue;
        Effect->FParticleEffect::Kill(); // vt+4 (LAB_004f84d0, shared by both particle vtables)
        HitEffects[Index]->Release();
        HitEffects[Index] = nullptr;
    }

    CliEffectListClear(&EffectList, nullptr);
    Actions.free();
    if (ExplosionArch != nullptr)
        ExplosionArchRelease(ExplosionArch);
    advise(false);
    if (Object != nullptr)
        Object->Release();

    ::operator delete(SoundsBegin);
    SoundsBegin = nullptr;
    SoundsEnd = nullptr;
    SoundsCap = nullptr;

    // The font string's own destructor, inlined in retail at this point. Called explicitly to
    // keep retail's order against the hand-written teardowns around it; ~FFontString then runs
    // on an empty string.
    HudLabel.Destroy();

    // Retail then inlines the effect list's destructor (FUN_005393e0) -- here
    // ~FGameobjEffectList, run as a member after ~FFontString (+0x48) and before ~ActionDB
    // (+0x20), the order retail's EH states give.
}

unsigned int const FClientGameobj::get_id() const
{
    // LAB_00524e70
    CObject* const Obj = NarrowObject(this, CObject::ClassSimple);
    if (Obj == nullptr)
        return 0;
    return static_cast<CSimple const*>(Obj)->Id;
}

bool FClientGameobj::IsExploding() const
{
    // LAB_00524e20
    return ((Flags >> 2) & 1u) != 0;
}

bool FClientGameobj::IsDead() const
{
    // LAB_00524e30
    return (Flags & 1u) != 0;
}

void FClientGameobj::MarkForRemoval(bool bValue)
{
    // FUN_00539c10: the object's collisions go off whatever the argument was.
    Flags = static_cast<unsigned char>((Flags & ~1u) | (static_cast<unsigned>(bValue) & 1u));
    if (Object != nullptr)
        Object->enable_collisions_r(false);
}

bool FClientGameobj::Slot160() const
{
    // LAB_00524e40
    return ((Flags >> 1) & 1u) != 0;
}

void FClientGameobj::Slot164(bool bValue)
{
    // LAB_00539c40
    Flags = static_cast<unsigned char>((Flags & ~2u) | ((static_cast<unsigned>(bValue) << 1) & 2u));
}

void FClientGameobj::create(Archetype::Root* Arch)
{
    // LAB_005396f0: FUN_00539bc0's body inlined with class 1.
    CreateOfClass(CObject::ClassObject, Arch);
}

void FClientGameobj::PostCreateInit()
{
    // FUN_00539740 -- no null tests on the object or its archetype.
    Archetype::Root* const Arch = Object->get_archetype();
    ID_String const* const ExplosionId = &Arch->ExplosionArch; // Arch+0x24

    if (!ExplosionId->IsEmpty())
    {
        ExplosionArch = Archetype::GetExplosion(*ExplosionId);
        if (ExplosionArch != nullptr)
        {
            ExplosionArchAddRef(ExplosionArch);
        }
        else
        {
            // The id's string is fetched first.
            char const* const ExplName = ExplosionId->get_string();
            char const* const ArchName = Object->get_archetype()->Nickname.get_string();
            FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Archtype(%s) explosion_arch(%s) not found.",
                  kGameobjSourceFile, 0x85, ArchName, ExplName);
        }
    }

    // get_type's result is not tested.
    uint Type = 0;
    get_type(Type);
    if ((Type & (OBJ_LOOT | OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK)) != 0u && bWatchListed != 0)
        GameobjWatchListAdd(this);
}

void FClientGameobj::update(float Dt)
{
    // FUN_00539c60
    Actions.update(Dt);
    UpdateNebula(Dt);
}

float FClientGameobj::GetPhysicalRadius(Vector& Center)
{
    // FUN_00539810: no null test.
    return Object->get_physical_radius_r(Center);
}

void FClientGameobj::PreSubmitDraw()
{
    // LAB_00401e90: empty.
}

unsigned FClientGameobj::GetNebula(unsigned* OutB)
{
    // LAB_00524e50
    memcpy(OutB, &NebulaFogFactor, sizeof(float));
    return static_cast<unsigned>(reinterpret_cast<uintptr_t>(CurrentNebula));
}

void FClientGameobj::ResetNebula()
{
    // LAB_00524e60
    CurrentNebula = nullptr;
    NebulaFogFactor = 0.0f;
    NebulaUpdateTimer = 10.0f;
}

void FClientGameobj::OnCollision(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other, void const* D)
{
    // FUN_00539c90. No null test on Other.
    Other->OnSurfaceCollisionHit(A, D, this, B);
    ReportCollisionToServer(A, B, Other, D);
}

void FClientGameobj::ApplyDamageList(DamageList const& Damage)
{
    // LAB_0053e4a0: empty.
    (void)Damage;
}

void FClientGameobj::Destroy(int DestroyType)
{
    // FUN_0053a820
    if (DestroyType == DESTROY_VANISH)
    {
        MarkForRemoval(true);
        return;
    }
    if (DestroyType == DESTROY_FUSE)
    {
        Flags = static_cast<unsigned char>(Flags | 4u);
        Explode(nullptr);
        return;
    }
    FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s", kGameobjSourceFile, 0x2a4, "Invalid DestroyType!");
}

void FClientGameobj::OnSurfaceCollisionHit(FClientCollisionRecord const* Contact, void const* B, FClientGameobj* Other,
                             void const* D)
{
    // FUN_00539cd0. B and D are not read.
    (void)B;
    (void)D;
    Vector const* const Hit = &Contact->Point;
    float const Speed = sqrtf(Hit->x * Hit->x + Hit->y * Hit->y + Hit->z * Hit->z);
    // Other's mass is read first.
    float const OtherMass = Other->get_mass();
    float const MyMass = get_mass();
    float const Damage = Collision::CalcCollisionDamage(Speed, MyMass, OtherMass);
    // FUN_00407450 picks the distance record for the damage.
    FEffectArch* const Effect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(Object), Damage);
    SpawnSurfaceHitEffect(Other->get_id(), Effect, Hit, &Contact->SurfaceNormal, nullptr);
}

void FClientGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // FUN_00539d80. A points at the hit point and the surface normal (+0x0c); B is not read.
    // None of the narrowed munition objects below is tested for null.
    (void)B;
    Vector const* const Hit = &A->Point;
    Archetype::Munition const* const MunArch =
        static_cast<Archetype::Munition const*>(NarrowObject(Munition, CObject::ClassProjectile)->Archetype);
    // FUN_00407450: the distance record for the munition's hull_damage.
    FEffectArch* const HullEffect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(Object), MunArch->HullDamage);
    // Keyed by the shot's owner.
    CProjectile const* const Shot = static_cast<CProjectile const*>(NarrowObject(Munition, 0x27u));
    SpawnSurfaceHitEffect(Shot->OwnerId, HullEffect, Hit, &A->SurfaceNormal, nullptr);
    // FUN_00408a70: a random live effect of the munition's companion.
    FEffectArch* const LiveEffect = Archetype::CliMunitionPickLiveEffect(
        NarrowObject(Munition, CObject::ClassProjectile)->Archetype->Companion);
    Vector const Velocity = NarrowObject(Munition, CObject::ClassObject)->get_velocity();
    SpawnSplashHitEffect(LiveEffect, Hit, &A->SurfaceNormal, &Velocity, nullptr);
}

void FClientGameobj::SetSubTarget(unsigned short SubObj, unsigned TargetId, unsigned short TargetSubObj)
{
    // LAB_0053f780: empty.
    (void)SubObj;
    (void)TargetId;
    (void)TargetSubObj;
}

void FClientGameobj::ReportCollisionToServer(FClientCollisionRecord const* A, void const* B, FClientGameobj* Other, void const* D)
{
    // FUN_00539e70. A is not read; B and D are sub-object ids (low words).
    (void)A;
    if (Other->get_id() == 0)
        return;
    // In multiplayer only collisions of objects the local player owns report; a failed narrow
    // compares the player's own connection id (DAT_00673344) and so passes.
    if (!SinglePlayer())
    {
        CObject* const OtherObj = NarrowObject(Other, CObject::ClassSimple);
        unsigned const Owner = (OtherObj != nullptr)
                                   ? static_cast<CSimple const*>(OtherObj)->OwnerPlayer
                                   : GetPlayerConnectionId();
        if (Owner != GetPlayerConnectionId())
            return;
    }
    // Other's velocity is read first.
    Vector const OtherVelocity = Other->get_velocity();
    Vector const MyVelocity = get_velocity();
    Vector Relative;
    Relative.x = MyVelocity.x - OtherVelocity.x;
    Relative.y = MyVelocity.y - OtherVelocity.y;
    Relative.z = MyVelocity.z - OtherVelocity.z;
    // Note the mass order: the opposite of OnSurfaceCollisionHit's.
    float const MyMass = get_mass();
    float const OtherMass = Other->get_mass();
    float const Speed =
        sqrtf(Relative.x * Relative.x + Relative.z * Relative.z + Relative.y * Relative.y);
    float const Damage = Collision::CalcCollisionDamage(Speed, OtherMass, MyMass);
    // Retail never writes +0x0e; zero here.
    SSPObjCollisionInfo Info;
    Info.TargetObjectId = get_id();
    Info.TargetSubObjId = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(B));
    Info.Pad_0x06 = 0;
    Info.ObjectId = Other->get_id();
    Info.SubObjId = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(D));
    Info.Pad_0x0e = 0;
    std::memcpy(&Info.DamageBits, &Damage, sizeof(float));
    // IServer slot 55 (+0xdc), no null test.
    LocalServer()->SPObjCollision(Info, GetPlayerConnectionId());
}

void FClientGameobj::Explode(Vector const* Pos)
{
    // FUN_0053a880
    if (ExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    CliEffectListClear(&EffectList, nullptr);
    Vector const* const Where = (Pos != nullptr) ? Pos : &get_position();
    Vector const Copy = *Where;
    Actions.add(Action_Explode::Create(ExplosionArch, this, &Copy));
}

void FClientGameobj::PlayHitSound(unsigned SourceId, Archetype::ISound* SoundArch, Vector const* Pos)
{
    // FUN_0053a4c0. SoundArch is a client sound archetype (SoundArch.cpp); one whose slot 12
    // (+0x30, the lod link) is null plays nothing.
    if (SoundArch == nullptr || GetClientSoundArchLinked(SoundArch) == nullptr)
        return;

    int const Count = (SoundsBegin == nullptr) ? 0 : static_cast<int>(SoundsEnd - SoundsBegin);
    ISoundSource* Voice = nullptr;

    // The first entry keyed to SourceId whose voice's archetype has the id of this
    // archetype's link.
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        FGameobjSound* const Entry = &SoundsBegin[Index];
        if (Entry->SourceId != SourceId)
            continue;
        Archetype::ISound* const VoiceArch = GetClientSoundSourceArch(Entry->Source);
        Archetype::ISound* const Linked = GetClientSoundArchLinked(SoundArch);
        if (GetClientSoundArchId(VoiceArch) == GetClientSoundArchId(Linked))
        {
            Voice = Entry->Source;
            break;
        }
    }

    // Otherwise the first idle voice is taken over for SourceId.
    if (Voice == nullptr)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            FGameobjSound* const Entry = &SoundsBegin[Index];
            if (!Entry->Source->IsActive())
            {
                Voice = Entry->Source;
                Entry->SourceId = SourceId;
                break;
            }
        }
    }

    // Otherwise a new Source3D posed on this object's engine instance, appended to the pool --
    // the VC6 vector insert at end, growing by max(size, 1).
    if (Voice == nullptr)
    {
        Voice = CreateClientSoundSource3D();
        Transform Pose;
        Pose.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        Pose.Translation.x = 0.0f;
        Pose.Translation.y = 0.0f;
        Pose.Translation.z = 0.0f;
        int const Attach = static_cast<int>(get_index());
        Voice->SetPose(Attach, &Pose);

        FGameobjSound Added;
        Added.SourceId = SourceId;
        Added.Source = Voice;
        if (SoundsCap - SoundsEnd < 1)
        {
            int const Size = (SoundsBegin == nullptr) ? 0 : static_cast<int>(SoundsEnd - SoundsBegin);
            int const Grow = (SoundsBegin == nullptr || Size <= 1) ? 1 : Size;
            int NewCapacity = Size + Grow;
            if (NewCapacity < 0)
                NewCapacity = 0;
            FGameobjSound* const Block = static_cast<FGameobjSound*>(
                ::operator new(static_cast<size_t>(NewCapacity) * sizeof(FGameobjSound)));
            int Copy = 0;
            for (Copy = 0; Copy < Size; ++Copy)
                Block[Copy] = SoundsBegin[Copy];
            Block[Size] = Added;
            ::operator delete(SoundsBegin);
            SoundsCap = Block + NewCapacity;
            SoundsEnd = Block + Size + 1;
            SoundsBegin = Block;
        }
        else
        {
            *SoundsEnd = Added;
            ++SoundsEnd;
        }
    }

    // A voice already playing is rewound; an idle one starts on the archetype.
    Voice->SetPosition(const_cast<Vector*>(Pos));
    Voice->SetPitch(GetClientSoundArchRandomPitch(SoundArch));
    if (Voice->IsActive())
        Voice->SetStartOffset(0);
    else
        Voice->Start(SoundArch, 0);
}

void FClientGameobj::SpawnSurfaceHitEffect(unsigned SourceId, FEffectArch* EffectArch,
                                           Vector const* Pos, Vector const* Normal,
                                           FEffectCompanion* CompanionOut)
{
    // FUN_00539f90. CompanionOut is never read.
    (void)CompanionOut;
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW() &&
        GetGameOption(kGameOptSurfaceHitEffects) == 0)
        return;
    if (EffectArch == nullptr)
        return;

    // No VisEffect -> straight to the sound.
    if (EffectArch->VisEffect != nullptr)
    {
        // No null test on the allocation.
        FParticleEffect* const Effect = ParticleEffectCreate();
// FUN_004f8160 — vtable[0] start(EffectArch*).
        if (Effect->FParticleEffect::Start(EffectArch) == 0)
        {
            Effect->Release();
        }
        else
        {
            // The slot: the first empty or dying (EffectFlags bit 1) one, else the one whose +0x78
            // is lowest strictly below 100.0f, else slot 0.
            int Chosen = 0;
            float Best = kHitEffectReplaceCeiling;
            int Index = 0;
            for (Index = 0; Index < kHitEffectSlotCount; ++Index)
            {
                FParticleEffect* const Slot = HitEffects[Index];
                if (Slot == nullptr || (Slot->EffectFlags & kEffectFlagDeactivated) != 0)
                {
                    Chosen = Index;
                    break;
                }
                if (Slot->RunTime78 < Best)
                {
                    Best = Slot->RunTime78;
                    Chosen = Index;
                }
            }
            // Every HitEffects entry is a base ParticleEffect made right here, so its vt+4 is
            // LAB_004f84d0.
            if (HitEffects[Chosen] != nullptr)
            {
                HitEffects[Chosen]->CleanupAlchemy();
                HitEffects[Chosen]->FParticleEffect::Kill();
                HitEffects[Chosen]->Release();
                HitEffects[Chosen] = nullptr;
            }
            HitEffects[Chosen] = Effect;

            // Into object space (DAT_006789d0's math engine); no null test on the object.
            Transform const& ObjXform = Object->get_transform();
            Vector LocalPos;
            GameobjMathEngine()->InverseTransform(LocalPos, ObjXform,
                                                  *Pos);
            Vector LocalNormal;
            GameobjMathEngine()->InverseRotate(LocalNormal, ObjXform,
                                               *Normal);
            Transform AttachXform;
            BuildHitEffectTransform(&AttachXform, Object, LocalNormal, LocalPos);
            Effect->Attach(this, static_cast<int>(get_index()), &AttachXform);
        }
    }

    if (EffectArch->SndEffect != nullptr)
        PlayHitSound(SourceId, EffectArch->SndEffect, Pos);
}

void FClientGameobj::SpawnSplashHitEffect(FEffectArch* EffectArch, Vector const* Pos,
                                          Vector const* Normal, Vector const* Velocity,
                                          FEffectCompanion* CompanionOut)
{
    // FUN_0053a230
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW() &&
        GetGameOption(kGameOptSplashHitEffects) == 0)
        return;
    if (EffectArch == nullptr)
        return;
    if (!EffectTypeWithinPerf(EffectArch->EffectType))
        return;

    // Into object space. The object-space velocity is computed and never read again (retail
    // overwrites its buffer).
    Transform const& ObjXform = Object->get_transform();
    Vector LocalPos;
    GameobjMathEngine()->InverseTransform(LocalPos, ObjXform,
                                          *Pos);
    Vector LocalNormal;
    GameobjMathEngine()->InverseRotate(LocalNormal, ObjXform,
                                       *Normal);
    Vector LocalVelocity;
    GameobjMathEngine()->InverseRotate(LocalVelocity, ObjXform,
                                       *Velocity);

    // The negated WORLD velocity is reflected off the object-space normal (retail mixes the
    // two spaces).
    Vector Incoming;
    Incoming.x = -Velocity->x;
    Incoming.y = -Velocity->y;
    Incoming.z = -Velocity->z;
    float const Scale = (LocalNormal.z * Incoming.z + LocalNormal.y * Incoming.y +
                         LocalNormal.x * Incoming.x) * 2.0f;
    Vector Direction;
    Direction.x = LocalNormal.x * Scale - Incoming.x;
    Direction.y = LocalNormal.y * Scale - Incoming.y;
    Direction.z = LocalNormal.z * Scale - Incoming.z;

    Transform EffectXform;
    BuildHitEffectTransform(&EffectXform, Object, Direction, LocalPos);
    CliCreateEffectOneShot(EffectArch, this, static_cast<int>(get_index()), &EffectXform,
                           CompanionOut);
}

void FClientGameobj::UpdateNebula(float Dt)
{
    // LAB_0053e4a0: empty.
    (void)Dt;
}

int FClientGameobj::GetCachedAttitude()
{
    // FUN_0053a960
    int const Countdown = AttitudeCountdown;
    if (Countdown > 0)
    {
        AttitudeCountdown = Countdown - 1;
        return CachedAttitude;
    }
    // 8 when the countdown was exactly 0, 1 when it was negative (the ctor's -1: the first
    // call refreshes again soon).
    AttitudeCountdown = (Countdown >= 0) ? 8 : 1;
    IObjRW* const Player = GetPlayerObjRW();
    if (Player == nullptr)
    {
        CachedAttitude = 0;
        return CachedAttitude;
    }
    CachedAttitude = GetAttitudeClass(Player, this); // FUN_0045a490
    return CachedAttitude;
}

bool FClientGameobj::GetFlag3IfSurfaceWidthUnchanged() const
{
    // FUN_0053a9f0
    if (static_cast<unsigned>(HudLabelSurfaceWidth) != G_RenderSurfaceWidth)
        return false;
    return ((Flags >> 3) & 1u) != 0;
}

void FClientGameobj::SetFlag3(bool bValue)
{
    // FUN_0053aa10
    Flags = static_cast<unsigned char>((Flags & ~8u) | ((static_cast<unsigned>(bValue) << 3) & 8u));
    if ((Flags & 8u) != 0)
        HudLabelSurfaceWidth = static_cast<int>(G_RenderSurfaceWidth);
}

// IObjAffect -- FClientGameobj's own table, .rdata:005de76c. Each entry is a retail
// one-instruction error stub (-3, -8 or 0; the stub's address is on each line) -- the same
// pattern as Server.dll GameObject's .rdata:06d6576c. Simple (005e0024) and Solar (005e0284)
// keep every entry; EquippedObj and Ship override some.
int FClientGameobj::set_throttle(float) { return -3; }                                   // 0053a950
int FClientGameobj::set_axis_throttle(Vector const&) { return -3; }                      // 0053a950
int FClientGameobj::set_nudge_vec(Vector const&) { return -3; }                          // 0053a950
int FClientGameobj::set_strafe_dir(StrafeDir) { return -3; }                             // 0053a950
int FClientGameobj::set_formation_leader(IObjRW*) { return -8; }                         // 0053a900
int FClientGameobj::set_formation_offset(Vector const&) { return -8; }                   // 0053a900
int FClientGameobj::add_formation_follower(IObjRW*) { return -8; }                       // 0053a900
int FClientGameobj::remove_formation_follower(IObjRW*) { return -8; }                    // 0053a900
int FClientGameobj::get_formation_follower_count() { return 0; }                         // 004b5010
int FClientGameobj::set_follow_leader(IObjRW*) { return -8; }                            // 0053a900
int FClientGameobj::set_follow_offset(Vector const&) { return -8; }                      // 0053a900
int FClientGameobj::add_follow_follower(IObjRW*) { return -8; }                          // 0053a900
int FClientGameobj::remove_follow_follower(IObjRW*) { return -8; }                       // 0053a900
int FClientGameobj::fire_weapons(unsigned short const*, unsigned, Vector const*, int) { return -3; }  // 0053a920
int FClientGameobj::jettison_cargo(unsigned short, int, int) { return -3; }                     // 0053a910
int FClientGameobj::tractor_all(unsigned short const*, std::vector<IObjRW*> const&, int) { return -3; }  // 0053a910
int FClientGameobj::tractor_single(unsigned short const*, IObjRW*, int) { return -3; }          // 0053a910
int FClientGameobj::set_gun_target(unsigned short const*, IObjRW*, unsigned short, int) { return -3; }  // 0053a920
int FClientGameobj::set_target(IObjRW*, unsigned short, int) { return -3; }              // 0053a910
int FClientGameobj::toggle_item(unsigned short const*, bool, int) { return -3; }             // 0053a910
int FClientGameobj::toggle_cruise(bool, bool, int) { return -3; }                              // 0053a910
int FClientGameobj::toggle_thrusters(bool, int) { return -3; }                                    // 0053a940
int FClientGameobj::use_item(unsigned short, unsigned, int) { return -3; }                // 0053a910
int FClientGameobj::request_event(int, unsigned const*, unsigned const*, int, RequestCB*) { return -3; }  // 0053a8f0
int FClientGameobj::request_cancel(int, unsigned const*, int) { return -3; }                    // 0053a910
int FClientGameobj::go_tradelane(IObjInspect const*, IObjInspect const*, bool, float) { return -3; }  // 0053a920
int FClientGameobj::stop_tradelane() { return -3; }                                      // 0053a930
int FClientGameobj::slot_6c(int, int) { return -3; }                                     // 0053a940
int FClientGameobj::launch_complete(unsigned) { return -3; }                             // 0053a950
int FClientGameobj::jump_in_complete(unsigned) { return -3; }                            // 0053a950

// ===========================================================================
// Simple
// ===========================================================================

FClientSimpleGameobj::FClientSimpleGameobj(EClientGameobjKind Kind)
    : FClientGameobj(Kind)
{
    // FUN_00547440
    bWatchListed = 0;
}

FClientSimpleGameobj::~FClientSimpleGameobj()
{
    // FUN_00547470 -> thunk_FUN_005394b0: nothing of Simple's own.
}

void FClientSimpleGameobj::ApplyDamageList(DamageList const& Damage)
{
    // FUN_005474a0: multiplayer only. Every entry of the list whose sub-object is the root
    // sets the CSimple's hit points; no null test on the narrowed object.
    if (SinglePlayer())
        return;
    for (std::list<DamageEntry>::const_iterator It = Damage.Entries.begin();
         It != Damage.Entries.end(); ++It)
    {
        if (It->SubObjId != SUBOBJ_ID_ROOT)
            continue;
        static_cast<CSimple*>(NarrowObject(this, CObject::ClassSimple))->set_hit_pts(It->HitPts);
    }
}

void FClientSimpleGameobj::Destroy(int DestroyType)
{
    // FUN_00547500: no null test on the narrowed object.
    static_cast<CSimple*>(NarrowObject(this, CObject::ClassSimple))->set_hit_pts(0.0f);
    FClientGameobj::Destroy(DestroyType);
}

unsigned FClientSimpleGameobj::GetTypeBits() const
{
    // LAB_00547530: the CSimple's +0xe0, no null test.
    return static_cast<CSimple const*>(NarrowObject(this, CObject::ClassSimple))->TypeBits;
}

void FClientSimpleGameobj::SetWatchListed(int Unused, int bWatch)
{
    // FUN_00547550: the first argument is never read.
    (void)Unused;
    bool const bOn = (bWatch == 1);
    bWatchListed = bOn ? 1 : 0;
    if (bOn)
        GameobjWatchListAdd(this);
    else
        GameobjWatchListRemove(this);
}

void ExplosionArchAddRef(Archetype::Explosion const* Expl)
{
    // FUN_00536100. The effect entries are a std::list at +0x24 in retail; the port keeps a
    // vector. Innards debris ids are the vector at +0x44.
    if (Expl == nullptr)
        return;
    for (size_t Index = 0; Index < Expl->Effects.size(); ++Index)
    {
        FEffectArch* const Fx = FindEffectArch(&Expl->Effects[Index].Fx.Id);
        if (Fx != nullptr)
            Fx->AddRef(1u);
    }
    for (size_t Index = 0; Index < Expl->InnardsDebrisObjects.size(); ++Index)
    {
        Archetype::Root* const Simple = Archetype::GetSimple(Expl->InnardsDebrisObjects[Index]);
        if (Simple != nullptr)
            Simple->load();
    }
}

void ExplosionArchRelease(Archetype::Explosion const* Expl)
{
    // FUN_00536170. Archetype::Root::Release is the Common import, not a virtual call.
    if (Expl == nullptr)
        return;
    for (size_t Index = 0; Index < Expl->Effects.size(); ++Index)
    {
        FEffectArch* const Fx = FindEffectArch(&Expl->Effects[Index].Fx.Id);
        if (Fx != nullptr)
            Fx->Release();
    }
    for (size_t Index = 0; Index < Expl->InnardsDebrisObjects.size(); ++Index)
    {
        Archetype::Root* const Simple = Archetype::GetSimple(Expl->InnardsDebrisObjects[Index]);
        if (Simple != nullptr)
            Simple->Release();
    }
}
