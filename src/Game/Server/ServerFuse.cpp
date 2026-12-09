// The server's fuse database (ServerFuseDB, loaded from the fuse ini files) and the fuse action
// classes: ignite, destroy or damage the root or a group, destroy or damage a hardpoint
// attachment, impulse, tumble, make invincible, dump cargo.
//
// See src/Game/Server/ServerFuse.h for what is and is not ported.
//
// Retail: Server.dll, classes ServerFuse, ServerFuseDB and the ServerFuseAction subclasses.

#include "ServerFuse.h"

#include "Common/INIReader.h"
#include "Common/Equip.h"
#include "Space/SrvGameObject.h"  // EqObj / GameObject slots every Trigger calls
#include "Server/StarSystem.h"       // StarSystem::FindObject (FUN_06d0c8d0)
#include "Server/CreateInfo.h"
#include "Server/IServerTypes.h"
#include "X86Math/X86Math.h"            // CI3DMathEngine::Rotate (TumbleAction)

#include <cstdlib> // rand (retail: MSVCRT.DLL::rand)
#include <cstring> // _stricmp (retail: DACOM.DLL::stricmp)

// Retail .text:06cfc650-06cffc97.
// Helpers local to this file.
namespace
{

// The DamageList every damage Trigger builds inline, filled the same way everywhere: cause
// 0x15, the source as inflictor, and its owner player when the source is a ship in the
// owner's system. The CSimple read has no null test (a non-CSimple source faults, in retail
// and here).
void InitFuseDamageList(DamageList& damage, CSrvEqObj* owner, unsigned sourceID)
{
    unsigned int inflictorOwner = 0;
    damage.Cause = DamageCause::FUSE;
    damage.InflictorID = sourceID;
    if (owner != nullptr && owner->GetOwnerSystem() != nullptr)
    {
        CSrvGameObject* source = owner->GetOwnerSystem()->FindObject(sourceID, OBJ_SHIP_MASK);
        if (source != nullptr)
            inflictorOwner = source->Csimple()->GetOwnerPlayer();
    }
    damage.InflictorOwner = inflictorOwner;
}

// TumbleAction's random interpolation, inlined four times: Low + rand() * 2^-15 * (High -
// Low). x87: evaluated in double, stored as a float.
float RandomBetween(int roll, float low, float high)
{
    double const scaled = (double)roll * (1.0 / 32768.0);
    return (float)(scaled * ((double)high - (double)low) +
                              (double)low);
}
} // namespace

// ---------------------------------------------------------------------------
// ServerFuse
// ---------------------------------------------------------------------------

CServerFuse::CServerFuse(IDString const& nickname, float lifetime)
    : CFuse(nickname, lifetime)
    , m_Owner(nullptr)
    , m_HasDestroyRoot(false)
{
}

CServerFuse::CServerFuse(CServerFuse const& other)
    : CFuse(other)
    , m_Owner(other.m_Owner)
    , m_HasDestroyRoot(other.m_HasDestroyRoot)
{
}

// Retail: 0x06cec7c0
CServerFuse::~CServerFuse()
{
}

// Retail: 0x06cfc650
bool CServerFuse::Read(INIReader& reader)
{
    if (!ReadFuseValues(reader))
        return false;
    if (!reader.ReadHeader())
        return true;

    for (;;)
    {
        // The headers are tested in retail's order.
        CServerFuseAction* action = nullptr;
        if (reader.IsHeader("ignite_fuse"))
        {
            action = new CIgniteFuseAction();
        }
        else if (reader.IsHeader("destroy_root"))
        {
            // Set before the allocation.
            m_HasDestroyRoot = true;
            action = new CDestroyRootAction();
        }
        else if (reader.IsHeader("damage_root"))
        {
            action = new CDamageRootAction();
        }
        else if (reader.IsHeader("destroy_group"))
        {
            action = new CDestroyGroupAction();
        }
        else if (reader.IsHeader("damage_group"))
        {
            action = new CDamageGroupAction();
        }
        else if (reader.IsHeader("destroy_hp_attachment"))
        {
            action = new CDestroyHardpointAttachmentAction();
        }
        else if (reader.IsHeader("damage_hp_attachment"))
        {
            action = new CDamageHardpointAttachmentAction();
        }
        else if (reader.IsHeader("impulse"))
        {
            action = new CImpulseAction();
        }
        else if (reader.IsHeader("tumble"))
        {
            action = new CTumbleAction();
        }
        else if (reader.IsHeader("make_invincible"))
        {
            action = new CMakeInvincibleAction();
        }
        else if (reader.IsHeader("dump_cargo"))
        {
            action = new CDumpCargoAction();
        }
        else if (reader.IsHeader("fuse"))
        {
            // The next fuse starts here; the caller reads it.
            return true;
        }

        if (action != nullptr)
        {
            // Unlike the exe reader (FUN_00529e10), a failed read does NOT end the fuse: the
            // insert is skipped and the action leaks (retail).
            if (action->Read(reader))
            {
                m_Actions.insert(std::multimap<float, CFuseAction*>::value_type(
                    action->GetTriggerTime(), action));
                if (action->ShouldRandomize())
                    m_NeedsRandomize = true;
            }
        }

        if (!reader.ReadHeader())
            return true;
    }
}

// The fuse and every action get the owner.
// Retail: 0x06cfd1e0
void CServerFuse::SetOwner(CSrvEqObj* newOwner)
{
    m_Owner = newOwner;
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end(); ++it)
        static_cast<CServerFuseAction*>(it->second)->SetOwner(newOwner);
}

// ---------------------------------------------------------------------------
// ServerFuseAction
// ---------------------------------------------------------------------------

CServerFuseAction::CServerFuseAction()
    : m_Owner(nullptr)
{
}

// FUN_06cfd1b0 is ~FuseAction inlined; the base destructor does the same here.
CServerFuseAction::~CServerFuseAction()
{
}

// ---------------------------------------------------------------------------
// IgniteFuseAction
// ---------------------------------------------------------------------------

CIgniteFuseAction::CIgniteFuseAction()
    : m_FuseT(0.0f)
{
    m_FuseID.Clear();
}

// Retail: 0x06cfcea0
CFuseAction* CIgniteFuseAction::Clone() const
{
    CIgniteFuseAction* copy = new CIgniteFuseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfefd0
bool CIgniteFuseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("fuse"))
            m_FuseID.ID = CreateID(reader.GetValueString());
        else if (reader.IsValue("fuse_t"))
            m_FuseT = (float)reader.GetValueFloat(0);
    }
    return true;
}

// Shared with DestroyGroupAction and DestroyHardpointAttachmentAction.
// Retail: 0x06cff150
void CIgniteFuseAction::CopyArchProperties(CIgniteFuseAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_FuseID = other.m_FuseID;
    m_FuseT = other.m_FuseT;
}

// The LightFuse result is unused; FuseAction::Trigger is inlined in retail.
// Retail: 0x06cff050
void CIgniteFuseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        GetOwner()->LightFuse(sourceID, m_FuseID, subObjID, m_FuseT, -1.0f);
    CFuseAction::Trigger(sourceID, subObjID);
}

// Unlike the base body, this clears m_Triggered; UnlightFuse runs whether or
// not the sub-object was present.
// Retail: 0x06cff0e0
void CIgniteFuseAction::UnTrigger(unsigned short subObjID)
{
    CFuseAction::UnTrigger(subObjID);
    m_Triggered = false;
    GetOwner()->UnlightFuse(m_FuseID, subObjID, m_FuseT);
}

// ---------------------------------------------------------------------------
// DestroyRootAction
// ---------------------------------------------------------------------------

// No fields of its own.
CDestroyRootAction::CDestroyRootAction()
{
}

// Retail: 0x06cfcb30
CFuseAction* CDestroyRootAction::Clone() const
{
    CDestroyRootAction* copy = new CDestroyRootAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// ReadFuseActionValue's result is not tested.
// Retail: 0x06cfe040
bool CDestroyRootAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
        ReadFuseActionValue(reader);
    return true;
}

// FuseAction::Trigger is inlined in retail.
// Retail: 0x06cfe070
void CDestroyRootAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        GetOwner()->Destroy(DESTROY_FUSE, sourceID);
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DamageRootAction
// ---------------------------------------------------------------------------

CDamageRootAction::CDamageRootAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
}

// Retail: 0x06cfcb90
CFuseAction* CDamageRootAction::Clone() const
{
    CDamageRootAction* copy = new CDamageRootAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfe0f0
bool CDamageRootAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("damage_type"))
        {
            // DACOM's stricmp (case-insensitive, unlike DamageGroupAction's compare).
            if (_stricmp(reader.GetValueString(), "absolute") == 0)
                m_CanKill = false;
            else
                m_CanKill = true;
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// Retail: 0x06cfe330
void CDamageRootAction::CopyArchProperties(CDamageRootAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Hitpoints = other.m_Hitpoints;
    m_CanKill = other.m_CanKill;
}

// FuseAction::Trigger is inlined in retail.
// Retail: 0x06cfe180
void CDamageRootAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictHullDamage((float)m_Hitpoints, m_CanKill, damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DestroyGroupAction
// ---------------------------------------------------------------------------

CDestroyGroupAction::CDestroyGroupAction()
    : m_Fate(0)
{
    m_GroupName.Clear();
}

// Retail: 0x06cfcc00
CFuseAction* CDestroyGroupAction::Clone() const
{
    CDestroyGroupAction* copy = new CDestroyGroupAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfe370
bool CDestroyGroupAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("group_name"))
        {
            m_GroupName.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("fate"))
        {
            // A stack TString<32> (clamped to 31 characters), compared byte-exactly. Any
            // other string leaves Fate unchanged.
            FixedString<32> fateName;
            fateName = reader.GetValueString();
            if (fateName == "debris")
                m_Fate = 2;
            else if (fateName == "disappear")
                m_Fate = 3;
        }
    }
    return true;
}

// FUN_06cff150 (ICF with IgniteFuseAction's).
void CDestroyGroupAction::CopyArchProperties(CDestroyGroupAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_GroupName = other.m_GroupName;
    m_Fate = other.m_Fate;
}

// FuseAction::Trigger is inlined in retail.
// Retail: 0x06cfe490
void CDestroyGroupAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // "random" (DAT_06d8d8ac) picks a living group and overwrites the name for good.
        if (_stricmp(m_GroupName.Value, g_RandomGroupName) == 0)
        {
            // ceqobj() is not null-tested.
            ArchGroupManager& groups = GetOwner()->Ceqobj()->GetArchGroups();
            int const living = groups.NumLiving();
            if (living > 0)
            {
                int const target = (rand() * living) / 0x8000;
                int counter = 0;
                ArchGrpTraverser walk;
                ArchGroup* group = groups.Traverse(walk);
                while (group != nullptr)
                {
                    // The counter is bumped BEFORE the compare, so the first living group is
                    // number 1 and a Target of 0 never matches: the name then stays "random"
                    // (retail quirk).
                    if (!group->IsDead())
                    {
                        ++counter;
                        if (counter == target)
                        {
                            // A raw pointer copy in retail.
                            m_GroupName = group->Name();
                            break;
                        }
                    }
                    group = groups.Traverse(walk);
                }
            }
            else
            {
                m_GroupName.Clear();
            }
        }

        // An empty name skips the damage.
        if (m_GroupName.Value[0] != '\0')
        {
            DamageList damage;
            InitFuseDamageList(damage, GetOwner(), sourceID);
            GetOwner()->DestroyGroupByName(m_GroupName.Value,
                                         (DamageEntry::SubObjFate)m_Fate, damage);
            GetOwner()->ApplyDamageList(damage);
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DamageGroupAction
// ---------------------------------------------------------------------------

CDamageGroupAction::CDamageGroupAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
    m_GroupName.Clear();
}

// Retail: 0x06cfcca0
CFuseAction* CDamageGroupAction::Clone() const
{
    CDamageGroupAction* copy = new CDamageGroupAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfe6c0
bool CDamageGroupAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("group_name"))
        {
            m_GroupName.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("damage_type"))
        {
            // A byte-exact compare, NOT the stricmp DamageRootAction uses.
            FixedString<32> damageType;
            damageType = reader.GetValueString();
            if (damageType == "absolute")
                m_CanKill = false;
            else
                m_CanKill = true;
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// Retail: 0x06cfe950
void CDamageGroupAction::CopyArchProperties(CDamageGroupAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_GroupName = other.m_GroupName;
    m_Hitpoints = other.m_Hitpoints;
    m_CanKill = other.m_CanKill;
}

// No "random" pick here -- the name goes out as read.
// Retail: 0x06cfe7d0
void CDamageGroupAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictGroupDamage(m_GroupName.Value, (float)m_Hitpoints, m_CanKill,
                                    damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DestroyHardpointAttachmentAction
// ---------------------------------------------------------------------------

CDestroyHardpointAttachmentAction::CDestroyHardpointAttachmentAction()
    : m_Fate(0)
{
    m_Hardpoint.Clear();
}

// Retail: 0x06cfcd50
CFuseAction* CDestroyHardpointAttachmentAction::Clone() const
{
    CDestroyHardpointAttachmentAction* copy = new CDestroyHardpointAttachmentAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfe9a0
bool CDestroyHardpointAttachmentAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("fate"))
        {
            // Byte-exact compares, as in DestroyGroupAction, plus "loot".
            FixedString<32> fateName;
            fateName = reader.GetValueString();
            if (fateName == "debris")
                m_Fate = 2;
            else if (fateName == "disappear")
                m_Fate = 3;
            else if (fateName == "loot")
                m_Fate = 5;
        }
    }
    return true;
}

// Retail: 0x06cff150
void CDestroyHardpointAttachmentAction::CopyArchProperties(CDestroyHardpointAttachmentAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Hardpoint = other.m_Hardpoint;
    m_Fate = other.m_Fate;
}

// FuseAction::Trigger is inlined in retail.
// Retail: 0x06cfeae0
void CDestroyHardpointAttachmentAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // "random" (DAT_06d8d8a8) picks an attached equip's hardpoint.
        if (_stricmp(m_Hardpoint.Value, g_RandomHardpointName) == 0)
        {
            // ceqobj() is not null-tested. CEquipTraverser(0x1fe0): attached equips.
            EquipManager& equips = GetOwner()->Ceqobj()->GetEquipManager();
            int count = 0;
            EquipTraverser walk(EQUIP_MASK_ATTACHED);
            // First pass: count the live equips.
            CEquip* equip = equips.Traverse(walk);
            while (equip != nullptr)
            {
                if (!equip->IsDestroyed())
                    ++count;
                equip = equips.Traverse(walk);
            }

            if (count != 0)
            {
                int const target = (rand() * count) / 0x8000;
                count = 0;
                walk.Restart();
                // Second pass: EVERY equip bumps the counter, destroyed ones included, before
                // the compare -- so a destroyed hardpoint can be picked and a Target of 0
                // never matches (the name then stays "random"). Retail quirk.
                equip = equips.Traverse(walk);
                while (equip != nullptr)
                {
                    ++count;
                    if (count == target)
                    {
                        // A raw pointer copy in retail; the 0x1fe0 traverser yields only
                        // attached (external) equips.
                        m_Hardpoint = static_cast<CExternalEquip*>(equip)->GetParentHPName();
                        break;
                    }
                    equip = equips.Traverse(walk);
                }
            }
            else
            {
                m_Hardpoint.Clear();
            }
        }

        // An empty name skips the damage.
        if (m_Hardpoint.Value[0] != '\0')
        {
            DamageList damage;
            InitFuseDamageList(damage, GetOwner(), sourceID);
            GetOwner()->DestroyEquipByHardpoint(m_Hardpoint.Value,
                                              (DamageEntry::SubObjFate)m_Fate, damage);
            GetOwner()->ApplyDamageList(damage);
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DamageHardpointAttachmentAction
// ---------------------------------------------------------------------------

CDamageHardpointAttachmentAction::CDamageHardpointAttachmentAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
    m_Hardpoint.Clear();
}

// Retail: 0x06cfcdf0
CFuseAction* CDamageHardpointAttachmentAction::Clone() const
{
    CDamageHardpointAttachmentAction* copy = new CDamageHardpointAttachmentAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cfed40
bool CDamageHardpointAttachmentAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("damage_type"))
        {
            // Byte-exact compare.
            FixedString<32> damageType;
            damageType = reader.GetValueString();
            if (damageType == "absolute")
                m_CanKill = false;
            else
                m_CanKill = true;
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// FUN_06cfe950 (ICF with DamageGroupAction's).
void CDamageHardpointAttachmentAction::CopyArchProperties(CDamageHardpointAttachmentAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Hardpoint = other.m_Hardpoint;
    m_Hitpoints = other.m_Hitpoints;
    m_CanKill = other.m_CanKill;
}

// DamageGroupAction's body with InflictEquipDamage (+0x1cc). No "random"
// pick.
// Retail: 0x06cfee50
void CDamageHardpointAttachmentAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictEquipDamage(m_Hardpoint.Value, (float)m_Hitpoints, m_CanKill,
                                    damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// ImpulseAction
// ---------------------------------------------------------------------------

CImpulseAction::CImpulseAction()
    : m_Force(0.0f)
    , m_Radius(0.0f)
    , m_Damage(0.0f)
{
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06cfcf60
CFuseAction* CImpulseAction::Clone() const
{
    CImpulseAction* copy = new CImpulseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cff170
bool CImpulseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("force"))
        {
            m_Force = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("radius"))
        {
            m_Radius = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("damage"))
        {
            m_Damage = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("pos_offset"))
        {
            // All three read before any is stored.
            float const x = (float)reader.GetValueFloat(0);
            float const y = (float)reader.GetValueFloat(1);
            float const z = (float)reader.GetValueFloat(2);
            m_PosOffset = {x, y, z};
        }
    }
    return true;
}

// The hardpoint IS copied here, unlike in the exe-side impulse action.
// Retail: 0x06cff550
void CImpulseAction::CopyArchProperties(CImpulseAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Hardpoint = other.m_Hardpoint;
    m_Force = other.m_Force;
    m_Radius = other.m_Radius;
    m_Damage = other.m_Damage;
    m_PosOffset = other.m_PosOffset;
}

// LAB_06cff290 (vftable .rdata:06d66c78 +0x1c). SourceId is not read by the body -- the
// blast is the owner's own.
void CImpulseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // Bails when the lookup fails or yields no system; the object out-param is never read.
        unsigned int ownerID = GetOwner()->GetID();
        CSrvGameObject* found = nullptr;
        CStarSystem* system = nullptr;
        if (Server_FindObject(ownerID, found, system) && system != nullptr)
        {
            long hpHandle = -1;
            HardpointInfo hpInfo;
            if (FindHardpointPS(GetOwner()->GetIndex(), m_Hardpoint.Value, hpHandle, hpInfo))
            {
                HardpointToWorld(GetOwner()->GetIndex(), hpInfo);

                Vector offset;
                Server_MathEngine()->TransposeTransform(offset, hpInfo.Orient, m_PosOffset);

                // x87: a float sum rounded from the 53-bit register equals the plain float sum.
                Vector blastPos;
                blastPos.x = (float)((double)offset.x + hpInfo.Position.x);
                blastPos.y = (float)((double)offset.y + hpInfo.Position.y);
                blastPos.z = (float)((double)offset.z + hpInfo.Position.z);

                // A stack explosion archetype named "FuseImpulse".
                Archetype::Explosion blast(IDString{CreateID("FuseImpulse")});
                blast.Radius = m_Radius;
                blast.Impulse = m_Force;
                blast.HullDamage = m_Damage;

                // The inlined ctor's defaults (cause 4), then get_id once more and cause 0x15
                // over the 4.
                ExplosionDamageEvent event;
                event.ExplodingObjID = 0;
                event.InflictorID = 0;
                event.Cause = DamageCause::EXPLOSION;
                event.ExplosionArch = nullptr;
                event.SkipCollisionGroup = nullptr;
                unsigned int const blastOwnerID = GetOwner()->GetID();
                event.ExplodingObjID = blastOwnerID;
                event.InflictorID = blastOwnerID;
                event.Position = blastPos;
                event.Cause = DamageCause::FUSE;
                event.ExplosionArch = &blast;

                system->Explode(event);
            }
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// TumbleAction
// ---------------------------------------------------------------------------

CTumbleAction::CTumbleAction()
    : m_AngDragScale(1.0f)
    , m_ThrottleLow(0.0f)
    , m_ThrottleHigh(0.0f)
    , m_EngineKill(false)
{
    m_TurnThrottleLow = {0.0f, 0.0f, 0.0f};
    m_TurnThrottleHigh = {1.0f, 1.0f, 1.0f};
}

// Retail: 0x06cfd010
CFuseAction* CTumbleAction::Clone() const
{
    CTumbleAction* copy = new CTumbleAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cff5a0
bool CTumbleAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("ang_drag_scale"))
        {
            m_AngDragScale = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("turn_throttle_x"))
        {
            m_TurnThrottleLow.x = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.x = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("turn_throttle_y"))
        {
            m_TurnThrottleLow.y = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.y = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("turn_throttle_z"))
        {
            m_TurnThrottleLow.z = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.z = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("throttle"))
        {
            m_ThrottleLow = (float)reader.GetValueFloat(0);
            m_ThrottleHigh = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("engine_kill"))
        {
            m_EngineKill = reader.GetValueBool(0);
        }
    }
    return true;
}

// The two turn-throttle vectors are NOT copied, so a clone keeps the
// constructor's (0,0,0) / (1,1,1) -- retail.
// Retail: 0x06cff940
void CTumbleAction::CopyArchProperties(CTumbleAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_AngDragScale = other.m_AngDragScale;
    m_ThrottleLow = other.m_ThrottleLow;
    m_ThrottleHigh = other.m_ThrottleHigh;
    m_EngineKill = other.m_EngineKill;
}

// Retail's null tests on the Owner -> CBase conversion come after Owner is
// already dereferenced, so they are not guards and have no counterpart here.
// Retail: 0x06cff6c0
void CTumbleAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // Players never tumble (the CSimple narrowing is not null-tested).
        if (GetOwner()->Csimple()->GetOwnerPlayer() == 0)
        {
            // Ships only.
            CObject* object = GetOwner()->Cobj();
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP))
            {
                // A ship driven by a behaviour manager is left alone.
                CEqObj* cq = GetOwner()->Ceqobj();
                if (cq->GetBehaviorInterface() == nullptr)
                {
                    CShip* ship = static_cast<CShip*>(GetOwner()->Cobj());
                    ship->SetAngularDragFactor(m_AngDragScale);

                    // Three random turn throttles, in x, y, z order.
                    Vector axis;
                    axis.x = RandomBetween(rand(), m_TurnThrottleLow.x, m_TurnThrottleHigh.x);
                    axis.y = RandomBetween(rand(), m_TurnThrottleLow.y, m_TurnThrottleHigh.y);
                    axis.z = RandomBetween(rand(), m_TurnThrottleLow.z, m_TurnThrottleHigh.z);

                    // Rotated into the ship's frame (CI3DMathEngine +0x30).
                    Transform const& ownerXform = GetOwner()->GetTransform();
                    Vector rotated;
                    Server_MathEngine()->Rotate(rotated, ownerXform, axis);

                    // Results unused.
                    Vector axisThrottle;
                    axisThrottle = rotated;
                    static_cast<IObjAffect*>(GetOwner())->SetAxisThrottle(axisThrottle);

                    float const throttle = RandomBetween(rand(), m_ThrottleLow, m_ThrottleHigh);
                    static_cast<IObjAffect*>(GetOwner())->SetThrottle(throttle);

                    // Deactivate the first engine (no null test); its id goes by address from
                    // a zero-extended dword local.
                    if (m_EngineKill)
                    {
                        unsigned int engineID = cq->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE)->GetID();
                        unsigned short const* engineIDPtr =
                            reinterpret_cast<unsigned short const*>(&engineID);
                        static_cast<IObjAffect*>(GetOwner())->ToggleItem(engineIDPtr, false, 0);
                    }
                }
            }
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// MakeInvincibleAction
// ---------------------------------------------------------------------------

CMakeInvincibleAction::CMakeInvincibleAction()
    : m_TurnOn(true)
{
}

// Retail: 0x06cfd0a0
CFuseAction* CMakeInvincibleAction::Clone() const
{
    CMakeInvincibleAction* copy = new CMakeInvincibleAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cff970
bool CMakeInvincibleAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("turn_on"))
            m_TurnOn = reader.GetValueBool(0);
    }
    return true;
}

// Retail: 0x06cffa80
void CMakeInvincibleAction::CopyArchProperties(CMakeInvincibleAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_TurnOn = other.m_TurnOn;
}

// Type 4 is the invincibility list key; turning off sets MaxHpLoss to 1.0f.
// Bytes +0x0a/+0x0b are stack residue in retail, zeroed here.
// Retail: 0x06cff9d0
void CMakeInvincibleAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        Invincibility command;
        command.Type = INVINCIBILITY_FUSE;
        command.Protect = m_TurnOn;
        command.FromPlayers = m_TurnOn;
        command.MaxHPLoss = m_TurnOn ? 0.0f : 1.0f;
        GetOwner()->SetInvincible(command);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// ---------------------------------------------------------------------------
// DumpCargoAction
// ---------------------------------------------------------------------------

CDumpCargoAction::CDumpCargoAction()
{
    m_OriginHardpoint.Clear();
}

// Retail: 0x06cfd110
CFuseAction* CDumpCargoAction::Clone() const
{
    CDumpCargoAction* copy = new CDumpCargoAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x06cffaa0
bool CDumpCargoAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("origin_hardpoint"))
            m_OriginHardpoint.Value = StringAlloc(reader.GetValueString(0), false);
    }
    return true;
}

// Retail: 0x06cffc80
void CDumpCargoAction::CopyArchProperties(CDumpCargoAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_OriginHardpoint = other.m_OriginHardpoint;
}

// FuseAction::Trigger is inlined in retail.
// Retail: 0x06cffb10
void CDumpCargoAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->DumpCargo(m_OriginHardpoint.Value, damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

// "random" -- the CRT dynamic initializers LAB_06cfe350 / LAB_06cfe980.
char const* g_RandomGroupName = StringAlloc("random", false);     // DAT_06d8d8ac
char const* g_RandomHardpointName = StringAlloc("random", false); // DAT_06d8d8a8

// ---------------------------------------------------------------------------
// ServerFuseDB
// ---------------------------------------------------------------------------

// DAT_06d8d870. Its CRT init / atexit pair is the std::map's own construction and
// destruction; neither deletes the ServerFuse values.
std::map<unsigned, CServerFuse*> ServerFuseDB::s_Fuses;

// Retail: 0x06cfd390
std::map<unsigned, CServerFuse*>& ServerFuseDB::Get()
{
    return s_Fuses;
}

// Every non-null prototype deleted in key order, then the map cleared.
// Retail: 0x06cfd3a0
void ServerFuseDB::Clear()
{
    for (std::map<unsigned, CServerFuse*>::iterator it = s_Fuses.begin(); it != s_Fuses.end(); ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    s_Fuses.clear();
}

// One LoadFile per path in FuseDB::m_FuseINIFiles.
// Retail: 0x06cfd4b0
void ServerFuseDB::LoadAll()
{
    for (std::list<FixedString<260>>::iterator it = s_FuseINIFiles.begin(); it != s_FuseINIFiles.end(); ++it)
        LoadFile(it->Data);
}

// Retail: 0x06cfd4e0
void ServerFuseDB::LoadFile(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.ReadHeader(); // result unused
    while (!reader.IsEnd())
    {
        if (reader.IsHeader("fuse"))
        {
            CServerFuse* newFuse = new CServerFuse(IDString{CreateID("")}, -1.0f);
            // A failed Read, or a nickname already in the map, leaks NewFuse (retail).
            if (newFuse->Read(reader))
                s_Fuses.insert(std::map<unsigned, CServerFuse*>::value_type(newFuse->Name().ID, newFuse));
        }
        else
        {
            reader.ReadHeader();
        }
    }
}
