// The game object of equipped things (CClientEquippedObj: fuse and equipment effect lists,
// damage, explosion and tractor handling) and the solar game object (CClientSolarGameobj).
//
// The classes are declared in Objects/EquippedObj.h and ClientSolarGameobj.h; the base
// class is in GameObj.cpp.
//
// Retail: freelancer.exe, Client\space\EquippedObj.cpp.

#include "EquippedObj.h"
#include "ClientSolarGameobj.h"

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
#include "Common/NewCharDB.h"      // pub::m_StateGraph::get_state_graph
#include "Server/Pub.h"       // IServer (DAT_0067ecd0)
#include "Server/SpaceObjInfo.h"      // DestroyType
#include "Common/CmnMisc.h"         // SinglePlayer, GetFileSysPath (Common exports)
#include "DACOM/DACOM.h"               // FDUMP
#include "Common/Goods.h"        // FindHardpoint_PS / HardpointInfo
#include "Common/PhySys.h"       // Collision::CalcCollisionDamage
#include "Space/Effects/EffectTypes.h"    // EffectTypeWithinPerf (FUN_004fd570)
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"       // SetFadeImmediate (FUN_00412070)
#include "Common/Graphics/EngineLight.h"        // m_EngineLight setters (FUN_00544230)
#include "Core/GameOptions.h"        // GetGameOption (FUN_005792b0)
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
#include "Space/SceneObjDraw.h" // SetAppearanceInstanceValue (FUN_00533880), FUN_00533930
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
    // .rdata:005de4c4 -- FUN_00533d10's FDUMP file argument.
    char const g_EquippedObjSourceFile[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp";
}

// ===========================================================================
// EquippedObj
// ===========================================================================

EquippedFuseList::EquippedFuseList(unsigned char inAllocatorByte)
{
    // Inlined in FUN_00532bc0. Only the head's links are written; its ClientFuse payload stays
    // raw memory.
    allocatorByte = inAllocatorByte;
    FuseBurnNode* const newHead = static_cast<FuseBurnNode*>(::operator new(sizeof(FuseBurnNode)));
    newHead->next = newHead;
    newHead->prev = newHead;
    head = newHead;
    count = 0;
}

EquippedFuseList::~EquippedFuseList()
{
    // FUN_005359c0. Retail calls the fuse's destructor (vt+0 with 0) and frees the node;
    // `delete Node` does the same two steps.
    FuseBurnNode* const listHead = head;
    FuseBurnNode* node = listHead->next;
    while (node != listHead)
    {
        FuseBurnNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        count = count - 1;
        node = next;
    }
    ::operator delete(head);
    head = nullptr;
    count = 0;
}

EquipFXList::EquipFXList(unsigned char inAllocatorByte)
{
    // Inlined in FUN_00532bc0.
    allocatorByte = inAllocatorByte;
    EquipFXListNode* const newHead = static_cast<EquipFXListNode*>(::operator new(sizeof(EquipFXListNode)));
    newHead->next = newHead;
    newHead->prev = newHead;
    head = newHead;
    count = 0;
}

EquipFXList::~EquipFXList()
{
    // FUN_004a2d30, the shared pointer-list destructor: the wrappers are not touched.
    EquipFXListNode* const listHead = head;
    EquipFXListNode* node = listHead->next;
    while (node != listHead)
    {
        EquipFXListNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        ::operator delete(node);
        count = count - 1;
        node = next;
    }
    ::operator delete(head);
    head = nullptr;
    count = 0;
}

CClientEquippedObj::CClientEquippedObj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
    // EH state 0 -> 1 (unwind FUN_004a2d30).
    , m_EquipFX((unsigned char)(int)kind)
    // EH state 1 -> 2 (unwind FUN_005359c0).
    , m_Fuses((unsigned char)(int)kind)
{
    // FUN_00532bc0. Retail's flag store sits before the two list builds; nobody reads the
    // byte while they run.
    m_EquipFlags = (unsigned char)(m_EquipFlags & 0xfe);

    // The sub-target map at +0xcc is m_SubTargets' own constructor in the port.
    m_CloakOverrideActive = 0;
}

CClientEquippedObj::~CClientEquippedObj()
{
    // FUN_00532d40 (this = the CBase sub-object). The equip-FX wrappers are deleted first
    // (FUN_00533080's body, ClientEquipFX.cpp).
    ClearEquipFX();

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    // Every fuse of the archetype's fuse list (arch +0x78; the port's Archetype::EqObj keeps a
    // vector* there, null for an empty list) found in the fuse DB is UnLoad'ed.
    Archetype::CEqObjArchetype const* const eqArch = static_cast<Archetype::CEqObjArchetype const*>(eqObj->m_Archetype);
    if (eqArch->m_Fuses != nullptr)
    {
        std::vector<Archetype::GroupFuse> const& archFuses = *eqArch->m_Fuses;
        size_t fuseIndex = 0;
        for (fuseIndex = 0; fuseIndex < archFuses.size(); ++fuseIndex)
        {
            CClientFuse* const proto = ClientFuseDB::Find(archFuses[fuseIndex].fuse.m_ID);
            if (proto != nullptr)
                proto->UnLoad();
        }
    }
    // The same for every archgroup's fuse ignitions.
    ArchGrpTraverser groupCursor;
    ArchGroup* group = eqObj->m_ArchGroups.Traverse(groupCursor);
    while (group != nullptr)
    {
        Archetype::FuseIgnitionList const& ignitions = group->FuseIgnitions();
        if (ignitions.items != nullptr)
        {
            std::vector<Archetype::GroupFuse> const& groupFuses = *ignitions.items;
            size_t groupFuseIndex = 0;
            for (groupFuseIndex = 0; groupFuseIndex < groupFuses.size(); ++groupFuseIndex)
            {
                CClientFuse* const proto = ClientFuseDB::Find(groupFuses[groupFuseIndex].fuse.m_ID);
                if (proto != nullptr)
                    proto->UnLoad();
            }
        }
        group = eqObj->m_ArchGroups.Traverse(groupCursor);
    }

    // Emptied here (FUN_00535ad0), in retail's order; m_SubTargets' own destructor frees the
    // rest after the body.
    m_SubTargets.clear();

    // Retail then inlines the fuse list's and the equip-FX list's destructors: here
    // ~EquippedFuseList (+0xc0) and ~EquipFXList (+0xb4) run as members after ~m_SubTargets
    // (+0xcc), in that order, then GameObject's destructor FUN_005394b0.
}

void CClientEquippedObj::Notify(Event code, void* param)
{
    // FUN_00534730 (INotify slot 0 on the +0xac sub-object).
    switch ((int)code)
    {
    case INotify::EQUIP_SEPARATED:
    {
        // An attached part came off. Its debris object is taken over before the slot-85
        // test; AttachedEquipArch is fetched for SeparationExplosion first.
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(param);
        CObject* const partObject = attached->RetrieveDebrisObject();
        if (IsExploding())
        {
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->m_DebrisType, nullptr);
        }
        else
        {
            IDString const* const explosion = &attached->AttachedEquipArch()->m_SeparationExplosion;
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->m_DebrisType, explosion);
        }
        break;
    }
    case INotify::EQUIP_DETACHED_IN_PLACE:
        // The part's effects stop (FUN_004fd230, no new owner).
        m_EffectList.DetachPart(
                                static_cast<CAttachedEquip*>(param)->GetRootIndex(), nullptr);
        break;
    case INotify::ARCH_GROUP_SEPARATED:
    {
        // A CArchGroup was destroyed; as EQUIP_SEPARATED (ExplosionTypeName is fetched first).
        ArchGroup* const group = static_cast<ArchGroup*>(param);
        CObject* const partObject = group->RetreiveDestroyedObj();
        if (IsExploding())
        {
            SpawnPartDebris(partObject, &group->DebrisTypeName(), nullptr);
        }
        else
        {
            IDString const* const explosion = &group->ExplosionTypeName();
            SpawnPartDebris(partObject, &group->DebrisTypeName(), explosion);
        }
        break;
    }
    case INotify::ARCH_GROUP_DETACHED_IN_PLACE:
        m_EffectList.DetachPart(static_cast<ArchGroup*>(param)->GetRootIndex(),
                                nullptr);
        break;
    default:
        break;
    }
}

void CClientEquippedObj::SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                                         IDString const* explosion)
{
    // FUN_00533d10. A missing [Debris] record warns and takes the default.
    DebrisArch* debrisArch = FindDebrisArch(debrisType);
    if (debrisArch == nullptr)
    {
        char const* const archName = partObject->GetArchetype()->m_Nickname.GetString();
        char const* const typeName = debrisType->GetString();
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: ID(0x%X) Exploding: Couldn't find debris_type[%s] with "
              "archetype[%s], using default.",
              g_EquippedObjSourceFile, 0x1e8, GetID(), typeName, archName);
        debrisArch = GetDefaultDebrisArch();
    }

    // The part's effects move to the debris.
    CClientDebrisGameobj* const debris = CreateDebrisGameobjForObject(partObject, debrisArch);
    m_EffectList.DetachPart(partObject->m_EngineInstanceID, debris);

    // A named explosion starts on the Debris gameobj at this Gameobj's position; an unknown
    // one warns.
    if (explosion == nullptr || explosion->IsEmpty())
        return;
    Archetype::Explosion* const expl = Archetype::GetExplosion(*explosion);
    if (expl != nullptr)
    {
        debris->m_Actions.Add(CAction_Explode::Create(expl, debris, &GetPosition()));
        return;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Couldn't find separation_explosion[%s], skipping.",
          g_EquippedObjSourceFile, 0x202, explosion->GetString());
}

void CClientEquippedObj::PostCreateInit()
{
    // FUN_00533e10 -- ported as CClientGameobj::RebuildEquipFX (ClientEquipFX.cpp).
    RebuildEquipFX();
}

void CClientEquippedObj::Update(float dt)
{
    // FUN_00534010. Also called directly by the ship and solar updates.
    CClientGameobj::Update(dt);

    // The equip-FX list (EquipFXListNode, ClientEquipFX.h), the head re-read at every loop
    // test. A wrapper whose Update answers false is deleted and its node freed; the walk goes
    // on from the old Next.
    EquipFXListNode* node = m_EquipFX.head->next;
    while (node != m_EquipFX.head)
    {
        if (node->wrapper->Update(dt))
        {
            node = node->next;
            continue;
        }
        delete node->wrapper;
        EquipFXListNode* const next = node->next;
        node->prev->next = next;
        next->prev = node->prev;
        ::operator delete(node);
        m_EquipFX.count = m_EquipFX.count - 1;
        node = next;
    }

    FuseBurnNode* const fuseListHead = m_Fuses.head;
    for (FuseBurnNode* node = fuseListHead->next; node != fuseListHead; node = node->next)
        node->live.Burn(dt);
}

unsigned* CClientEquippedObj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    // FUN_00533710. The narrowed CEqObj is read with no null test. A fully cloaked object
    // (>= 1.0f; below and unordered draw) gets LOD {1, 0xffff}, i.e. not drawn.
    CEqObj const* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    if (eqObj->m_CloakPercent >= 1.0f)
    {
        *outLOD = 0xffff0001;
        return outLOD;
    }
    return CClientGameobj::PickLOD(outLOD, camera, cachedLOD);
}

namespace
{
    // The CEqObj fetch inlined twice in FUN_00533780.
    CEqObj* EquippedObjEqObj(CClientEquippedObj* self)
    {
        CObject* const obj = self->m_Object;
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }
}

// FUN_00533780 -- CClientEquippedObj::SubmitDraw (vtable +0x188).
unsigned* CClientEquippedObj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // FUN_00533780. Retail also tests `this` for null; a virtual call cannot arrive with a null
    // `this`. The CEqObj's +0x140 is read with no test; not above 0 (NaN included) takes the
    // else branch.
    CEqObj* const eqObj = EquippedObjEqObj(this);
    float const fade = eqObj->m_CloakPercent;
    if (fade > 0.0f)
    {
        // FUN_00533880 with the float's bits.
        float const opacity = (float)(1.0 - (double)fade);
        m_CloakOverrideActive = 1;
        long const inst = GetIndex();
        SetAppearanceInstanceValue((intptr_t)inst, AsOpaqueDword(opacity));

        // A non-nomad archetype -> FUN_00533930(3, &Extra), the result ignored.
        CEqObj* const again = EquippedObjEqObj(this);
        if (again != nullptr)
        {
            Archetype::CEqObjArchetype* const arch = again->Eqobjarch();
            if (arch != nullptr && !arch->m_Nomad)
                GetAppearanceOverrideMaterial(3, &extra);
        }
    }
    else if (m_CloakOverrideActive != 0)
    {
        m_CloakOverrideActive = 0;
        long const inst = GetIndex();
        if (inst != -1)
            RemoveAppearanceInstanceValue((int)inst);
    }

    // FUN_00539980 called directly (not through the vtable), Extra as possibly rewritten above.
    CClientGameobj::SubmitDraw(outLOD, camera, cachedLOD, xform, extra);
    return outLOD;
}

void CClientEquippedObj::PreSubmitDraw()
{
    // LAB_0051b480: a jump to the empty LAB_00401e90 -- the same body as GameObject's slot 96.
}

void CClientEquippedObj::ApplyDamageList(DamageList const& damage)
{
    // FUN_005339e0: multiplayer only. Each arm narrows the object by 0x103 again and uses it
    // with no null test.
    if (!SinglePlayer())
    {
        for (std::list<DamageEntry>::const_iterator it = damage.m_Entries.begin();
             it != damage.m_Entries.end(); ++it)
        {
            DamageEntry const& entry = *it;
            if (entry.m_SubObjID == SUBOBJ_ID_ROOT)
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetHitPts(entry.m_HitPts);
            }
            else if (entry.m_SubObjID == SUBOBJ_ID_POWER)
            {
                // Written directly (+0x198).
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->m_Power = entry.m_HitPts;
            }
            else if (SubObjectID::IsEquipID(entry.m_SubObjID))
            {
                // No equipment with that id -> the next entry.
                CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
                CEquip* const equip = eqObj->m_EquipManager.FindByID(entry.m_SubObjID);
                if (equip == nullptr)
                    continue;
                if ((int)damage.m_Cause == 0x13)
                {
                    // Cause 0x13 (shield battery). Retail casts to CEShield with no type test
                    // (00533af1); the port skips an entry that names no shield.
                    CEShield* const shield = CEShield::Cast(equip);
                    if (shield == nullptr)
                        continue;
                    shield->ShieldBatteryBoost(entry.m_HitPts);
                }
                else if (equip->m_Type == EQUIP_TYPE_CARGO &&
                         static_cast<CECargo*>(equip)->m_Count > 1 && entry.m_HitPts == 0.0f)
                {
                    // Stacked cargo whose entry is exactly 0 loses one unit.
                    static_cast<CECargo*>(equip)->RemoveFromStack(1);
                }
                else
                {
                    equip->SetHitPoints(entry.m_HitPts);
                }
            }
            else
            {
                // A collision group.
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)
                    ->SetSubObjHitPts(entry.m_SubObjID, entry.m_HitPts);
            }
        }
    }

    // In single player too.
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->DestroySubObjs(damage, true);
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->m_EquipManager.CleanUp();
}

void CClientEquippedObj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // FUN_005340b0. B is the hit sub-object id (its low word).
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(b);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        // FUN_00533100 inlined.
        CClientEquip* const wrapper = FindEquipFX(subObj);
        // A shield wrapper (equipment type 0x100; the equipment is not null-tested).
        if (wrapper != nullptr && wrapper->m_Equip->m_Type == EQUIP_TYPE_SHIELD)
        {
            // Fetched and dropped -- leftovers of the inlined body.
            (void)GetVelocity();
            (void)other->GetVelocity();
            (void)other->GetMass();
            CliShieldEquipFXCollisionHit(wrapper, contact, other, d);
            return;
        }
    }
    CClientGameobj::OnSurfaceCollisionHit(contact, b, other, d);
}

void CClientEquippedObj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // FUN_00534190. B is the hit sub-object id (its low word).
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(b);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        // FUN_00533100 inlined, as in slot 104.
        CClientEquip* const wrapper = FindEquipFX(subObj);
        if (wrapper != nullptr && wrapper->m_Equip->m_Type == EQUIP_TYPE_SHIELD)
        {
            CliShieldEquipFXMunitionHit(wrapper, a, munition);
            return;
        }
    }
    CClientGameobj::OnMunitionHit(a, b, munition);
}

void CClientEquippedObj::SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj)
{
    // LAB_005356c0: the map's operator[] (insert FUN_00535dd0).
    EquipSubTarget& entry = m_SubTargets[subObj];
    entry.targetID = targetID;
    entry.targetSubObj = targetSubObj;
}

void CClientEquippedObj::ApplySubTarget(unsigned short subObj)
{
    // FUN_005357f0. Insert without replace (FUN_00535b80).
    std::pair<std::map<unsigned short, EquipSubTarget>::iterator, bool> const inserted =
        m_SubTargets.insert(std::make_pair(subObj, EquipSubTarget()));
    EquipSubTarget const& entry = inserted.first->second;

    if (entry.targetID == 0)
        return;
    CClientGameobj* const target = ClientObjDB_FindObject(entry.targetID, 0);
    if (target == nullptr)
        return;

    if (subObj == SUBOBJ_ID_NONE)
    {
        // Unchanged when this object already targets the same object on the same sub-object.
        IObjRW* current = nullptr;
        unsigned short currentSub = SUBOBJ_ID_NONE;
        GetTarget(current);
        GetSubtarget(currentSub);
        if (current != nullptr)
        {
            unsigned const currentID = current->GetID();
            unsigned const targetGoID = target->GetID();
            if (currentID == targetGoID && currentSub == entry.targetSubObj)
                return;
        }
    }
    else
    {
        // The gun at SubObj (no null test on the narrowed object); unchanged when it already
        // targets the Gameobj's object on the same sub-object.
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->m_EquipManager.FindByID(subObj);
        if (equip == nullptr)
            return;
        CEGun* const gun = CEGun::Cast(equip);
        if (gun == nullptr)
            return;
        CSimple* gunTarget = nullptr;
        unsigned short gunSub = SUBOBJ_ID_NONE;
        gun->GetTarget(gunTarget, gunSub);
        if (gunTarget != nullptr)
        {
            unsigned const targetGoID = target->GetID();
            if (gunTarget->m_ID == targetGoID && gunSub == entry.targetSubObj)
                return;
        }
    }

    // IObjAffect slot 17.
    static_cast<IObjAffect*>(this)->SetGunTarget(&subObj, static_cast<IObjRW*>(target),
                                            entry.targetSubObj, 0);
}

void CClientEquippedObj::Explode(Vector const* pos)
{
    // FUN_00533be0 -- the explosion of an equipped object. Every attached piece that is not a
    // shield (type 0x100) separates; every piece is then destroyed. No null test on the
    // narrowed object.
    EquipTraverser walk;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;
        CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
        if (attached != nullptr && equip->m_Type != EQUIP_TYPE_SHIELD)
            attached->SetFate(DamageEntry::SubObjFate::SEPARATED);
        equip->Destroy();
    }

    // Every collision group not already destroyed (State 3) is killed.
    ArchGrpTraverser groups;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        ArchGroup* const group = eqObj->m_ArchGroups.Traverse(groups);
        if (group == nullptr)
            break;
        if (group->m_State == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(DamageEntry::SubObjFate::DESTROYED);
    }

    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->m_ArchGroups.DestroyDeadGroups();
    CClientGameobj::Explode(pos);
}

bool CClientEquippedObj::UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT)
{
    // FUN_005343d0
    FuseBurnNode* const sentinel = m_Fuses.head;
    bool found = false;
    for (FuseBurnNode* node = sentinel->next; node != sentinel && !found; node = node->next)
    {
        if (node->live.Name().m_ID == fuseID->m_ID)
        {
            found = true;
            node->live.UnBurn(subObjID, atT);
        }
    }
    return found;
}

bool CClientEquippedObj::IsDeathFuseBurning()
{
    // FUN_00534420
    FuseBurnNode* const sentinel = m_Fuses.head;
    for (FuseBurnNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (node->live.IsDeathFuse() && !node->live.IsSpent())
            return true;
    }
    return false;
}

bool CClientEquippedObj::IsDying() const
{
    // LAB_00534860: a tail jump through this object's own vtable +0x1c8 (slot 114).
    return const_cast<CClientEquippedObj*>(this)->IsDeathFuseBurning();
}

int CClientEquippedObj::ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const
{
    // LAB_00535650. The base result is returned unchanged.
    int const result = IObjInspectImpl::ScanCargo(scanned, outCargo);
    if (IsPlayerShipID(GetID()))
    {
        // The scanned id is read first.
        unsigned const scannedID = scanned->GetID();
        unsigned const selfID = GetID();
        LocalServer()->SPScanCargo(selfID, scannedID, GetPlayerConnectionID());
    }
    return result;
}

int CClientEquippedObj::FireWeapons(unsigned short const* equipIDs, unsigned count,
                                Vector const* targetPos, int sourceClient)
{
    // FUN_00534870 -- ported as CliShipFireWeapons (CliLauncher.cpp), which takes the
    // IObjAffect sub-object (this + 4) as retail's adjustor this.
    return (int)CliShipFireWeapons(this, equipIDs, count,
                                               targetPos, sourceClient);
}

namespace
{
    // The tractor slots' target narrowing: the cobject, kept only when its class carries all of
    // 0x803 (CLoot), null otherwise.
    CLoot* TractorLootOf(IObjRW* target)
    {
        CObject* const obj = const_cast<CObject*>(target->Cobject());
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_LOOT))
            return nullptr;
        return static_cast<CLoot*>(obj);
    }

    // The IObjAffect slots' "local request" test: SourceClient -1, or the player's own
    // connection (DAT_00673344).
    bool IsLocalRequest(int sourceClient)
    {
        return sourceClient == -1 ||
               (unsigned)sourceClient == GetPlayerConnectionID();
    }
}

int CClientEquippedObj::TractorAll(unsigned short const* equipID,
                                std::vector<IObjRW*> const& targets, int sourceClient)
{
    // LAB_00535010 (on the IObjAffect sub-object; Ghidra left the body as data).
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->m_EquipManager.FindByID(*equipID);
    if (equip == nullptr)
        return -2;

    // The targets are not null-tested; no destroyed test. Retail calls CETractor::AddTarget on
    // whatever equipment the id names (005350e8); the port takes an id that names no tractor as
    // a missing one.
    CETractor* const tractor = CETractor::Cast(equip);
    if (tractor == nullptr)
        return -2;
    int accepted = 0;
    for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
    {
        if (tractor->AddTarget(TractorLootOf(*it)) == TRACTOR_OK)
            accepted = accepted + 1;
    }
    if (accepted <= 0)
        return -4;

    if (!local)
        return 0;

    // The server hears the id of EVERY target, accepted or not (IServer slot 5).
    TractorObjectsInfo info;
    info.objectID = GetID();
    info.tractorEquipID = *equipID;
    info.Pad_0x06 = 0;
    for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
        info.targetIDs.push_back((*it)->GetID());
    LocalServer()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

int CClientEquippedObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    // FUN_00534e60 (on the IObjAffect sub-object; Ghidra left it undisassembled). The
    // single-target form of slot 15.
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    if (target == nullptr)
        return -4;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->m_EquipManager.FindByID(*equipID);
    if (equip == nullptr)
        return -2;

    // The equipment is used as found; any failure code -> -5.
    if (static_cast<CETractor*>(equip)->AddTarget(TractorLootOf(target)) != TRACTOR_OK)
        return -5;

    if (!local)
        return 0;

    TractorObjectsInfo info;
    info.objectID = GetID();
    info.tractorEquipID = *equipID;
    info.Pad_0x06 = 0;
    info.targetIDs.push_back(target->GetID());
    LocalServer()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

int CClientEquippedObj::SetGunTarget(unsigned short const* equipID, IObjRW* target,
                                unsigned short subTarget, int sourceClient)
{
    // FUN_005351d0 -- ported as CliEquippedObjSetGunTarget (CliLauncher.cpp).
    return CliEquippedObjSetGunTarget(this, equipID, target, subTarget,
                                      sourceClient);
}

int CClientEquippedObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    // LAB_00535330 -- ported as CliShipActivateEquip (CliLauncher.cpp); 0 on every path.
    return CliShipActivateEquip(this, equipID,
                                (unsigned char)activate, sourceClient);
}

int CClientEquippedObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    // LAB_00535470 (on the IObjAffect sub-object): use a repair kit / shield battery from the
    // cargo hold. There is no single-player test here.
    if (!IsLocalRequest(sourceClient))
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CECargo* const cargo = CECargo::Cast(eqObj->m_EquipManager.FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp", 0x540,
              "EqObj::use_item() couldn't find target item on Client request.");
        return -2;
    }

    const unsigned useCount = (cargo->m_Count < count) ? cargo->m_Count : count;

    const Archetype::AClassType classType = cargo->m_Arch->GetClassType();
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        // Only while the hull is below full (equal, above or unordered skip).
        CEqObj* const hull = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (!(hull->GetRelativeHealth() < 1.0f))
            return 0;
    }
    else if (classType == Archetype::A_CLASS_SHIELD_BATTERY)
    {
        // A shield battery only while some shield is below full and has hit points at all.
        // The object is re-narrowed on every step, as retail does.
        EquipTraverser walk((int)EQUIP_TYPE_SHIELD);
        for (;;)
        {
            CEqObj* const owner = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
            CEquip* const shield = owner->m_EquipManager.Traverse(walk);
            if (shield == nullptr)
                return 0;
            if (!(shield->GetRelativeHealth() < 1.0f))
                continue;
            if (shield->GetMaxHitPoints() > 0.0f)
                break;
        }
    }
    else
    {
        return 0;
    }

    // IServer slot 56, no null test.
    SPUseItem info;
    info.objectID = GetID();
    info.itemID = equipID;
    info.count = (unsigned short)useCount;
    LocalServer()->SPRequestUseItem(info, GetPlayerConnectionID());
    return 0;
}

// ===========================================================================
// Solar
// ===========================================================================

CClientSolarGameobj::CClientSolarGameobj()
    : CClientEquippedObj(ClientGameobjKind::SOLAR)
{
    // FUN_005475b0. m_DockScript's buffer past the first char is not written.
    m_StarSphere = 0;
    m_DockScript.length = 0;
    m_DockScript.data[0] = '\0';
    m_TradeLaneIdle = 1;
    m_BurnColor.r = 1.0f;
    m_BurnColor.g = 1.0f;
    m_BurnColor.b = 1.0f;
    m_JumpEffectID.Clear();
    m_JumpGateEffect = nullptr;
}

CClientSolarGameobj::~CClientSolarGameobj()
{
    // FUN_00547680. The m_JumpGateEffect field (dtor FUN_00502e40) is not written back.
    if (m_JumpGateEffect != nullptr)
        delete m_JumpGateEffect;
    // Disconnect from the ObjDB (DAT_00678a2c) and from this INotify; no null test on the
    // narrowed object.
    if (m_Object != nullptr)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        eqObj->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
}

// CClientSolarGameobj::notify (FUN_005478f0) is defined after the ship's, next to the
// createeffect helpers both use.

void CClientSolarGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_005477d0
    CreateOpenConnect(this, CObject::CLASS_SOLAR, arch);
}

bool CClientSolarGameobj::Find(unsigned const& id)
{
    // FUN_00547760
    return FindAndConnect(this, CObject::CLASS_SOLAR, id);
}

void CClientSolarGameobj::PostCreateInit()
{
    // FUN_00547850: then the nebula at the position into +0x38, its fog factor into +0x3c
    // (FUN_005553b0).
    CClientEquippedObj::PostCreateInit();
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

void CClientSolarGameobj::Update(float dt)
{
    // FUN_00547880. In multiplayer the CSolar (no null test) runs the dumb update.
    if (!SinglePlayer())
        ObjectCast<CObject>(m_Object, CObject::CLASS_SOLAR)->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    if (m_JumpGateEffect != nullptr)
        m_JumpGateEffect->Update(dt); // FUN_00502f00

    // The star's slot 2 (LAB_00511690).
    if (m_StarSphere != nullptr)
    {
        m_StarSphere->UpdateIntensity(dt);
    }
}

namespace
{
    // DAT_00678b88 -- solar.cpp's 3DMathEngine, acquired on first use by the radius slot.
    CI3DMathEngine* g_SolarMath = nullptr;
}

float CClientSolarGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    // LAB_00548110 -- the solar's radius about Center. A star gives its owner's position and
    // its glow extent.
    if (m_StarSphere != nullptr)
    {
        Vector starPos;
        m_StarSphere->GetOwnerPosition(&starPos);
        center = starPos;
        return m_StarSphere->MaxGlowScale();
    }

    // A planet / star / moon type (TypeBits & 7; no null test on the narrowed object) -> the
    // engine instance's extent, Center taken to world space.
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);
    if ((simple->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        float radius = 0.0f;
        long const inst = GetIndex();
        DALib::g_Engine->GetInstanceExtent(inst, 0,
                                         &radius, &center);
        Transform const& xform = reinterpret_cast<Transform const&>(GetOrientation());
        if (g_SolarMath == nullptr)
            g_SolarMath = Acquire3DMathEngine();
        Vector world;
        g_SolarMath->TransformXform(world, xform, center);
        center = world;
        return radius;
    }

    return CClientGameobj::GetPhysicalRadiusAndCenter(center);
}

unsigned* CClientSolarGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                       Transform const* xform, void* extra)
{
    // LAB_00548220 -- the solar draw. Every path that draws nothing returns LOD {0, 0xffff}.
    unsigned lod = 0xffff0000;
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);

    // A star is drawn only with option 0x24 on, and gives {4, 0xffff}.
    if (m_StarSphere != nullptr)
    {
        if (GetGameOption(GAME_OPT_SUN) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        m_StarSphere->DrawSimple(camera);
        *outLOD = 0xffff0004;
        return outLOD;
    }

    unsigned const typeBits = simple->m_TypeBits;
    bool submit = false;
    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        // Planet / star / moon -> drawn only with option 0x23 on.
        if (GetGameOption(GAME_OPT_PLANETS) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        submit = true;
    }
    else if ((typeBits & OBJ_BLACKHOLE) != 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    else if (((typeBits >> 9) & 1) == 0)
    {
        // Not a waypoint solar (bit 9) -> the ordinary draw.
        submit = true;
    }

    if (submit)
    {
        // EquippedObj's draw FUN_00533780 into a temporary.
        unsigned temp = 0;
        unsigned* const result =
            CClientEquippedObj::SubmitDraw(&temp, camera, cachedLOD, xform, extra);
        *outLOD = *result;
        return outLOD;
    }

    // The waypoint marker -- only while the software cursor is drawn and the HUD_Waypoint
    // exists and is active; its fade is fetched before the active test.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    CHUD_Waypoint* const waypoint = GetHUDWaypoint();
    if (waypoint == nullptr)
    {
        *outLOD = lod;
        return outLOD;
    }
    bool const active = GetHUDWaypoint()->IsActive();
    float const fade = GetHUDWaypoint()->GetScale();
    if (!active)
    {
        *outLOD = lod;
        return outLOD;
    }

    // Size: distance beyond 2500 (DAT_005db7d8) * 0.0005 (DAT_005e04d8), capped at 99
    // (DAT_005e04d4).
    unsigned long color = g_NNPaletteViolet;
    float size = 1.0f;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& pos = GetPosition();
        double const dx = (double)pos.x - playerPos.x;
        double const dy = (double)pos.y - playerPos.y;
        double const dz = (double)pos.z - playerPos.z;
        double const distance = std::sqrt((dy * dy + dx * dx) + dz * dz);
        if (distance > 2500.0)
        {
            double const scaled = distance * (double)0.0005f;
            size = (float)scaled;
            if (scaled > 99.0)
                size = 99.0f;
        }
    }

    // FUN_00433f40's answer is the new LOD {answer, 0xffff}.
    unsigned char colorBytes[4];
    std::memcpy(colorBytes, &color, sizeof(colorBytes));
    colorBytes[3] = (unsigned char)(
        (long)((double)colorBytes[3] * fade));
    long const inst = GetIndex();
    int const answer = SubmitWin3DMaterialEngineInstance(
        camera, (intptr_t)inst, 1, colorBytes, 0, size, 0,
        0);
    lod = 0xffff0000 | (unsigned short)answer;

    // Bit 9 is re-read.
    if ((unsigned short)answer < 3 ||
        ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits >> 9) & 1) == 0)
    {
        *outLOD = lod;
        return outLOD;
    }

    // The outline pass (FUN_00434630); 255.0f is DAT_005c75d8.
    unsigned char outline[4];
    outline[0] = 0xff;
    outline[1] = 0x80;
    outline[2] = 0xff;
    outline[3] = (unsigned char)(long)((double)fade * 255.0f);
    long const outlineInst = GetIndex();
    SubmitWin3DTintedEngineInstanceWrapped(
        camera, (intptr_t)outlineInst, 1, outline, 0, size,
        0);
    *outLOD = lod;
    return outLOD;
}

void CClientSolarGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                  void const* d)
{
    // LAB_00548520: a solar of type bits 0..3 ignores the hit (no null test on the narrowed
    // object).
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnSurfaceCollisionHit(contact, b, other, d);
}

void CClientSolarGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_00548570: the same test.
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnMunitionHit(a, b, munition);
}

void CClientSolarGameobj::Explode(Vector const* pos)
{
    // LAB_005485b0
    CClientEquippedObj::Explode(pos);
}

void CClientSolarGameobj::ReadINI(INIReader& reader)
{
    // FUN_005485c0. The EquippedObj body FUN_00533e10 is called directly (not the solar's own
    // slot 92).
    CClientEquippedObj::PostCreateInit();

    while (reader.ReadValue())
    {
        if (reader.IsValue("ring"))
        {
            // A new TexturePanels (FUN_0050bfa0); nothing keeps the pointer but the panels'
            // global list.
            FixedString<0x20> zone;
            zone = reader.GetValueString(0);
            FixedString<0x104> file;
            file = reader.GetValueString(1);
            TexturePanelsCreate()->Load(file.data, zone.data);
        }
        else if (reader.IsValue("burn_color"))
        {
            // Retail tests "burn_color" a second time (always true) and reads value 1, value 0,
            // value 2.
            float const green = reader.GetValueFloat(1);
            float const red = reader.GetValueFloat(0);
            float const blue = reader.GetValueFloat(2);
            float const INV255 = 1.0f / 255.0f; // DAT_005c7f68
            m_BurnColor.r = red * INV255;
            m_BurnColor.g = green * INV255;
            m_BurnColor.b = blue * INV255;
        }
        else if (reader.IsValue("dock_script"))
        {
            m_DockScript = reader.GetValueString();
        }
        else if (reader.IsValue("voice"))
        {
            // No null test on the narrowed object.
            char const* const voice = reader.GetValueString();
            CSolar* const solar = ObjectCast<CSolar>(m_Object, CObject::CLASS_SOLAR);
            solar->m_VoiceID = CreateID(voice);
        }
        else if (reader.IsValue("jump_effect"))
        {
            m_JumpEffectID.m_ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("star"))
        {
            // FUN_0050c630 (a listed star).
            m_StarSphere = StarSphereCreateListed(this);
            char path[0x104];
            GetFileSysPath(path, "solar\\stararch.ini", DALib::g_Data);
            m_StarSphere->Load(path, reader.GetValueString());
        }
    }

    // The nebula into +0x38, its fog factor into +0x3c (FUN_005553b0).
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

CClientGameobj* ClientGameobjCreateSolar()
{
    return new CClientSolarGameobj();
}
