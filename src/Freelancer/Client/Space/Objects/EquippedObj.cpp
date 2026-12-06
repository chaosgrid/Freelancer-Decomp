// The game object of equipped things (CClientEquippedObj: fuse and equipment effect lists,
// damage, explosion and tractor handling). The solar game object derived from it is in
// ClientSolarGameobj.cpp.
//
// The class is declared in Objects/EquippedObj.h; the base class is in GameObj.cpp.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#include "EquippedObj.h"  // CClientEquippedObj, EquipFXList, EquippedFuseList, EquipSubTarget

// Before anything that could instantiate std::vector<unsigned short>: Common.dll exports that
// instantiation (extern template in Fuse.h); FireWeapons' shot-id vector must import it, not
// define its members here (LNK2005 against Common.lib otherwise).
#include "Common/Fuse.h"

#include "Common/EShield.h"  // CEShield
#include "Common/Loot.h"  // CLoot
#include "Server/IServer.h"  // IServer (GetLocalServerInterface()->), SPUseItem, TractorObjectsInfo
#include "Space/Effects/CliLauncher.h"  // CCliLauncherFX (FireWeapons) and CEGun through it
#include "Interface/EventHandler.h"  // USER_USE_ITEM, USER_ACTIVATE_ITEM (HandleEquipMsg)
#include "Debris.h"  // CClientDebrisGameobj, DebrisArch, FindDebrisArch, GetDefaultDebrisArch, CreateDebrisGameobjForObject
#include "Space/Effects/ClientEquipFX.h"  // CClientEquip, EquipFXListNode, CliShieldEquipFXCollisionHit / MunitionHit, RemoveAppearanceInstanceValue
#include "Space/Effects/Action_Explode.h"  // CAction_Explode
#include "Space/Effects/ClientFuse.h"  // CClientFuse, ClientFuseDB, FuseBurnNode
#include "ClientObjDB.h"  // ClientObjDB_FindObject
#include "Common/FLIDMaker.h"  // IDString
#include "Common/CmnMisc.h"  // SinglePlayer, SUBOBJ_ID_NONE / _POWER / _ROOT
#include "EngBase/EngBase.h"  // AsOpaqueDword
#include "Space/PlayerSpawn.h"  // GetPlayerConnectionID, IsPlayerShipID
#include "Network/ServerConnect.h"  // GetLocalServerInterface
#include "Space/Cameras/SpaceCamera.h"  // CSpaceCamera
#include "Space/SceneObjDraw.h"  // SetAppearanceInstanceValue, GetAppearanceOverrideMaterial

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
    // .rdata:005de4c4 -- FUN_00533d10's FDUMP file argument.
    char const g_EquippedObjSourceFile[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp";
} // namespace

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
    Archetype::CEqObjArchetype const* const eqArch = static_cast<Archetype::CEqObjArchetype const*>(eqObj->GetArchetype());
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
    ArchGroup* group = eqObj->GetMutableArchGroups().Traverse(groupCursor);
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
        group = eqObj->GetMutableArchGroups().Traverse(groupCursor);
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
    m_EffectList.DetachPart(partObject->GetIndex(), debris);

    // A named explosion starts on the Debris gameobj at this Gameobj's position; an unknown
    // one warns.
    if (explosion == nullptr || explosion->IsEmpty())
        return;
    Archetype::Explosion* const expl = Archetype::GetExplosion(*explosion);
    if (expl != nullptr)
    {
        debris->AddAction(CAction_Explode::Create(expl, debris, &GetPosition()));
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
    if (eqObj->GetCloakPercentage() >= 1.0f)
    {
        *outLOD = 0xffff0001;
        return outLOD;
    }
    return CClientGameobj::PickLOD(outLOD, camera, cachedLOD);
}

// Helpers local to this file.
namespace
{
    // The CEqObj fetch inlined twice in FUN_00533780.
    CEqObj* EquippedObjEqObj(CClientEquippedObj* self)
    {
        CObject* const obj = self->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }
} // namespace

// FUN_00533780 -- CClientEquippedObj::SubmitDraw (vtable +0x188).
unsigned* CClientEquippedObj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // FUN_00533780. Retail also tests `this` for null; a virtual call cannot arrive with a null
    // `this`. The CEqObj's +0x140 is read with no test; not above 0 (NaN included) takes the
    // else branch.
    CEqObj* const eqObj = EquippedObjEqObj(this);
    float const fade = eqObj->GetCloakPercentage();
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
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetPower(entry.m_HitPts);
            }
            else if (SubObjectID::IsEquipID(entry.m_SubObjID))
            {
                // No equipment with that id -> the next entry.
                CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
                CEquip* const equip = eqObj->GetMutableEquipManager().FindByID(entry.m_SubObjID);
                if (equip == nullptr)
                    continue;
                if (damage.m_Cause == DamageCause::SHIELD_BATTERY)
                {
                    // Cause 0x13 (shield battery). Retail casts to CEShield with no type test
                    // (00533af1); the port skips an entry that names no shield.
                    CEShield* const shield = CEShield::Cast(equip);
                    if (shield == nullptr)
                        continue;
                    shield->ShieldBatteryBoost(entry.m_HitPts);
                }
                else if (equip->GetType() == EQUIP_TYPE_CARGO &&
                         static_cast<CECargo*>(equip)->GetCount() > 1 && entry.m_HitPts == 0.0f)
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
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetMutableEquipManager().CleanUp();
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
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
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
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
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
        CEquip* const equip = eqObj->GetMutableEquipManager().FindByID(subObj);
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
            if (gunTarget->GetID() == targetGoID && gunSub == entry.targetSubObj)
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
        CEquip* const equip = eqObj->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
        if (attached != nullptr && equip->GetType() != EQUIP_TYPE_SHIELD)
            attached->SetFate(DamageEntry::SubObjFate::SEPARATED);
        equip->Destroy();
    }

    // Every collision group not already destroyed (State 3) is killed.
    ArchGrpTraverser groups;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        ArchGroup* const group = eqObj->GetMutableArchGroups().Traverse(groups);
        if (group == nullptr)
            break;
        if (group->GetState() == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(DamageEntry::SubObjFate::DESTROYED);
    }

    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetMutableArchGroups().DestroyDeadGroups();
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
        GetLocalServerInterface()->SPScanCargo(selfID, scannedID, GetPlayerConnectionID());
    }
    return result;
}

CEqObj* CClientEquippedObj::ResolveEqObjFromHost(CClientEquippedObj* host)
{
    if (host == nullptr || host->m_Object == nullptr)
        return nullptr;
    CObject* obj = host->m_Object;
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    return static_cast<CEqObj*>(obj);
}

unsigned CClientEquippedObj::HostObjectID(CClientEquippedObj* host)
{
    // The host's IObjInspect get_id, nothing else.
    IObjInspect* inspect = host;
    return inspect->GetID();
}

unsigned CClientEquippedObj::TargetObjectID(IObjRW* target)
{
    if (target == nullptr)
        return 0;
    return target->GetID();
}

void CClientEquippedObj::InvokeServerSetTarget(SetTargetInfo const& info)
{
    // DAT_0067ecd0 vt+0x10 -- IServer::SetTarget(DAT_00673344, &info), no tests.
    GetLocalServerInterface()->SetTarget(GetPlayerConnectionID(), info);
}

// Variables local to this file.
namespace
{
    // DAT_00675540 -- FireWeapons' 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_FireLeadMath = nullptr;
} // namespace

unsigned char CClientEquippedObj::HandleEquipMsg(SpaceCommand const* command)
{
    // FUN_00534460. Neither `this` nor the command is tested at entry.
    if (command->id == USER_USE_ITEM)
    {
        // The whole +0x10 dword is tested; the id pushed is its low word.
        unsigned short hp = command->equipID;
        unsigned short const* ids = nullptr;
        unsigned count = 0;
        if (command->equipID != 0 || command->equipIDHigh != 0)
        {
            ids = &hp;
            count = 1;
        }
        Vector target = command->targetPos;
        int const playerID = (int)GetPlayerConnectionID();
        FireWeapons(ids, count, &target, playerID);
        return 1;
    }

    if (command->id != USER_ACTIVATE_ITEM)
        return 0;

    // ActivateEquip arm, cases 0..4 (all return 0). FindByID is called with no test of the
    // class & 0x103 narrowing's result.
    CEqObj* ship = ResolveEqObjFromHost(this);

    CEquip* equip = ship->GetMutableEquipManager().FindByID(command->equipID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    int const playerID = (int)GetPlayerConnectionID();
    unsigned short hpID = equip->GetID();
    int const sub = command->activateSubOp;

    switch (sub)
    {
    case ACTIVATE_SUB_OP_DEACTIVATE:
        ToggleItem(&hpID, false, playerID);
        return 0;
    case ACTIVATE_SUB_OP_ACTIVATE:
        ToggleItem(&hpID, true, playerID);
        return 0;
    case ACTIVATE_SUB_OP_TOGGLE:
    {
        bool const active = equip->IsActive();
        ToggleItem(&hpID, !active, playerID);
        return 0;
    }
    case ACTIVATE_SUB_OP_EXCLUSIVE:
    {
        // Mute group: activate this, deactivate others of same Type mask.
        EquipTraverser trav((int)equip->GetType());
        CEquip* walk = ship->GetMutableEquipManager().Traverse(trav);
        while (walk != nullptr)
        {
            unsigned short walkID = walk->GetID();
            if (walk == equip)
            {
                if (!walk->IsActive())
                    ToggleItem(&walkID, true, playerID);
            }
            else if (walk->IsActive())
            {
                ToggleItem(&walkID, false, playerID);
            }
            walk = ship->GetMutableEquipManager().Traverse(trav);
        }
        return 0;
    }
    case ACTIVATE_SUB_OP_SYNC_TYPE:
    {
        // Sync all of Type to this equip's IsActive state.
        bool const want = equip->IsActive();
        EquipTraverser trav((int)equip->GetType());
        CEquip* walk = ship->GetMutableEquipManager().Traverse(trav);
        while (walk != nullptr)
        {
            bool const cur = walk->IsActive();
            if (cur != want)
            {
                unsigned short walkID = walk->GetID();
                ToggleItem(&walkID, want, playerID);
            }
            walk = ship->GetMutableEquipManager().Traverse(trav);
        }
        return 0;
    }
    default:
        return 0;
    }
}

int CClientEquippedObj::FireWeapons(unsigned short const* equipIDs, unsigned count,
                                    Vector const* targetPos, int sourceClient)
{
    // FUN_00534870 (on the IObjAffect sub-object). Every launcher that fired is remembered (at most ten, retail's
    // stack array at +0x84); afterwards the ones sharing a one-shot sound play it once together.
    EquipFXListNode* const head = static_cast<EquipFXListNode*>(m_EquipFX.head);
    // Retail's inlined CEqObj cast of the host object (class & 0x103); a null result would
    // fault at +0xe4 in CEquipManager::FindByID, and an equipped object's object always is one.
    CEqObj* const ship = static_cast<CEqObj*>(m_Object);

    CCliLauncherFX* fired[10];
    unsigned firedCount = 0;

    if (sourceClient == -1 || sourceClient == (int)GetPlayerConnectionID())
    {
        // The shot record (id 0, target FLT_MAX x3, empty vector), the host id, the target when
        // one is given; the ids that fire go straight into the record's own vector.
        FireWeaponInfo info;
        info.objectID = GetID();
        if (targetPos != nullptr)
            info.targetPos = *targetPos;

        if (count != 0)
        {
            // Each requested id -> its CEquip -> the equip-FX wrapper holding it (+0xb8 list); a
            // launcher with a target and no force_gun_ori takes slot 3 and, when it fires, adds
            // the id to the record; otherwise slot 4. No IsActive test on this path.
            for (unsigned i = 0; i < count; ++i)
            {
                CEquip* const equip = ship->GetMutableEquipManager().FindByID(equipIDs[i]);
                EquipFXListNode* node = head->next;
                while (node != head && node->wrapper->GetEquip() != equip)
                    node = node->next;
                if (node == head)
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
                if (launcher == nullptr || launcher->GetEquip() == nullptr)
                    continue;
                CELauncher* const launch = CELauncher::Cast(launcher->GetEquip());
                // Retail reads the cast's result untested (005349b7, 005349cb) and calls slot 3 /
                // 4 on any wrapper; a FIREWEAPON from the server takes this branch while the
                // connection id is 0. The port fires launchers only.
                if (launch == nullptr)
                    continue;
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !launch->ProjectileArch()->m_ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.hardpoints.insert(info.hardpoints.end(), 1u, equipIDs[i]);
                }
                else
                {
                    firedFlag = launcher->FireBarrelAim();
                }
                if (firedFlag != 0 && firedCount < 10)
                {
                    fired[firedCount] = launcher;
                    firedCount = firedCount + 1;
                }
            }
        }
        else
        {
            // No ids: every wrapper whose equipment is an active launcher, the same slot 3 /
            // slot 4 choice, the launcher's own id recorded.
            for (EquipFXListNode* node = head->next; node != head; node = node->next)
            {
                CELauncher* const launch = CELauncher::Cast(node->wrapper->GetEquip());
                if (launch == nullptr || !launch->IsActive())
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !launch->ProjectileArch()->m_ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.hardpoints.insert(info.hardpoints.end(), 1u, launch->GetID());
                }
                else
                {
                    firedFlag = launcher->FireBarrelAim();
                }
                if (firedFlag != 0 && firedCount < 10)
                {
                    fired[firedCount] = launcher;
                    firedCount = firedCount + 1;
                }
            }
        }

        // A non-empty record goes to the server.
        if (!info.hardpoints.empty())
        {
            GetLocalServerInterface()
                ->FireWeapon(GetPlayerConnectionID(), info);
        }
    }
    else
    {
        // Another player's shot. The target is copied without a test; each id's wrapper takes
        // slot 5.
        Vector aim = *targetPos;
        bool leadAimed = false;
        for (unsigned i = 0; i < count; ++i)
        {
            CEquip* const equip = ship->GetMutableEquipManager().FindByID(equipIDs[i]);
            EquipFXListNode* node = head->next;
            while (node != head && node->wrapper->GetEquip() != equip)
                node = node->next;
            if (node == head)
                continue;
            CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->wrapper);
            if (launcher == nullptr || launcher->GetEquip() == nullptr)
                continue;
            // Retail calls slot 5 (FireDirect) on the wrapper of whatever equipment the id names
            // (00534c9c..00534cd1); the port fires launchers only.
            if (CELauncher::Cast(launcher->GetEquip()) == nullptr)
                continue;
            if (SinglePlayer())
            {
                // The lead-aimed point once there is one, else the target as sent.
                launcher->FireDirect(leadAimed ? &aim : targetPos);
            }
            else
            {
                // FUN_005357f0: re-aim at the target the host's sub-target map holds.
                static_cast<CClientEquippedObj*>(launcher->GetHost())
                    ->ApplySubTarget(launcher->GetEquip()->GetID());
                if (leadAimed)
                {
                    launcher->FireDirect(&aim);
                }
                else
                {
                    // An unguided gun turns the sent point into world space through its
                    // target's transform (math engine DAT_00675540); every later launcher
                    // reuses it.
                    CEGun* const gun = CEGun::Cast(launcher->GetEquip());
                    if (gun != nullptr && gun->MunitionArch()->m_Seeker == 0)
                    {
                        CSimple* target = nullptr;
                        unsigned short targetSubObj = 0;
                        gun->GetTarget(target, targetSubObj);
                        if (target != nullptr)
                        {
                            Transform targetXform;
                            targetXform = target->GetTransform();
                            if (g_FireLeadMath == nullptr)
                                g_FireLeadMath = Acquire3DMathEngine();
                            Vector world;
                            g_FireLeadMath->TransformXform(
                                world, targetXform, *targetPos);
                            aim = world;
                        }
                        leadAimed = true;
                        launcher->FireDirect(&aim);
                    }
                    else
                    {
                        launcher->FireDirect(targetPos);
                    }
                }
            }
            if (firedCount < 10)
            {
                fired[firedCount] = launcher;
                firedCount = firedCount + 1;
            }
        }
    }

    // Every remembered launcher, in order, gathers the later ones that share its one-shot
    // sound: projectiles-per-fire and barrel-0 positions add up and they drop out; the summed
    // position times 1.0 (DAT_005c75dc) / the summed count is where the sound plays once.
    for (unsigned i = 0; i < firedCount; ++i)
    {
        CCliLauncherFX* const launcher = fired[i];
        if (launcher == nullptr)
            continue;
        CELauncher* const launch = launcher->LaunchEquip();
        int shotCount = (int)launch->GetProjectilesPerFire();
        Vector pos = launch->GetBarrelPosWS(0);
        IDString const soundID = launcher->OneShotSoundID();
        for (unsigned j = i + 1; j < firedCount; ++j)
        {
            CCliLauncherFX* const other = fired[j];
            if (other == nullptr || other->OneShotSoundID().m_ID != soundID.m_ID)
                continue;
            CELauncher* const otherLaunch = other->LaunchEquip();
            shotCount = shotCount + (int)otherLaunch->GetProjectilesPerFire();
            Vector const otherPos = otherLaunch->GetBarrelPosWS(0);
            fired[j] = nullptr;
            pos.x = pos.x + otherPos.x;
            pos.y = pos.y + otherPos.y;
            pos.z = pos.z + otherPos.z;
        }
        double const scale = 1.0 / (double)shotCount;
        pos.x = (float)(pos.x * scale);
        pos.y = (float)(pos.y * scale);
        pos.z = (float)(pos.z * scale);
        launcher->PlayFireSound(&pos, shotCount);
    }
    return 0;
}

// Helpers local to this file.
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
} // namespace

int CClientEquippedObj::TractorAll(unsigned short const* equipID,
                                std::vector<IObjRW*> const& targets, int sourceClient)
{
    // LAB_00535010 (on the IObjAffect sub-object).
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetMutableEquipManager().FindByID(*equipID);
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
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

int CClientEquippedObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    // FUN_00534e60 (on the IObjAffect sub-object). The
    // single-target form of slot 15.
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    if (target == nullptr)
        return -4;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetMutableEquipManager().FindByID(*equipID);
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
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

int CClientEquippedObj::SetGunTarget(unsigned short const* equipID, IObjRW* target,
                                     unsigned short subTarget, int sourceClient)
{
    // FUN_005351d0 (on the IObjAffect sub-object). Neither `this` nor the hardpoint pointer is
    // tested; FindByID runs on the class & 0x103 narrowing's result untested.
    int const localID = (int)GetPlayerConnectionID(); // FUN_0054bb00
    unsigned char local = 0;
    if (sourceClient == -1 || sourceClient == localID)
        local = 1;

    if (SinglePlayer() && local == 0)
        return 0;

    CObject* const obj0 = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj0, CObject::CLASS_EQ_OBJ);

    CEquip* equip = eqObj->GetMutableEquipManager().FindByID(*equipID);
    if (equip == nullptr || equip->IsDestroyed())
        return (int)0xfffffffe;

    CEGun* gun = CEGun::Cast(equip);
    if (gun == nullptr)
        return (int)0xfffffffd;

    CSimple* targetSimple = nullptr;
    if (target != nullptr)
    {
        CObject const* obj = target->Cobject();
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            targetSimple = const_cast<CSimple*>(static_cast<CSimple const*>(obj));
    }

    bool const changed = gun->SetTarget(targetSimple, subTarget);
    if (!changed || local == 0)
        return 0;

    SetTargetInfo info;
    std::memset(&info, 0, sizeof(info));
    info.objectID = HostObjectID(this);
    info.subObjID = *equipID;
    info.targetObjectID = TargetObjectID(target);
    info.targetSubObjID = subTarget;
    InvokeServerSetTarget(info);
    return 0;
}

int CClientEquippedObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    // LAB_00535330 (on the IObjAffect sub-object). Every path returns 0.
    unsigned char local = 1;
    if (sourceClient != -1)
        local = ((unsigned)sourceClient == GetPlayerConnectionID()) ? 1 : 0;
    // In single player only local requests go on.
    if (SinglePlayer() && local == 0)
        return 0;

    // The object narrowed by 0x103, null when the narrow fails -- read through below with no
    // test, as retail does.
    CObject* const obj = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);

    CEquip* const equip = eqObj->GetMutableEquipManager().FindByID(*equipID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    // Switching an engine off is refused while the ship strafes or has a thruster on (the
    // object narrowed by 0x503, no null test).
    if (!activate && equip->GetType() == (unsigned)EQUIP_TYPE_ENGINE)
    {
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        if (ship->GetStrafeDir() != 0)
            return 0;
        if (ship->AnyThrustersOn())
            return 0;
    }

    // A byte compare.
    bool const active = equip->IsActive();
    if (active == activate)
        return 0;
    equip->Activate(activate);

    // A local request goes to the server (no null test). Retail never writes +7; the port
    // zeroes it.
    if (local == 0)
        return 0;

    ActivateEquipInfo info;
    info.objectID = GetID();
    info.equipID = *equipID;
    info.activate = activate;
    info.Pad_0x07 = 0;
    GetLocalServerInterface()->ActivateEquip(GetPlayerConnectionID(),
                                             info);
    return 0;
}

int CClientEquippedObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    // LAB_00535470 (on the IObjAffect sub-object): use a repair kit / shield battery from the
    // cargo hold. There is no single-player test here.
    if (!IsLocalRequest(sourceClient))
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CECargo* const cargo = CECargo::Cast(eqObj->GetMutableEquipManager().FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp", 0x540,
              "EqObj::use_item() couldn't find target item on Client request.");
        return -2;
    }

    const unsigned useCount = (cargo->GetCount() < count) ? cargo->GetCount() : count;

    const Archetype::AClassType classType = cargo->EquipArch()->GetClassType();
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
            CEquip* const shield = owner->GetMutableEquipManager().Traverse(walk);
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
    GetLocalServerInterface()->SPRequestUseItem(info, GetPlayerConnectionID());
    return 0;
}

// ===========================================================================
// Solar
// ===========================================================================

// CClientSolarGameobj::notify (FUN_005478f0) is defined after the ship's, next to the
// createeffect helpers both use.
