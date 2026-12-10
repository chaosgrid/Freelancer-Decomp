// The game object of equipped things (CClientEquippedObj: fuse and equipment effect lists,
// damage, explosion and tractor handling). The solar game object derived from it is in
// ClientSolarGameobj.cpp.
//
// The class is declared in Objects/EquippedObj.h; the base class is in GameObj.cpp.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#include "EquippedObj.h"

// Before anything that could instantiate std::vector<unsigned short>: Common.dll exports that
// instantiation (extern template in Fuse.h); FireWeapons' shot-id vector must import it, not
// define its members here (LNK2005 against Common.lib otherwise).
#include "Common/Fuse.h"

#include "Common/EShield.h"
#include "Common/Loot.h"
#include "Server/IServer.h"
#include "Space/Effects/CliLauncher.h"
#include "Interface/EventHandler.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"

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
    // SpawnPartDebris's FDUMP file argument.
    char const g_EquippedObjSourceFile[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp";
} // namespace

// ===========================================================================
// CClientEquippedObj
// ===========================================================================

EquippedFuseList::EquippedFuseList(unsigned char inAllocatorByte)
{
    // Only the head's links are written; its fuse payload stays raw memory.
    AllocatorByte = inAllocatorByte;
    FuseBurnNode* const newHead = static_cast<FuseBurnNode*>(::operator new(sizeof(FuseBurnNode)));
    newHead->Next = newHead;
    newHead->Prev = newHead;
    Head = newHead;
    Count = 0;
}

// Retail: 0x005359c0
EquippedFuseList::~EquippedFuseList()
{
    // `delete node` runs the fuse's destructor and frees the node.
    FuseBurnNode* const listHead = Head;
    FuseBurnNode* node = listHead->Next;
    while (node != listHead)
    {
        FuseBurnNode* const next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        delete node;
        Count = Count - 1;
        node = next;
    }
    ::operator delete(Head);
    Head = nullptr;
    Count = 0;
}

EquipFXList::EquipFXList(unsigned char inAllocatorByte)
{
    AllocatorByte = inAllocatorByte;
    EquipFXListNode* const newHead = static_cast<EquipFXListNode*>(::operator new(sizeof(EquipFXListNode)));
    newHead->Next = newHead;
    newHead->Prev = newHead;
    Head = newHead;
    Count = 0;
}

// Retail: 0x004a2d30
EquipFXList::~EquipFXList()
{
    // The wrappers are not touched.
    EquipFXListNode* const listHead = Head;
    EquipFXListNode* node = listHead->Next;
    while (node != listHead)
    {
        EquipFXListNode* const next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        Count = Count - 1;
        node = next;
    }
    ::operator delete(Head);
    Head = nullptr;
    Count = 0;
}

// Retail: 0x00532bc0
CClientEquippedObj::CClientEquippedObj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
    , EquipFX((unsigned char)(int)kind)
    , Fuses((unsigned char)(int)kind)
{
    // The original stores the flag before the two lists are built; nobody reads the byte while
    // they are built.
    m_EquipFlags = (unsigned char)(m_EquipFlags & 0xfe);

    // m_SubTargets is built by its own constructor.
    m_CloakOverrideActive = 0;
}

// Retail: 0x00532d40
CClientEquippedObj::~CClientEquippedObj()
{
    // The equip-FX wrappers are deleted first (ClearEquipFX, ClientEquipFX.cpp).
    ClearEquipFX();

    // A gameobj whose create found or made no object (a create the server sent for an object
    // that is gone, or with an archetype the client does not have) has no fuses to unload.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
    {
        m_SubTargets.clear();
        return;
    }
    // Every fuse of the archetype's fuse list (a vector pointer, null for an empty list) found
    // in the fuse DB is unloaded.
    Archetype::CEqObjArchetype const* const eqArch = static_cast<Archetype::CEqObjArchetype const*>(eqObj->GetArchetype());
    if (eqArch->Fuses != nullptr)
    {
        std::vector<Archetype::GroupFuse> const& archFuses = *eqArch->Fuses;
        size_t fuseIndex = 0;
        for (fuseIndex = 0; fuseIndex < archFuses.size(); ++fuseIndex)
        {
            CClientFuse* const proto = ClientFuseDB::Find(archFuses[fuseIndex].Fuse.ID);
            if (proto != nullptr)
                proto->UnLoad();
        }
    }
    // The same for every archgroup's fuse ignitions.
    ArchGrpTraverser groupCursor;
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupCursor);
    while (group != nullptr)
    {
        Archetype::FuseIgnitionList const& ignitions = group->FuseIgnitions();
        if (ignitions.Items != nullptr)
        {
            std::vector<Archetype::GroupFuse> const& groupFuses = *ignitions.Items;
            size_t groupFuseIndex = 0;
            for (groupFuseIndex = 0; groupFuseIndex < groupFuses.size(); ++groupFuseIndex)
            {
                CClientFuse* const proto = ClientFuseDB::Find(groupFuses[groupFuseIndex].Fuse.ID);
                if (proto != nullptr)
                    proto->UnLoad();
            }
        }
        group = eqObj->GetArchGroups().Traverse(groupCursor);
    }

    // Emptied here, in the original's order; m_SubTargets' own destructor frees the rest after
    // the body.
    m_SubTargets.clear();

    // ~EquippedFuseList and ~EquipFXList then run as members after m_SubTargets' destructor,
    // in that order, then CClientGameobj's destructor.
}

// Retail: 0x00534730
void CClientEquippedObj::Notify(Event code, void* param)
{
    switch ((int)code)
    {
    case INotify::EQUIP_SEPARATED:
    {
        // An attached part came off. Its debris object is taken over before the IsExploding
        // test; AttachedEquipArch is fetched for SeparationExplosion first.
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(param);
        CObject* const partObject = attached->RetrieveDebrisObject();
        if (IsExploding())
        {
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->DebrisType, nullptr);
        }
        else
        {
            IDString const* const explosion = &attached->AttachedEquipArch()->SeparationExplosion;
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->DebrisType, explosion);
        }
        break;
    }
    case INotify::EQUIP_DETACHED_IN_PLACE:
        // The part's effects stop (no new owner).
        m_EffectList.DetachPart(
                                static_cast<CAttachedEquip*>(param)->GetRootIndex(), nullptr);
        break;
    case INotify::ARCH_GROUP_SEPARATED:
    {
        // An ArchGroup was destroyed; as EQUIP_SEPARATED (ExplosionTypeName is fetched first).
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

// Retail: 0x00533d10
void CClientEquippedObj::SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                                         IDString const* explosion)
{
    // A missing [Debris] record warns and takes the default.
    DebrisArch* debrisArch = FindDebrisArch(debrisType);
    if (debrisArch == nullptr)
    {
        char const* const archName = partObject->GetArchetype()->Nickname.GetString();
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

// Retail: 0x00533e10
void CClientEquippedObj::PostCreateInit()
{
    // The body is CClientGameobj::RebuildEquipFX (ClientEquipFX.cpp).
    RebuildEquipFX();
}

// Retail: 0x00534010
void CClientEquippedObj::Update(float dt)
{
    // Also called directly by the ship and solar updates.
    CClientGameobj::Update(dt);

    // The equip-FX list (EquipFXListNode, ClientEquipFX.h), the head re-read at every loop
    // test. A wrapper whose Update answers false is deleted and its node freed; the walk goes
    // on from the old next.
    EquipFXListNode* node = EquipFX.Head->Next;
    while (node != EquipFX.Head)
    {
        if (node->Wrapper->Update(dt))
        {
            node = node->Next;
            continue;
        }
        delete node->Wrapper;
        EquipFXListNode* const next = node->Next;
        node->Prev->Next = next;
        next->Prev = node->Prev;
        ::operator delete(node);
        EquipFX.Count = EquipFX.Count - 1;
        node = next;
    }

    FuseBurnNode* const fuseListHead = Fuses.Head;
    for (FuseBurnNode* node = fuseListHead->Next; node != fuseListHead; node = node->Next)
        node->Live.Burn(dt);
}

// Retail: 0x00533710
unsigned* CClientEquippedObj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    // The narrowed CEqObj is read with no null test. A fully cloaked object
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
    // The CEqObj fetch SubmitDraw does twice.
    CEqObj* EquippedObjEqObj(CClientEquippedObj* self)
    {
        CObject* const obj = self->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }
} // namespace

// Retail: 0x00533780
unsigned* CClientEquippedObj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    // The CEqObj's cloak percentage is read with no test; not above 0 (NaN included) takes the
    // else branch.
    CEqObj* const eqObj = EquippedObjEqObj(this);
    float const fade = eqObj->GetCloakPercentage();
    if (fade > 0.0f)
    {
        // The opacity goes to the appearance as the float's bits.
        float const opacity = (float)(1.0 - (double)fade);
        m_CloakOverrideActive = 1;
        long const inst = GetIndex();
        SetAppearanceInstanceValue((intptr_t)inst, AsOpaqueDword(opacity));

        // A non-nomad archetype -> GetAppearanceOverrideMaterial(3, &extra), the result ignored.
        CEqObj* const again = EquippedObjEqObj(this);
        if (again != nullptr)
        {
            Archetype::CEqObjArchetype* const arch = again->Eqobjarch();
            if (arch != nullptr && !arch->Nomad)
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

    // The base SubmitDraw called directly, extra as possibly rewritten above.
    CClientGameobj::SubmitDraw(outLOD, camera, cachedLOD, xform, extra);
    return outLOD;
}

// Retail: 0x0051b480
void CClientEquippedObj::PreSubmitDraw()
{
    // Empty, as CClientGameobj::PreSubmitDraw.
}

// Retail: 0x005339e0
void CClientEquippedObj::ApplyDamageList(DamageList const& damage)
{
    // Multiplayer only. Each arm narrows the object by 0x103 again and uses it
    // with no null test.
    if (!SinglePlayer())
    {
        for (std::list<DamageEntry>::const_iterator it = damage.Entries.begin();
             it != damage.Entries.end(); ++it)
        {
            DamageEntry const& entry = *it;
            if (entry.SubObjID == SUBOBJ_ID_ROOT)
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetHitPts(entry.HitPts);
            }
            else if (entry.SubObjID == SUBOBJ_ID_POWER)
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetPower(entry.HitPts);
            }
            else if (SubObjectID::IsEquipID(entry.SubObjID))
            {
                // No equipment with that id -> the next entry.
                CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
                CEquip* const equip = eqObj->GetEquipManager().FindByID(entry.SubObjID);
                if (equip == nullptr)
                    continue;
                if (damage.Cause == DamageCause::SHIELD_BATTERY)
                {
                    // The original casts to CEShield with no type test; here an entry that
                    // names no shield is skipped.
                    CEShield* const shield = CEShield::Cast(equip);
                    if (shield == nullptr)
                        continue;
                    shield->ShieldBatteryBoost(entry.HitPts);
                }
                else if (equip->GetType() == EQUIP_TYPE_CARGO &&
                         static_cast<CECargo*>(equip)->GetCount() > 1 && entry.HitPts == 0.0f)
                {
                    // Stacked cargo whose entry is exactly 0 loses one unit.
                    static_cast<CECargo*>(equip)->RemoveFromStack(1);
                }
                else
                {
                    equip->SetHitPoints(entry.HitPts);
                }
            }
            else
            {
                // A collision group.
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)
                    ->SetSubObjHitPts(entry.SubObjID, entry.HitPts);
            }
        }
    }

    // In single player too.
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->DestroySubObjs(damage, true);
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetEquipManager().CleanUp();
}

// Retail: 0x005340b0
void CClientEquippedObj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                 void const* d)
{
    // b is the hit sub-object id (its low word).
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(b);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        CClientEquip* const wrapper = FindEquipFX(subObj);
        // A shield wrapper (EQUIP_TYPE_SHIELD; the equipment is not null-tested).
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
        {
            // Fetched and dropped.
            (void)GetVelocity();
            (void)other->GetVelocity();
            (void)other->GetMass();
            CliShieldEquipFXCollisionHit(wrapper, contact, other, d);
            return;
        }
    }
    CClientGameobj::OnSurfaceCollisionHit(contact, b, other, d);
}

// Retail: 0x00534190
void CClientEquippedObj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // b is the hit sub-object id (its low word).
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(b);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        // As in OnSurfaceCollisionHit.
        CClientEquip* const wrapper = FindEquipFX(subObj);
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
        {
            CliShieldEquipFXMunitionHit(wrapper, a, munition);
            return;
        }
    }
    CClientGameobj::OnMunitionHit(a, b, munition);
}

// Retail: 0x005356c0
void CClientEquippedObj::SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj)
{
    EquipSubTarget& entry = m_SubTargets[subObj];
    entry.TargetID = targetID;
    entry.TargetSubObj = targetSubObj;
}

// Retail: 0x005357f0
void CClientEquippedObj::ApplySubTarget(unsigned short subObj)
{
    // Insert without replace.
    std::pair<std::map<unsigned short, EquipSubTarget>::iterator, bool> const inserted =
        m_SubTargets.insert(std::make_pair(subObj, EquipSubTarget()));
    EquipSubTarget const& entry = inserted.first->second;

    if (entry.TargetID == 0)
        return;
    CClientGameobj* const target = ClientObjDB_FindObject(entry.TargetID, 0);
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
            if (currentID == targetGoID && currentSub == entry.TargetSubObj)
                return;
        }
    }
    else
    {
        // The gun at subObj (no null test on the narrowed object); unchanged when it already
        // targets the game object's object on the same sub-object.
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->GetEquipManager().FindByID(subObj);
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
            if (gunTarget->GetID() == targetGoID && gunSub == entry.TargetSubObj)
                return;
        }
    }

    // Through the IObjAffect interface.
    static_cast<IObjAffect*>(this)->SetGunTarget(&subObj, static_cast<IObjRW*>(target),
                                            entry.TargetSubObj, 0);
}

// Retail: 0x00533be0
void CClientEquippedObj::Explode(Vector const* pos)
{
    // The explosion of an equipped object. Every attached piece that is not a shield
    // separates; every piece is then destroyed. No null test on the narrowed object.
    EquipTraverser walk;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
        if (attached != nullptr && equip->GetType() != EQUIP_TYPE_SHIELD)
            attached->SetFate(DamageEntry::SubObjFate::SEPARATED);
        equip->Destroy();
    }

    // Every collision group not already destroyed (STATE_DESTROYED) is killed.
    ArchGrpTraverser groups;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        ArchGroup* const group = eqObj->GetArchGroups().Traverse(groups);
        if (group == nullptr)
            break;
        if (group->GetState() == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(DamageEntry::SubObjFate::DESTROYED);
    }

    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetArchGroups().DestroyDeadGroups();
    CClientGameobj::Explode(pos);
}

// Retail: 0x005343d0
bool CClientEquippedObj::UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT)
{
    FuseBurnNode* const sentinel = Fuses.Head;
    bool found = false;
    for (FuseBurnNode* node = sentinel->Next; node != sentinel && !found; node = node->Next)
    {
        if (node->Live.Name().ID == fuseID->ID)
        {
            found = true;
            node->Live.UnBurn(subObjID, atT);
        }
    }
    return found;
}

// Retail: 0x00534420
bool CClientEquippedObj::IsDeathFuseBurning()
{
    FuseBurnNode* const sentinel = Fuses.Head;
    for (FuseBurnNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if (node->Live.IsDeathFuse() && !node->Live.IsSpent())
            return true;
    }
    return false;
}

// Retail: 0x00534860
bool CClientEquippedObj::IsDying() const
{
    // A virtual call to this object's own IsDeathFuseBurning.
    return const_cast<CClientEquippedObj*>(this)->IsDeathFuseBurning();
}

// Retail: 0x00535650
int CClientEquippedObj::ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const
{
    // The base result is returned unchanged.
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

unsigned CClientEquippedObj::HostObjectID(CClientEquippedObj* host)
{
    // The host's IObjInspect GetID, nothing else.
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
    // IServer::SetTarget(the player's connection, info). With the server connection shut down
    // there is no one to tell.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    server->SetTarget(GetPlayerConnectionID(), info);
}

// Variables local to this file.
namespace
{
    // FireWeapons' 3D math engine, acquired on first use.
    CI3DMathEngine* g_FireLeadMath = nullptr;
} // namespace

// Retail: 0x00534460
unsigned char CClientEquippedObj::HandleEquipMsg(SpaceCommand const* command)
{
    // Neither `this` nor the command is tested at entry.
    if (command->ID == USER_USE_ITEM)
    {
        // The whole dword of EquipID and EquipIDHigh is tested; the id passed is its low word.
        unsigned short hp = command->EquipID;
        unsigned short const* ids = nullptr;
        unsigned count = 0;
        if (command->EquipID != 0 || command->EquipIDHigh != 0)
        {
            ids = &hp;
            count = 1;
        }
        Vector target = command->TargetPos;
        int const playerID = (int)GetPlayerConnectionID();
        FireWeapons(ids, count, &target, playerID);
        return 1;
    }

    if (command->ID != USER_ACTIVATE_ITEM)
        return 0;

    // ActivateEquip arm, cases 0..4 (all return 0). FindByID is called with no test of the
    // class & 0x103 narrowing's result.
    CEqObj* ship = GetEqObject();

    CEquip* equip = ship->GetEquipManager().FindByID(command->EquipID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    int const playerID = (int)GetPlayerConnectionID();
    unsigned short hpID = equip->GetID();
    int const sub = command->ActivateSubOp;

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
        CEquip* walk = ship->GetEquipManager().Traverse(trav);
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
            walk = ship->GetEquipManager().Traverse(trav);
        }
        return 0;
    }
    case ACTIVATE_SUB_OP_SYNC_TYPE:
    {
        // Sync all of Type to this equip's IsActive state.
        bool const want = equip->IsActive();
        EquipTraverser trav((int)equip->GetType());
        CEquip* walk = ship->GetEquipManager().Traverse(trav);
        while (walk != nullptr)
        {
            bool const cur = walk->IsActive();
            if (cur != want)
            {
                unsigned short walkID = walk->GetID();
                ToggleItem(&walkID, want, playerID);
            }
            walk = ship->GetEquipManager().Traverse(trav);
        }
        return 0;
    }
    default:
        return 0;
    }
}

// Retail: 0x00534870
int CClientEquippedObj::FireWeapons(unsigned short const* equipIDs, unsigned count,
                                    Vector const* targetPos, int sourceClient)
{
    // Every launcher that fired is remembered (at most ten); afterwards the ones sharing a
    // one-shot sound play it once together.
    EquipFXListNode* const listHead = static_cast<EquipFXListNode*>(EquipFX.Head);
    // The original narrows the host object to a CEqObj (class & 0x103); a null result would
    // fault in EquipManager::FindByID, and an equipped object's object always is one.
    CEqObj* const ship = static_cast<CEqObj*>(m_Object);

    CCliLauncherFX* fired[10];
    unsigned firedCount = 0;

    if (sourceClient == -1 || sourceClient == (int)GetPlayerConnectionID())
    {
        // The shot record (id 0, target FLT_MAX x3, empty vector), the host id, the target when
        // one is given; the ids that fire go straight into the record's own vector.
        FireWeaponInfo info;
        info.ObjectID = GetID();
        if (targetPos != nullptr)
            info.TargetPos = *targetPos;

        if (count != 0)
        {
            // Each requested id -> its CEquip -> the equip-FX wrapper holding it (EquipFX); a
            // launcher with a target and no force_gun_ori takes TryFire and, when it fires, adds
            // the id to the record; otherwise FireBarrelAim. No IsActive test on this path.
            for (unsigned i = 0; i < count; ++i)
            {
                CEquip* const equip = ship->GetEquipManager().FindByID(equipIDs[i]);
                EquipFXListNode* node = listHead->Next;
                while (node != listHead && node->Wrapper->GetEquip() != equip)
                    node = node->Next;
                if (node == listHead)
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->Wrapper);
                if (launcher == nullptr || launcher->GetEquip() == nullptr)
                    continue;
                CELauncher* const launch = CELauncher::Cast(launcher->GetEquip());
                // The original reads the cast's result untested and calls TryFire /
                // FireBarrelAim on any wrapper; a FIREWEAPON from the server takes this branch
                // while the connection id is 0. Here only launchers fire.
                if (launch == nullptr)
                    continue;
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !launch->ProjectileArch()->ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.Hardpoints.insert(info.Hardpoints.end(), 1u, equipIDs[i]);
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
            // No ids: every wrapper whose equipment is an active launcher, the same TryFire /
            // FireBarrelAim choice, the launcher's own id recorded.
            for (EquipFXListNode* node = listHead->Next; node != listHead; node = node->Next)
            {
                CELauncher* const launch = CELauncher::Cast(node->Wrapper->GetEquip());
                if (launch == nullptr || !launch->IsActive())
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->Wrapper);
                unsigned char firedFlag = 0;
                if (targetPos != nullptr &&
                    !launch->ProjectileArch()->ForceGunOri)
                {
                    firedFlag = launcher->TryFire(targetPos);
                    if (firedFlag != 0)
                        info.Hardpoints.insert(info.Hardpoints.end(), 1u, launch->GetID());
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
        if (!info.Hardpoints.empty())
        {
            GetLocalServerInterface()
                ->FireWeapon(GetPlayerConnectionID(), info);
        }
    }
    else
    {
        // Another player's shot. The target is copied without a test; each id's wrapper fires
        // through FireDirect.
        Vector aim = *targetPos;
        bool leadAimed = false;
        for (unsigned i = 0; i < count; ++i)
        {
            CEquip* const equip = ship->GetEquipManager().FindByID(equipIDs[i]);
            EquipFXListNode* node = listHead->Next;
            while (node != listHead && node->Wrapper->GetEquip() != equip)
                node = node->Next;
            if (node == listHead)
                continue;
            CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(node->Wrapper);
            if (launcher == nullptr || launcher->GetEquip() == nullptr)
                continue;
            // The original calls FireDirect on the wrapper of whatever equipment the id names;
            // here only launchers fire.
            if (CELauncher::Cast(launcher->GetEquip()) == nullptr)
                continue;
            if (SinglePlayer())
            {
                // The lead-aimed point once there is one, else the target as sent.
                launcher->FireDirect(leadAimed ? &aim : targetPos);
            }
            else
            {
                // Re-aim at the target the host's sub-target map holds.
                static_cast<CClientEquippedObj*>(launcher->GetHost())
                    ->ApplySubTarget(launcher->GetEquip()->GetID());
                if (leadAimed)
                {
                    launcher->FireDirect(&aim);
                }
                else
                {
                    // An unguided gun turns the sent point into world space through its
                    // target's transform (math engine g_FireLeadMath); every later launcher
                    // reuses it.
                    CEGun* const gun = CEGun::Cast(launcher->GetEquip());
                    if (gun != nullptr && gun->MunitionArch()->Seeker == 0)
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
    // position times 1.0 / the summed count is where the sound plays once.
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
            if (other == nullptr || other->OneShotSoundID().ID != soundID.ID)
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

    // The IObjAffect functions' "local request" test: sourceClient -1, or the player's own
    // connection.
    bool IsLocalRequest(int sourceClient)
    {
        return sourceClient == -1 ||
               (unsigned)sourceClient == GetPlayerConnectionID();
    }
} // namespace

// Retail: 0x00535010
int CClientEquippedObj::TractorAll(unsigned short const* equipID,
                                std::vector<IObjRW*> const& targets, int sourceClient)
{
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr)
        return -2;

    // The targets are not null-tested; no destroyed test. The original calls
    // CETractor::AddTarget on whatever equipment the id names; here an id that names no tractor
    // counts as a missing one.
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

    // The server hears the id of every target, accepted or not.
    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    info.Pad_0x06 = 0;
    for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
        info.TargetIDs.push_back((*it)->GetID());
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

// Retail: 0x00534e60
int CClientEquippedObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    // The single-target form of TractorAll.
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return -5;

    if (target == nullptr)
        return -4;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr)
        return -2;

    // The equipment is used as found, with no tractor test, as in the original; any failure
    // code -> -5.
    if (static_cast<CETractor*>(equip)->AddTarget(TractorLootOf(target)) != TRACTOR_OK)
        return -5;

    if (!local)
        return 0;

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    info.Pad_0x06 = 0;
    info.TargetIDs.push_back(target->GetID());
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

// Retail: 0x005351d0
int CClientEquippedObj::SetGunTarget(unsigned short const* equipID, IObjRW* target,
                                     unsigned short subTarget, int sourceClient)
{
    // Neither `this` nor the hardpoint pointer is
    // tested; FindByID runs on the class & 0x103 narrowing's result untested.
    int const localID = (int)GetPlayerConnectionID();
    unsigned char local = 0;
    if (sourceClient == -1 || sourceClient == localID)
        local = 1;

    if (SinglePlayer() && local == 0)
        return 0;

    CObject* const obj0 = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj0, CObject::CLASS_EQ_OBJ);

    CEquip* equip = eqObj->GetEquipManager().FindByID(*equipID);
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
    info.ObjectID = HostObjectID(this);
    info.SubObjID = *equipID;
    info.TargetObjectID = TargetObjectID(target);
    info.TargetSubObjID = subTarget;
    InvokeServerSetTarget(info);
    return 0;
}

// Retail: 0x00535330
int CClientEquippedObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    // Every path returns 0.
    unsigned char local = 1;
    if (sourceClient != -1)
        local = ((unsigned)sourceClient == GetPlayerConnectionID()) ? 1 : 0;
    // In single player only local requests go on.
    if (SinglePlayer() && local == 0)
        return 0;

    // The object narrowed by 0x103, null when the narrow fails -- read through below with no
    // test, as in the original.
    CObject* const obj = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);

    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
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

    // A local request goes to the server (no null test). The original leaves Pad_0x07 unset;
    // here it is zero.
    if (local == 0)
        return 0;

    ActivateEquipInfo info;
    info.ObjectID = GetID();
    info.EquipID = *equipID;
    info.Activate = activate;
    info.Pad_0x07 = 0;
    GetLocalServerInterface()->ActivateEquip(GetPlayerConnectionID(),
                                             info);
    return 0;
}

// Retail: 0x00535470
int CClientEquippedObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    // Use a repair kit / shield battery from the
    // cargo hold. There is no single-player test here.
    if (!IsLocalRequest(sourceClient))
        return -5;

    // No null test on the narrowed object.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CECargo* const cargo = CECargo::Cast(eqObj->GetEquipManager().FindByID(equipID));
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
        // The object is re-narrowed on every step, as in the original.
        EquipTraverser walk((int)EQUIP_TYPE_SHIELD);
        for (;;)
        {
            CEqObj* const owner = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
            CEquip* const shield = owner->GetEquipManager().Traverse(walk);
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

    // No null test on the server interface.
    SPUseItem info;
    info.ObjectID = GetID();
    info.ItemID = equipID;
    info.Count = (unsigned short)useCount;
    GetLocalServerInterface()->SPRequestUseItem(info, GetPlayerConnectionID());
    return 0;
}
