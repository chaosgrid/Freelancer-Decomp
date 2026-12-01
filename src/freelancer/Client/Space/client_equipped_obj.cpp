// The game object of equipped things (FClientEquippedObj: fuse and equipment effect lists,
// damage, explosion and tractor handling) and the solar game object (FClientSolarGameobj).
//
// The classes are declared in client_gameobj.h; the base class is in client_gameobj.cpp.
//
// Retail: freelancer.exe, Client\space\EquippedObj.cpp.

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
    // .rdata:005de4c4 -- FUN_00533d10's FDUMP file argument.
    char const kEquippedObjSourceFile[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp";
}

// ===========================================================================
// EquippedObj
// ===========================================================================

FEquippedFuseList::FEquippedFuseList(unsigned char InAllocatorByte)
{
    // Inlined in FUN_00532bc0. Only the head's links are written; its ClientFuse payload stays
    // raw memory.
    AllocatorByte = InAllocatorByte;
    FFuseBurnNode* const NewHead = static_cast<FFuseBurnNode*>(::operator new(sizeof(FFuseBurnNode)));
    NewHead->Next = NewHead;
    NewHead->Prev = NewHead;
    Head = NewHead;
    Count = 0;
}

FEquippedFuseList::~FEquippedFuseList()
{
    // FUN_005359c0. Retail calls the fuse's destructor (vt+0 with 0) and frees the node;
    // `delete Node` does the same two steps.
    FFuseBurnNode* const ListHead = Head;
    FFuseBurnNode* Node = ListHead->Next;
    while (Node != ListHead)
    {
        FFuseBurnNode* const Next = Node->Next;
        Node->Prev->Next = Node->Next;
        Node->Next->Prev = Node->Prev;
        delete Node;
        Count = Count - 1;
        Node = Next;
    }
    ::operator delete(Head);
    Head = nullptr;
    Count = 0;
}

FEquipFxList::FEquipFxList(unsigned char InAllocatorByte)
{
    // Inlined in FUN_00532bc0.
    AllocatorByte = InAllocatorByte;
    FEquipFxListNode* const NewHead = static_cast<FEquipFxListNode*>(::operator new(sizeof(FEquipFxListNode)));
    NewHead->Next = NewHead;
    NewHead->Prev = NewHead;
    Head = NewHead;
    Count = 0;
}

FEquipFxList::~FEquipFxList()
{
    // FUN_004a2d30, the shared pointer-list destructor: the wrappers are not touched.
    FEquipFxListNode* const ListHead = Head;
    FEquipFxListNode* Node = ListHead->Next;
    while (Node != ListHead)
    {
        FEquipFxListNode* const Next = Node->Next;
        Node->Prev->Next = Node->Next;
        Node->Next->Prev = Node->Prev;
        ::operator delete(Node);
        Count = Count - 1;
        Node = Next;
    }
    ::operator delete(Head);
    Head = nullptr;
    Count = 0;
}

FClientEquippedObj::FClientEquippedObj(EClientGameobjKind Kind)
    : FClientSimpleGameobj(Kind)
    // EH state 0 -> 1 (unwind FUN_004a2d30).
    , EquipFx(static_cast<unsigned char>(static_cast<int>(Kind)))
    // EH state 1 -> 2 (unwind FUN_005359c0).
    , Fuses(static_cast<unsigned char>(static_cast<int>(Kind)))
{
    // FUN_00532bc0. Retail's flag store sits before the two list builds; nobody reads the
    // byte while they run.
    EquipFlags = static_cast<unsigned char>(EquipFlags & 0xfeu);

    // The sub-target map at +0xcc is SubTargets' own constructor in the port.
    bCloakOverrideActive = 0;
}

FClientEquippedObj::~FClientEquippedObj()
{
    // FUN_00532d40 (this = the CBase sub-object). The equip-FX wrappers are deleted first
    // (FUN_00533080's body, client_equip_fx.cpp).
    ClearEquipFx();

    // No null test on the narrowed object.
    CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
    // Every fuse of the archetype's fuse list (arch +0x78; the port's Archetype::EqObj keeps a
    // vector* there, null for an empty list) found in the fuse DB is UnLoad'ed.
    Archetype::EqObj const* const EqArch = static_cast<Archetype::EqObj const*>(EqObj->Archetype);
    if (EqArch->Fuses != nullptr)
    {
        std::vector<Archetype::FGroupFuse> const& ArchFuses = *EqArch->Fuses;
        size_t FuseIndex = 0;
        for (FuseIndex = 0; FuseIndex < ArchFuses.size(); ++FuseIndex)
        {
            ClientFuse* const Proto = ClientFuseDB::Find(ArchFuses[FuseIndex].Fuse.Id);
            if (Proto != nullptr)
                Proto->UnLoad();
        }
    }
    // The same for every archgroup's fuse ignitions.
    CArchGrpTraverser GroupCursor;
    CArchGroup* Group = EqObj->ArchGroups.Traverse(GroupCursor);
    while (Group != nullptr)
    {
        Archetype::FuseIgnitionList const& Ignitions = Group->FuseIgnitions();
        if (Ignitions.Items != nullptr)
        {
            std::vector<Archetype::FGroupFuse> const& GroupFuses = *Ignitions.Items;
            size_t GroupFuseIndex = 0;
            for (GroupFuseIndex = 0; GroupFuseIndex < GroupFuses.size(); ++GroupFuseIndex)
            {
                ClientFuse* const Proto = ClientFuseDB::Find(GroupFuses[GroupFuseIndex].Fuse.Id);
                if (Proto != nullptr)
                    Proto->UnLoad();
            }
        }
        Group = EqObj->ArchGroups.Traverse(GroupCursor);
    }

    // Emptied here (FUN_00535ad0), in retail's order; SubTargets' own destructor frees the
    // rest after the body.
    SubTargets.clear();

    // Retail then inlines the fuse list's and the equip-FX list's destructors: here
    // ~FEquippedFuseList (+0xc0) and ~FEquipFxList (+0xb4) run as members after ~SubTargets
    // (+0xcc), in that order, then GameObject's destructor FUN_005394b0.
}

void FClientEquippedObj::notify(Event Code, void* Param)
{
    // FUN_00534730 (INotify slot 0 on the +0xac sub-object).
    switch (static_cast<int>(Code))
    {
    case INotify::EquipSeparated:
    {
        // An attached part came off. Its debris object is taken over before the slot-85
        // test; AttachedEquipArch is fetched for SeparationExplosion first.
        CAttachedEquip* const Attached = static_cast<CAttachedEquip*>(Param);
        CObject* const PartObject = Attached->RetrieveDebrisObject();
        if (IsExploding())
        {
            SpawnPartDebris(PartObject, &Attached->AttachedEquipArch()->DebrisType, nullptr);
        }
        else
        {
            ID_String const* const Explosion = &Attached->AttachedEquipArch()->SeparationExplosion;
            SpawnPartDebris(PartObject, &Attached->AttachedEquipArch()->DebrisType, Explosion);
        }
        break;
    }
    case INotify::EquipDetachedInPlace:
        // The part's effects stop (FUN_004fd230, no new owner).
        CliEffectListDetachPart(&EffectList,
                                static_cast<CAttachedEquip*>(Param)->GetRootIndex(), nullptr);
        break;
    case INotify::ArchGroupSeparated:
    {
        // A CArchGroup was destroyed; as EquipSeparated (ExplosionTypeName is fetched first).
        CArchGroup* const Group = static_cast<CArchGroup*>(Param);
        CObject* const PartObject = Group->RetreiveDestroyedObj();
        if (IsExploding())
        {
            SpawnPartDebris(PartObject, &Group->DebrisTypeName(), nullptr);
        }
        else
        {
            ID_String const* const Explosion = &Group->ExplosionTypeName();
            SpawnPartDebris(PartObject, &Group->DebrisTypeName(), Explosion);
        }
        break;
    }
    case INotify::ArchGroupDetachedInPlace:
        CliEffectListDetachPart(&EffectList, static_cast<CArchGroup*>(Param)->GetRootIndex(),
                                nullptr);
        break;
    default:
        break;
    }
}

void FClientEquippedObj::SpawnPartDebris(CObject* PartObject, ID_String const* DebrisType,
                                         ID_String const* Explosion)
{
    // FUN_00533d10. A missing [Debris] record warns and takes the default.
    FDebrisArch* DebrisArch = FindDebrisArch(DebrisType);
    if (DebrisArch == nullptr)
    {
        char const* const ArchName = PartObject->get_archetype()->Nickname.get_string();
        char const* const TypeName = DebrisType->get_string();
        FDUMP(kFdumpWarning,
              "%s(%d) : *** WARNING: ID(0x%X) Exploding: Couldn't find debris_type[%s] with "
              "archetype[%s], using default.",
              kEquippedObjSourceFile, 0x1e8, get_id(), TypeName, ArchName);
        DebrisArch = GetDefaultDebrisArch();
    }

    // The part's effects move to the debris.
    FClientDebrisGameobj* const Debris = CreateDebrisGameobjForObject(PartObject, DebrisArch);
    CliEffectListDetachPart(&EffectList, PartObject->EngineInstanceId, Debris);

    // A named explosion starts on the Debris gameobj at this Gameobj's position; an unknown
    // one warns.
    if (Explosion == nullptr || Explosion->IsEmpty())
        return;
    Archetype::Explosion* const Expl = Archetype::GetExplosion(*Explosion);
    if (Expl != nullptr)
    {
        Debris->Actions.add(Action_Explode::Create(Expl, Debris, &get_position()));
        return;
    }
    FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Couldn't find separation_explosion[%s], skipping.",
          kEquippedObjSourceFile, 0x202, Explosion->get_string());
}

void FClientEquippedObj::PostCreateInit()
{
    // FUN_00533e10 -- ported as FClientGameobj::RebuildEquipFx (client_equip_fx.cpp).
    RebuildEquipFx();
}

void FClientEquippedObj::update(float Dt)
{
    // FUN_00534010. Also called directly by the ship and solar updates.
    FClientGameobj::update(Dt);

    // The equip-FX list (FEquipFxListNode, client_equip_fx.h), the head re-read at every loop
    // test. A wrapper whose Update answers false is deleted and its node freed; the walk goes
    // on from the old Next.
    FEquipFxListNode* Node = EquipFx.Head->Next;
    while (Node != EquipFx.Head)
    {
        if (Node->Wrapper->Update(Dt))
        {
            Node = Node->Next;
            continue;
        }
        delete Node->Wrapper;
        FEquipFxListNode* const Next = Node->Next;
        Node->Prev->Next = Next;
        Next->Prev = Node->Prev;
        ::operator delete(Node);
        EquipFx.Count = EquipFx.Count - 1;
        Node = Next;
    }

    FFuseBurnNode* const FuseListHead = Fuses.Head;
    for (FFuseBurnNode* Node = FuseListHead->Next; Node != FuseListHead; Node = Node->Next)
        Node->Live.Burn(Dt);
}

unsigned* FClientEquippedObj::PickLod(unsigned* OutLod, FSpaceCamera* Camera, unsigned const* CachedLod)
{
    // FUN_00533710. The narrowed CEqObj is read with no null test. A fully cloaked object
    // (>= 1.0f; below and unordered draw) gets LOD {1, 0xffff}, i.e. not drawn.
    CEqObj const* const EqObj = static_cast<CEqObj const*>(NarrowObject(this, CObject::ClassEqObj));
    if (EqObj->CloakPercent >= 1.0f)
    {
        *OutLod = 0xffff0001u;
        return OutLod;
    }
    return FClientGameobj::PickLod(OutLod, Camera, CachedLod);
}

void FClientEquippedObj::PreSubmitDraw()
{
    // LAB_0051b480: a jump to the empty LAB_00401e90 -- the same body as GameObject's slot 96.
}

void FClientEquippedObj::ApplyDamageList(DamageList const& Damage)
{
    // FUN_005339e0: multiplayer only. Each arm narrows the object by 0x103 again and uses it
    // with no null test.
    if (!SinglePlayer())
    {
        for (std::list<DamageEntry>::const_iterator It = Damage.Entries.begin();
             It != Damage.Entries.end(); ++It)
        {
            DamageEntry const& Entry = *It;
            if (Entry.SubObjId == SUBOBJ_ID_ROOT)
            {
                static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->set_hit_pts(Entry.HitPts);
            }
            else if (Entry.SubObjId == SUBOBJ_ID_POWER)
            {
                // Written directly (+0x198).
                static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->Power = Entry.HitPts;
            }
            else if (SubObjectID::IsEquipID(Entry.SubObjId))
            {
                // No equipment with that id -> the next entry.
                CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
                CEquip* const Equip = EqObj->EquipManager.FindByID(Entry.SubObjId);
                if (Equip == nullptr)
                    continue;
                if (static_cast<int>(Damage.Cause) == 0x13)
                {
                    // Cause 0x13 (shield battery). Retail casts to CEShield with no type test
                    // (00533af1); the port skips an entry that names no shield.
                    CEShield* const Shield = CEShield::cast(Equip);
                    if (Shield == nullptr)
                        continue;
                    Shield->ShieldBatteryBoost(Entry.HitPts);
                }
                else if (Equip->Type == EquipTypeCargo &&
                         static_cast<CECargo*>(Equip)->Count > 1u && Entry.HitPts == 0.0f)
                {
                    // Stacked cargo whose entry is exactly 0 loses one unit.
                    static_cast<CECargo*>(Equip)->RemoveFromStack(1u);
                }
                else
                {
                    Equip->SetHitPoints(Entry.HitPts);
                }
            }
            else
            {
                // A collision group.
                static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))
                    ->set_sub_obj_hit_pts(Entry.SubObjId, Entry.HitPts);
            }
        }
    }

    // In single player too.
    static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->destroy_sub_objs(Damage, true);
    static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->EquipManager.CleanUp();
}

void FClientEquippedObj::OnSurfaceCollisionHit(FClientCollisionRecord const* Contact, void const* B, FClientGameobj* Other,
                                 void const* D)
{
    // FUN_005340b0. B is the hit sub-object id (its low word).
    unsigned short const SubObj = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(B));
    if (SubObjectID::IsShieldEquipID(SubObj))
    {
        // FUN_00533100 inlined.
        FClientEquip* const Wrapper = FindEquipFx(SubObj);
        // A shield wrapper (equipment type 0x100; the equipment is not null-tested).
        if (Wrapper != nullptr && Wrapper->Equip->Type == EquipTypeShield)
        {
            // Fetched and dropped -- leftovers of the inlined body.
            (void)get_velocity();
            (void)Other->get_velocity();
            (void)Other->get_mass();
            CliShieldEquipFxCollisionHit(Wrapper, Contact, Other, D);
            return;
        }
    }
    FClientGameobj::OnSurfaceCollisionHit(Contact, B, Other, D);
}

void FClientEquippedObj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // FUN_00534190. B is the hit sub-object id (its low word).
    unsigned short const SubObj = static_cast<unsigned short>(reinterpret_cast<uintptr_t>(B));
    if (SubObjectID::IsShieldEquipID(SubObj))
    {
        // FUN_00533100 inlined, as in slot 104.
        FClientEquip* const Wrapper = FindEquipFx(SubObj);
        if (Wrapper != nullptr && Wrapper->Equip->Type == EquipTypeShield)
        {
            CliShieldEquipFxMunitionHit(Wrapper, A, Munition);
            return;
        }
    }
    FClientGameobj::OnMunitionHit(A, B, Munition);
}

void FClientEquippedObj::SetSubTarget(unsigned short SubObj, unsigned TargetId, unsigned short TargetSubObj)
{
    // LAB_005356c0: the map's operator[] (insert FUN_00535dd0).
    FEquipSubTarget& Entry = SubTargets[SubObj];
    Entry.TargetId = TargetId;
    Entry.TargetSubObj = TargetSubObj;
}

void FClientEquippedObj::ApplySubTarget(unsigned short SubObj)
{
    // FUN_005357f0. Insert without replace (FUN_00535b80).
    std::pair<std::map<unsigned short, FEquipSubTarget>::iterator, bool> const Inserted =
        SubTargets.insert(std::make_pair(SubObj, FEquipSubTarget()));
    FEquipSubTarget const& Entry = Inserted.first->second;

    if (Entry.TargetId == 0)
        return;
    FClientGameobj* const Target = ClientObjDb_FindObject(Entry.TargetId, 0);
    if (Target == nullptr)
        return;

    if (SubObj == SUBOBJ_ID_NONE)
    {
        // Unchanged when this object already targets the same object on the same sub-object.
        IObjRW* Current = nullptr;
        unsigned short CurrentSub = SUBOBJ_ID_NONE;
        get_target(Current);
        get_subtarget(CurrentSub);
        if (Current != nullptr)
        {
            unsigned const CurrentId = Current->get_id();
            unsigned const TargetGoId = Target->get_id();
            if (CurrentId == TargetGoId && CurrentSub == Entry.TargetSubObj)
                return;
        }
    }
    else
    {
        // The gun at SubObj (no null test on the narrowed object); unchanged when it already
        // targets the Gameobj's object on the same sub-object.
        CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        CEquip* const Equip = EqObj->EquipManager.FindByID(SubObj);
        if (Equip == nullptr)
            return;
        CEGun* const Gun = CEGun::cast(Equip);
        if (Gun == nullptr)
            return;
        CSimple* GunTarget = nullptr;
        unsigned short GunSub = SUBOBJ_ID_NONE;
        Gun->GetTarget(GunTarget, GunSub);
        if (GunTarget != nullptr)
        {
            unsigned const TargetGoId = Target->get_id();
            if (GunTarget->Id == TargetGoId && GunSub == Entry.TargetSubObj)
                return;
        }
    }

    // IObjAffect slot 17.
    static_cast<IObjAffect*>(this)->set_gun_target(&SubObj, static_cast<IObjRW*>(Target),
                                            Entry.TargetSubObj, 0);
}

void FClientEquippedObj::Explode(Vector const* Pos)
{
    // FUN_00533be0 -- the explosion of an equipped object. Every attached piece that is not a
    // shield (type 0x100) separates; every piece is then destroyed. No null test on the
    // narrowed object.
    CEquipTraverser Walk;
    for (;;)
    {
        CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        CEquip* const Equip = EqObj->EquipManager.Traverse(Walk);
        if (Equip == nullptr)
            break;
        CAttachedEquip* const Attached = CAttachedEquip::cast(Equip);
        if (Attached != nullptr && Equip->Type != EquipTypeShield)
            Attached->SetFate(DamageEntry::SubObjFate::Separated);
        Equip->Destroy();
    }

    // Every collision group not already destroyed (State 3) is killed.
    CArchGrpTraverser Groups;
    for (;;)
    {
        CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        CArchGroup* const Group = EqObj->ArchGroups.Traverse(Groups);
        if (Group == nullptr)
            break;
        if (Group->State == CArchGroup::STATE_DESTROYED)
            continue;
        Group->Kill(DamageEntry::SubObjFate::Destroyed);
    }

    static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->ArchGroups.DestroyDeadGroups();
    FClientGameobj::Explode(Pos);
}

bool FClientEquippedObj::UnLightFuse(ID_String const* FuseId, unsigned short SubObjId, float AtT)
{
    // FUN_005343d0
    FFuseBurnNode* const Sentinel = Fuses.Head;
    bool bFound = false;
    for (FFuseBurnNode* Node = Sentinel->Next; Node != Sentinel && !bFound; Node = Node->Next)
    {
        if (Node->Live.Name().Id == FuseId->Id)
        {
            bFound = true;
            Node->Live.UnBurn(SubObjId, AtT);
        }
    }
    return bFound;
}

bool FClientEquippedObj::IsDeathFuseBurning()
{
    // FUN_00534420
    FFuseBurnNode* const Sentinel = Fuses.Head;
    for (FFuseBurnNode* Node = Sentinel->Next; Node != Sentinel; Node = Node->Next)
    {
        if (Node->Live.IsDeathFuse() && !Node->Live.IsSpent())
            return true;
    }
    return false;
}

bool FClientEquippedObj::is_dying() const
{
    // LAB_00534860: a tail jump through this object's own vtable +0x1c8 (slot 114).
    return const_cast<FClientEquippedObj*>(this)->IsDeathFuseBurning();
}

int FClientEquippedObj::scan_cargo(IObjRW* Scanned, EquipDescVector& OutCargo) const
{
    // LAB_00535650. The base result is returned unchanged.
    int const Result = IObjInspectImpl::scan_cargo(Scanned, OutCargo);
    if (IsPlayerShipId(get_id()))
    {
        // The scanned id is read first.
        unsigned const ScannedId = Scanned->get_id();
        unsigned const SelfId = get_id();
        LocalServer()->SPScanCargo(SelfId, ScannedId, GetPlayerConnectionId());
    }
    return Result;
}

int FClientEquippedObj::fire_weapons(unsigned short const* EquipIds, unsigned Count,
                                Vector const* TargetPos, int SourceClient)
{
    // FUN_00534870 -- ported as CliShipFireWeapons (cli_launcher.cpp), which takes the
    // IObjAffect sub-object (this + 4) as retail's adjustor this.
    return static_cast<int>(CliShipFireWeapons(this, EquipIds, Count,
                                               TargetPos, SourceClient));
}

namespace
{
    // The tractor slots' target narrowing: the cobject, kept only when its class carries all of
    // 0x803 (CLoot), null otherwise.
    CLoot* TractorLootOf(IObjRW* Target)
    {
        CObject* const Obj = const_cast<CObject*>(Target->cobject());
        if (Obj == nullptr || (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassLoot) != CObject::ClassLoot)
            return nullptr;
        return static_cast<CLoot*>(Obj);
    }

    // The IObjAffect slots' "local request" test: SourceClient -1, or the player's own
    // connection (DAT_00673344).
    bool IsLocalRequest(int SourceClient)
    {
        return SourceClient == -1 ||
               static_cast<unsigned>(SourceClient) == GetPlayerConnectionId();
    }
}

int FClientEquippedObj::tractor_all(unsigned short const* EquipId,
                                std::vector<IObjRW*> const& Targets, int SourceClient)
{
    // LAB_00535010 (on the IObjAffect sub-object; Ghidra left the body as data).
    const bool bLocal = IsLocalRequest(SourceClient);
    if (SinglePlayer() && !bLocal)
        return -5;

    // No null test on the narrowed object.
    CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
    CEquip* const Equip = EqObj->EquipManager.FindByID(*EquipId);
    if (Equip == nullptr)
        return -2;

    // The targets are not null-tested; no destroyed test. Retail calls CETractor::AddTarget on
    // whatever equipment the id names (005350e8); the port takes an id that names no tractor as
    // a missing one.
    CETractor* const Tractor = CETractor::cast(Equip);
    if (Tractor == nullptr)
        return -2;
    int Accepted = 0;
    for (std::vector<IObjRW*>::const_iterator It = Targets.begin(); It != Targets.end(); ++It)
    {
        if (Tractor->AddTarget(TractorLootOf(*It)) == TractorOk)
            Accepted = Accepted + 1;
    }
    if (Accepted <= 0)
        return -4;

    if (!bLocal)
        return 0;

    // The server hears the id of EVERY target, accepted or not (IServer slot 5).
    XTractorObjects Info;
    Info.ObjectId = get_id();
    Info.TractorEquipId = *EquipId;
    Info.Pad_0x06 = 0;
    for (std::vector<IObjRW*>::const_iterator It = Targets.begin(); It != Targets.end(); ++It)
        Info.TargetIds.push_back((*It)->get_id());
    LocalServer()->TractorObjects(GetPlayerConnectionId(), Info);
    return 0;
}

int FClientEquippedObj::tractor_single(unsigned short const* EquipId, IObjRW* Target, int SourceClient)
{
    // FUN_00534e60 (on the IObjAffect sub-object; Ghidra left it undisassembled). The
    // single-target form of slot 15.
    const bool bLocal = IsLocalRequest(SourceClient);
    if (SinglePlayer() && !bLocal)
        return -5;

    if (Target == nullptr)
        return -4;

    CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
    CEquip* const Equip = EqObj->EquipManager.FindByID(*EquipId);
    if (Equip == nullptr)
        return -2;

    // The equipment is used as found; any failure code -> -5.
    if (static_cast<CETractor*>(Equip)->AddTarget(TractorLootOf(Target)) != TractorOk)
        return -5;

    if (!bLocal)
        return 0;

    XTractorObjects Info;
    Info.ObjectId = get_id();
    Info.TractorEquipId = *EquipId;
    Info.Pad_0x06 = 0;
    Info.TargetIds.push_back(Target->get_id());
    LocalServer()->TractorObjects(GetPlayerConnectionId(), Info);
    return 0;
}

int FClientEquippedObj::set_gun_target(unsigned short const* EquipId, IObjRW* Target,
                                unsigned short SubTarget, int SourceClient)
{
    // FUN_005351d0 -- ported as CliEquippedObjSetGunTarget (cli_launcher.cpp).
    return CliEquippedObjSetGunTarget(this, EquipId, Target, SubTarget,
                                      SourceClient);
}

int FClientEquippedObj::toggle_item(unsigned short const* EquipId, bool bActivate, int SourceClient)
{
    // LAB_00535330 -- ported as CliShipActivateEquip (cli_launcher.cpp); 0 on every path.
    return CliShipActivateEquip(this, EquipId,
                                static_cast<unsigned char>(bActivate), SourceClient);
}

int FClientEquippedObj::use_item(unsigned short EquipId, unsigned Count, int SourceClient)
{
    // LAB_00535470 (on the IObjAffect sub-object): use a repair kit / shield battery from the
    // cargo hold. There is no single-player test here.
    if (!IsLocalRequest(SourceClient))
        return -5;

    // No null test on the narrowed object.
    CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
    CECargo* const Cargo = CECargo::cast(EqObj->EquipManager.FindByID(EquipId));
    if (Cargo == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp", 0x540,
              "EqObj::use_item() couldn't find target item on Client request.");
        return -2;
    }

    const unsigned UseCount = (Cargo->Count < Count) ? Cargo->Count : Count;

    const Archetype::AClassType ClassType = Cargo->Arch->get_class_type();
    if (ClassType == Archetype::AClassRepairKit)
    {
        // Only while the hull is below full (equal, above or unordered skip).
        CEqObj* const Hull = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        if (!(Hull->get_relative_health() < 1.0f))
            return 0;
    }
    else if (ClassType == Archetype::AClassShieldBattery)
    {
        // A shield battery only while some shield is below full and has hit points at all.
        // The object is re-narrowed on every step, as retail does.
        CEquipTraverser Walk(static_cast<int>(EquipTypeShield));
        for (;;)
        {
            CEqObj* const Owner = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
            CEquip* const Shield = Owner->EquipManager.Traverse(Walk);
            if (Shield == nullptr)
                return 0;
            if (!(Shield->GetRelativeHealth() < 1.0f))
                continue;
            if (Shield->GetMaxHitPoints() > 0.0f)
                break;
        }
    }
    else
    {
        return 0;
    }

    // IServer slot 56, no null test.
    SSPUseItem Info;
    Info.ObjectId = get_id();
    Info.ItemId = EquipId;
    Info.Count = static_cast<unsigned short>(UseCount);
    LocalServer()->SPRequestUseItem(Info, GetPlayerConnectionId());
    return 0;
}

// ===========================================================================
// Solar
// ===========================================================================

FClientSolarGameobj::FClientSolarGameobj()
    : FClientEquippedObj(EClientGameobjKind::Solar)
{
    // FUN_005475b0. DockScript's buffer past the first char is not written.
    StarSphere = 0;
    DockScript.Length = 0;
    DockScript.Data[0] = '\0';
    bTradeLaneIdle = 1;
    BurnColor.r = 1.0f;
    BurnColor.g = 1.0f;
    BurnColor.b = 1.0f;
    JumpEffectId.clear();
    JumpGateEffect = nullptr;
}

FClientSolarGameobj::~FClientSolarGameobj()
{
    // FUN_00547680. The JumpGateEffect field (dtor FUN_00502e40) is not written back.
    if (JumpGateEffect != nullptr)
        delete JumpGateEffect;
    // Disconnect from the ObjDB (DAT_00678a2c) and from this INotify; no null test on the
    // narrowed object.
    if (Object != nullptr)
    {
        CEqObj* const EqObj = static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj));
        EqObj->disconnect(GetClientObjDb());
        static_cast<CEqObj*>(NarrowObject(this, CObject::ClassEqObj))->disconnect(static_cast<INotify*>(this));
    }
}

// FClientSolarGameobj::notify (FUN_005478f0) is defined after the ship's, next to the
// createeffect helpers both use.

void FClientSolarGameobj::create(Archetype::Root* Arch)
{
    // FUN_005477d0
    CreateOpenConnect(this, CObject::ClassSolar, Arch);
}

bool FClientSolarGameobj::find(unsigned const& Id)
{
    // FUN_00547760
    return FindAndConnect(this, CObject::ClassSolar, Id);
}

void FClientSolarGameobj::PostCreateInit()
{
    // FUN_00547850: then the nebula at the position into +0x38, its fog factor into +0x3c
    // (FUN_005553b0).
    FClientEquippedObj::PostCreateInit();
    FNebulaEffect* const Nebula =
        StarSysFindNebula(&get_position(), &NebulaFogFactor, nullptr);
    CurrentNebula = Nebula;
}

void FClientSolarGameobj::update(float Dt)
{
    // FUN_00547880. In multiplayer the CSolar (no null test) runs the dumb update.
    if (!SinglePlayer())
        NarrowObject(this, CObject::ClassSolar)->update(Dt, CObject::UPDATE_DUMB);

    FClientEquippedObj::update(Dt);

    if (JumpGateEffect != nullptr)
        JumpGateEffect->Update(Dt); // FUN_00502f00

    // The star's slot 2 (LAB_00511690).
    if (StarSphere != nullptr)
    {
        StarSphere->UpdateIntensity(Dt);
    }
}

namespace
{
    // DAT_00678b88 -- solar.cpp's 3DMathEngine, acquired on first use by the radius slot.
    I3DMathEngine* G_SolarMath = nullptr;
}

float FClientSolarGameobj::GetPhysicalRadius(Vector& Center)
{
    // LAB_00548110 -- the solar's radius about Center. A star gives its owner's position and
    // its glow extent.
    if (StarSphere != nullptr)
    {
        Vector StarPos;
        StarSphere->GetOwnerPosition(&StarPos);
        Center = StarPos;
        return StarSphere->MaxGlowScale();
    }

    // A planet / star / moon type (TypeBits & 7; no null test on the narrowed object) -> the
    // engine instance's extent, Center taken to world space.
    CSimple* const Simple = static_cast<CSimple*>(NarrowObject(this, CObject::ClassSolar));
    if ((Simple->TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        float Radius = 0.0f;
        long const Inst = get_index();
        DALib::g_Engine->GetInstanceExtent(Inst, 0u,
                                         &Radius, &Center);
        Transform const& Xform = reinterpret_cast<Transform const&>(get_orientation());
        if (G_SolarMath == nullptr)
            G_SolarMath = Acquire3DMathEngine();
        Vector World;
        G_SolarMath->TransformXform(World, Xform, Center);
        Center = World;
        return Radius;
    }

    return FClientGameobj::GetPhysicalRadius(Center);
}

unsigned* FClientSolarGameobj::SubmitDraw(unsigned* OutLod, FSpaceCamera* Camera, unsigned CachedLod,
                                       Transform const* Xform, void* Extra)
{
    // LAB_00548220 -- the solar draw. Every path that draws nothing returns LOD {0, 0xffff}.
    unsigned Lod = 0xffff0000u;
    CSimple* const Simple = static_cast<CSimple*>(NarrowObject(this, CObject::ClassSolar));

    // A star is drawn only with option 0x24 on, and gives {4, 0xffff}.
    if (StarSphere != nullptr)
    {
        if (GetGameOption(kGameOptSun) == 0)
        {
            *OutLod = Lod;
            return OutLod;
        }
        StarSphere->DrawSimple(Camera);
        *OutLod = 0xffff0004u;
        return OutLod;
    }

    unsigned const TypeBits = Simple->TypeBits;
    bool bSubmit = false;
    if ((TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        // Planet / star / moon -> drawn only with option 0x23 on.
        if (GetGameOption(kGameOptPlanets) == 0)
        {
            *OutLod = Lod;
            return OutLod;
        }
        bSubmit = true;
    }
    else if ((TypeBits & OBJ_BLACKHOLE) != 0)
    {
        *OutLod = Lod;
        return OutLod;
    }
    else if (((TypeBits >> 9) & 1u) == 0)
    {
        // Not a waypoint solar (bit 9) -> the ordinary draw.
        bSubmit = true;
    }

    if (bSubmit)
    {
        // EquippedObj's draw FUN_00533780 into a temporary.
        unsigned Temp = 0;
        unsigned* const Result =
            FClientEquippedObj::SubmitDraw(&Temp, Camera, CachedLod, Xform, Extra);
        *OutLod = *Result;
        return OutLod;
    }

    // The waypoint marker -- only while the software cursor is drawn and the HUD_Waypoint
    // exists and is active; its fade is fetched before the active test.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        *OutLod = Lod;
        return OutLod;
    }
    HUD_Waypoint* const Waypoint = GetHudWaypoint();
    if (Waypoint == nullptr)
    {
        *OutLod = Lod;
        return OutLod;
    }
    bool const bActive = GetHudWaypoint()->IsActive();
    float const Fade = GetHudWaypoint()->GetScale();
    if (!bActive)
    {
        *OutLod = Lod;
        return OutLod;
    }

    // Size: distance beyond 2500 (DAT_005db7d8) * 0.0005 (DAT_005e04d8), capped at 99
    // (DAT_005e04d4).
    unsigned long Color = G_NnPaletteViolet;
    float Size = 1.0f;
    IObjRW* const Player = GetPlayerObjRW();
    if (Player != nullptr)
    {
        Vector const& PlayerPos = Player->get_position();
        Vector const& Pos = get_position();
        double const Dx = static_cast<double>(Pos.x) - PlayerPos.x;
        double const Dy = static_cast<double>(Pos.y) - PlayerPos.y;
        double const Dz = static_cast<double>(Pos.z) - PlayerPos.z;
        double const Distance = std::sqrt((Dy * Dy + Dx * Dx) + Dz * Dz);
        if (Distance > 2500.0)
        {
            double const Scaled = Distance * static_cast<double>(0.0005f);
            Size = static_cast<float>(Scaled);
            if (Scaled > 99.0)
                Size = 99.0f;
        }
    }

    // FUN_00433f40's answer is the new LOD {answer, 0xffff}.
    unsigned char ColorBytes[4];
    std::memcpy(ColorBytes, &Color, sizeof(ColorBytes));
    ColorBytes[3] = static_cast<unsigned char>(
        static_cast<long>(static_cast<double>(ColorBytes[3]) * Fade));
    long const Inst = get_index();
    int const Answer = SubmitWin3DMaterialEngineInstance(
        Camera, static_cast<intptr_t>(Inst), 1, ColorBytes, 0, Size, 0,
        0u);
    Lod = 0xffff0000u | static_cast<unsigned short>(Answer);

    // Bit 9 is re-read.
    if (static_cast<unsigned short>(Answer) < 3 ||
        ((static_cast<CSimple*>(NarrowObject(this, CObject::ClassSolar))->TypeBits >> 9) & 1u) == 0)
    {
        *OutLod = Lod;
        return OutLod;
    }

    // The outline pass (FUN_00434630); 255.0f is DAT_005c75d8.
    unsigned char Outline[4];
    Outline[0] = 0xff;
    Outline[1] = 0x80;
    Outline[2] = 0xff;
    Outline[3] = static_cast<unsigned char>(static_cast<long>(static_cast<double>(Fade) * 255.0f));
    long const OutlineInst = get_index();
    SubmitWin3DTintedEngineInstanceWrapped(
        Camera, static_cast<intptr_t>(OutlineInst), 1, Outline, 0, Size,
        0u);
    *OutLod = Lod;
    return OutLod;
}

void FClientSolarGameobj::OnSurfaceCollisionHit(FClientCollisionRecord const* Contact, void const* B, FClientGameobj* Other,
                                  void const* D)
{
    // LAB_00548520: a solar of type bits 0..3 ignores the hit (no null test on the narrowed
    // object).
    if ((static_cast<CSimple*>(NarrowObject(this, CObject::ClassSolar))->TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    FClientEquippedObj::OnSurfaceCollisionHit(Contact, B, Other, D);
}

void FClientSolarGameobj::OnMunitionHit(FClientCollisionRecord const* A, void const* B, FClientGameobj* Munition)
{
    // LAB_00548570: the same test.
    if ((static_cast<CSimple*>(NarrowObject(this, CObject::ClassSolar))->TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    FClientEquippedObj::OnMunitionHit(A, B, Munition);
}

void FClientSolarGameobj::Explode(Vector const* Pos)
{
    // LAB_005485b0
    FClientEquippedObj::Explode(Pos);
}

void FClientSolarGameobj::ReadIni(INI_Reader& Reader)
{
    // FUN_005485c0. The EquippedObj body FUN_00533e10 is called directly (not the solar's own
    // slot 92).
    FClientEquippedObj::PostCreateInit();

    while (Reader.read_value())
    {
        if (Reader.is_value("ring"))
        {
            // A new TexturePanels (FUN_0050bfa0); nothing keeps the pointer but the panels'
            // global list.
            TString<0x20> Zone;
            Zone = Reader.get_value_string(0);
            TString<0x104> File;
            File = Reader.get_value_string(1);
            TexturePanelsCreate()->Load(File.Data, Zone.Data);
        }
        else if (Reader.is_value("burn_color"))
        {
            // Retail tests "burn_color" a second time (always true) and reads value 1, value 0,
            // value 2.
            float const Green = Reader.get_value_float(1);
            float const Red = Reader.get_value_float(0);
            float const Blue = Reader.get_value_float(2);
            float const kInv255 = 1.0f / 255.0f; // DAT_005c7f68
            BurnColor.r = Red * kInv255;
            BurnColor.g = Green * kInv255;
            BurnColor.b = Blue * kInv255;
        }
        else if (Reader.is_value("dock_script"))
        {
            DockScript = Reader.get_value_string();
        }
        else if (Reader.is_value("voice"))
        {
            // No null test on the narrowed object.
            char const* const Voice = Reader.get_value_string();
            CSolar* const Solar = static_cast<CSolar*>(NarrowObject(this, CObject::ClassSolar));
            Solar->VoiceId = CreateID(Voice);
        }
        else if (Reader.is_value("jump_effect"))
        {
            JumpEffectId.Id = CreateID(Reader.get_value_string());
        }
        else if (Reader.is_value("star"))
        {
            // FUN_0050c630 (a listed star).
            StarSphere = StarSphereCreateListed(this);
            char Path[0x104];
            GetFileSysPath(Path, "solar\\stararch.ini", DALib::g_Data);
            StarSphere->Load(Path, Reader.get_value_string());
        }
    }

    // The nebula into +0x38, its fog factor into +0x3c (FUN_005553b0).
    FNebulaEffect* const Nebula =
        StarSysFindNebula(&get_position(), &NebulaFogFactor, nullptr);
    CurrentNebula = Nebula;
}

FClientGameobj* ClientGameobj_CreateSolar()
{
    return new FClientSolarGameobj();
}
