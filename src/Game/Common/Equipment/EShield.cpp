// The shield equipment: CEShieldGenerator, CEShield and CEShieldIntruderChecker.
//
// Declared in EShield.h; shared helpers are in EquipInternal.h (namespace
// CmnCequip).
//
// Retail: Common.dll, Common\CEShield.cpp.

#include "Common/Equip.h"
#include "Common/EShield.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/WeaponModDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Constants local to this file.
namespace
{
    const char g_CEShieldSource[] = "E:\\FL\\Scratch\\Source\\Common\\CEShield.cpp";
} // namespace

// Retail: 0x0629cd30
CEShieldGenerator::CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                                     Archetype::CShieldGeneratorArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD_GEN, ownerObj, equipID, archObj, missionFlag)
{
    // The non-virtual CEquip::Activate.
    m_LinkedShield = nullptr;
    m_LastUpdateTime = Timing::GetGlobalTime();
    CEquip::Activate(true);
}

// As in the original, m_LinkedShield is copied raw, not re-linked into the shield's generator
// list (as in CEShield's copy ctor).
// Retail: 0x0629bc50
CEShieldGenerator::CEShieldGenerator(CEShieldGenerator const& other)
    : CAttachedEquip(other)
{
    m_LinkedShield = other.m_LinkedShield;
    m_LastUpdateTime = other.m_LastUpdateTime;
}

// Retail: 0x0629cdb0
CEShieldGenerator::~CEShieldGenerator()
{
    // Unlink, then the non-virtual CExternalEquip::Destroy().
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
    CExternalEquip::Destroy();
}

// Retail: 0x0629ce20
bool CEShieldGenerator::IsFunctioning() const
{
    // CEquip::IsFunctioning plus a linked shield.
    if (IsActive() && !IsDisabled() && !IsDestroyed() && m_LinkedShield != nullptr)
        return true;
    return false;
}

// Retail: 0x0629ce60
bool CEShieldGenerator::Update(float dt, unsigned flags)
{
    // As in the original, dt is replaced by the real elapsed global time (read twice).
    (void)dt;
    float realDt = (float)(Timing::GetGlobalTime() - m_LastUpdateTime);
    m_LastUpdateTime = Timing::GetGlobalTime();

    if (IsFunctioning())
    {
        // NaN health does not recharge.
        bool recharging = m_LinkedShield->GetRelativeHealth() < 1.0f;
        Archetype::CShieldGeneratorArchetype const* genArch = static_cast<Archetype::CShieldGeneratorArchetype const*>(m_Arch);
        // Kept unrounded (x87).
        double draw = (double)(realDt) * genArch->ConstantPowerDraw;
        if (recharging)
            draw += (double)(realDt) * genArch->RebuildPowerDraw;
        // Not enough power (or NaN) skips both the draw and the regeneration.
        double power = m_Owner->GetPower();
        if (draw <= power)
        {
            m_Owner->SetPower((float)(power - draw));
            if (recharging)
            {
                float newHitPoints = (float)(
                    (double)(realDt) * genArch->RegenerationRate + m_LinkedShield->GetHitPoints());
                m_LinkedShield->SetHitPoints(newHitPoints);
            }
        }
    }
    return CAttachedEquip::Update(realDt, flags);
}

// Retail: 0x0629cf30
void CEShieldGenerator::Destroy()
{
    // As the destructor.
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
    CExternalEquip::Destroy();
}

// Retail: 0x0629cf50
void CEShieldGenerator::LinkShield(CEShield* shield)
{
    // No null test.
    m_LinkedShield = shield;
    shield->AddGen(this);
}

// Retail: 0x0629bc40
bool CEShieldGenerator::IsLinked() const
{
    return m_LinkedShield != nullptr;
}

// Retail: 0x0629cf70
void CEShieldGenerator::UnLinkShield()
{
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
}

CEShieldGenerator* __cdecl CEShieldGenerator::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SHIELD_GEN)
        return nullptr;
    return static_cast<CEShieldGenerator*>(equip);
}

CEShieldGenerator const* __cdecl CEShieldGenerator::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629bd70
CEShield::CEShield(CEqObj* ownerObj, unsigned short equipID, Archetype::CShieldArchetype const* archObj,
                   bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD, ownerObj, equipID, archObj, missionFlag)
{
    // In the original's order.
    m_Online = 0;
    m_CurrentHitPoints = 0.0f;
    m_OfflineEndTime = 0.0;
    m_MissionFlagCopy = missionFlag ? 1 : 0;
    m_Gens = new std::vector<CEShieldGenerator*>();
    m_DominantGenArch = nullptr;
    m_OfflineThreshold = 0.0f;
    m_OfflineRebuildTime = 0.0f;
    m_MaxHitPoints = 0.0f;
    m_IntruderChecker = nullptr;

    // A shield disappears when its attachment is cut: Disconnect detaches it in place without
    // the unknown-fate warning, and SetFate does not change it.
    m_Fate = (int)DamageEntry::SubObjFate::DISAPPEAR;

    Activate(true);
}

// Retail: 0x0629ba70
CEShield::CEShield(CEShield const& other)
    : CAttachedEquip(other)
{
    // As in the original, the generators are copied without re-linking them to the new shield.
    m_Online = other.m_Online;
    m_CurrentHitPoints = other.m_CurrentHitPoints;
    m_OfflineEndTime = other.m_OfflineEndTime;
    m_MissionFlagCopy = other.m_MissionFlagCopy;
    m_Gens = new std::vector<CEShieldGenerator*>(*other.m_Gens);
    m_DominantGenArch = other.m_DominantGenArch;
    m_OfflineThreshold = other.m_OfflineThreshold;
    m_OfflineRebuildTime = other.m_OfflineRebuildTime;
    m_MaxHitPoints = other.m_MaxHitPoints;
    m_IntruderChecker = other.m_IntruderChecker;
}

// Retail: 0x0629bf00
CEShield::~CEShield()
{
    Destroy();
    delete m_Gens;
    m_Gens = nullptr;
}

// Retail: 0x0629c110
void CEShield::Destroy()
{
    // No null test of the generators.
    unsigned index = 0;
    for (; index < m_Gens->size(); ++index)
        (*m_Gens)[index]->SetLinkedShield(nullptr);
    m_Gens->clear();
    if (m_IntruderChecker != nullptr)
    {
        // The original calls DestroyPhantom(0) only when the checker's phantom is already null,
        // so a live phantom is never destroyed, and leaves m_IntruderChecker pointing at the
        // deleted checker. Here a live phantom is destroyed and the pointer cleared. Nothing
        // creates a checker, so this does not run.
        if (m_IntruderChecker->GetPhantom() != nullptr)
            PhySys::DestroyPhantom(m_IntruderChecker->GetPhantom());
        delete m_IntruderChecker;
        m_IntruderChecker = nullptr;
    }
    CExternalEquip::Destroy();
}

// Retail: 0x0629ba10
bool CEShield::GetEquipDesc(EquipDesc& desc) const
{
    // Unlike its siblings, no descriptor.
    (void)desc;
    return false;
}

// Retail: 0x0629bfe0
bool CEShield::IsFunctioning() const
{
    // CEquip::IsFunctioning plus m_Online.
    return IsActive() && !IsDisabled() && !IsDestroyed() && m_Online != 0;
}

// Retail: 0x0629ca50
bool CEShield::CanActivate() const
{
    // NaN fails both tests.
    if (!(Timing::GetGlobalTime() >= m_OfflineEndTime))
        return false;
    if (!(GetRelativeHealth() > m_OfflineThreshold))
        return false;
    if (m_IntruderChecker != nullptr && m_IntruderChecker->IntruderCount != 0)
        return false;
    return true;
}

// Retail: 0x0629cad0
bool CEShield::ActivateInternal(bool on)
{
    if (m_Online == (unsigned char)(on))
        return m_Online != 0;

    if (GetAttachment() != nullptr)
    {
        GetAttachment()->EnableCollisions(on);
        if (m_IntruderChecker != nullptr)
            PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), !on);
        m_Online = on ? 1 : 0;
        Notify(INotify::SHIELD_OFFLINE_STATE_CHANGED, &m_Online);
        return m_Online != 0;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CEShieldSource, 0x195,
          "Tried to change change activation state on non-connected shield.");
    return m_Online != 0;
}

// Retail: 0x0629c190
bool CEShield::Activate(bool on)
{
    CEquip::Activate(on);
    if (IsActive())
    {
        if (CanActivate())
            ActivateInternal(true);
        return true;
    }
    if (m_Online != 0)
        ActivateInternal(false);
    return false;
}

// Retail: 0x0629c020
bool CEShield::Update(float dt, unsigned flags)
{
    if (!IsFunctioning() && IsActive() && CanActivate())
    {
        Notify(INotify::SHIELD_CAN_REACTIVATE, nullptr);
        ActivateInternal(true);
    }
    return CAttachedEquip::Update(dt, flags);
}

// Retail: 0x0629c2d0
void CEShield::SetHitPoints(float hit)
{
    if (m_MaxHitPoints < hit)
        hit = m_MaxHitPoints;
    m_CurrentHitPoints = hit;

    if (IsFunctioning())
    {
        if (GetRelativeHealth() <= m_OfflineThreshold)
        {
            Notify(INotify::SHIELD_WENT_OFFLINE, nullptr);
            m_OfflineEndTime = Timing::GetGlobalTime() + m_OfflineRebuildTime;
            ActivateInternal(false);
        }
    }
    else if (IsActive() && CanActivate())
    {
        Notify(INotify::SHIELD_CAN_REACTIVATE, nullptr);
        ActivateInternal(true);
    }
}

// Retail: 0x0629ba30
float CEShield::GetHitPoints() const
{
    return m_CurrentHitPoints;
}

// Retail: 0x0629c470
bool CEShield::Connect(char const* hpName)
{
    if (!CAttachedEquip::Connect(hpName))
        return false;

    // No attachment or owner test.
    CObject* physicsOwner = GetAttachment()->GetPhysicsOwner();
    physicsOwner->FlagPartAsShield(physicsOwner->InstToPart(GetAttachment()->GetRootIndex()));
    GetAttachment()->EnableCollisions(m_Online != 0);

    if (m_IntruderChecker != nullptr)
    {
        // As in AttachIntruderChecker.
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), m_Online == 0);
    }

    // Publish the shield's physical sphere as the root instance's local-space extent. The
    // radius argument is the rounded float local. No null tests.
    long const root = GetAttachment()->GetRootIndex();
    CObject* radiusOwner = GetAttachment()->GetPhysicsOwner();
    Vector worldCenter;
    float const radius = radiusOwner->GetPhysicalRadiusR(worldCenter);
    Transform const* instXform = DALib::g_Engine->GetInstanceTransform(root);
    CI3DMathEngine* math = Acquire3DMathEngine();
    Vector localCenter;
    math->InverseTransform(localCenter, *instXform, worldCenter);
    DALib::g_Engine->SetInstanceExtent(root, 1, radius, &localCenter);

    return true;
}

// Retail: 0x0629c5a0
void CEShield::Disconnect()
{
    DestroyIntruderChecker();
    CAttachedEquip::Disconnect();
}

// Retail: 0x0629c950
void CEShield::AttachIntruderChecker()
{
    if (m_IntruderChecker != nullptr)
    {
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), m_Online == 0);
    }
}

// Retail: 0x0629c980
void CEShield::DestroyIntruderChecker()
{
    CEShieldIntruderChecker* checker = m_IntruderChecker;
    if (checker != nullptr)
    {
        checker->IntruderCount = -1;
        PhySys::DestroyPhantom(checker->GetPhantom());
        checker->SetPhantom(nullptr);
    }
}

// Retail: 0x0629cd10
void CEShieldIntruderChecker::Added(CObject* obj)
{
    (void)obj;
    ++IntruderCount;
}

// Retail: 0x0629cd20
void CEShieldIntruderChecker::Deleted(CObject* obj)
{
    (void)obj;
    --IntruderCount;
}

// Retail: 0x0629cb70
void CEShieldIntruderChecker::Attach(CEShield* shield)
{
    if (m_Phantom != nullptr)
    {
        IntruderCount = -1;
        PhySys::DestroyPhantom(m_Phantom);
        m_Phantom = nullptr;
    }
    if (shield == nullptr)
        return;
    CObject* body = shield->GetPhysicsOwner();
    if (body == nullptr)
        return;

    PhySys::PhantomParms parms;
    parms.SystemID = 0;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Position.x = 0.0f;
    parms.Position.y = 0.0f;
    parms.Position.z = 0.0f;
    MatrixSetIdentity(parms.Orientation);
    parms.Listener = nullptr;
    char const* group = PhySys::GetCollisionGroup(body);
    unsigned byte = 0;
    do
    {
        parms.Name[byte] = group[byte];   // unbounded strcpy, as in the original
    } while (group[byte++] != '\0');
    parms.SystemID = body->PhysicsSystemID;
    shield->GetConnectionPosition(&parms.Position, &parms.Orientation);
    parms.Listener = this;
    parms.ResolveCompoundMindists = 1;

    // The part is looked up by the CRC half of the root instance's name.
    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, shield->GetRootIndex());
    PhyArch::Part const* part = shield->EquipArch()->GetPhyPart(name.CRC);
    if (part != nullptr)
    {
        PhySys::CreatePhantom(parms, *part, m_Phantom);
        PhySys::AttachPhantom(body, m_Phantom);
        IntruderCount = 0;
        return;
    }
    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: Couldn't find shield geometry for shield intruder-checker: %s.",
          g_CEShieldSource, 0x1e9, body->GetArchetype()->Nickname.GetString());
}

// Retail: 0x0629caa0
void CEShield::ShieldBatteryBoost(float amount)
{
    // The argument is the new absolute hit points, not an increment.
    if (m_MaxHitPoints > 0.0f)
    {
        m_OfflineEndTime = 0.0;
        SetHitPoints(amount);
    }
}

// Retail: 0x0629c5e0
void CEShield::AddGen(CEShieldGenerator* gen)
{
    // No gen or generator archetype test.
    Archetype::CShieldGeneratorArchetype* genArch = static_cast<Archetype::CShieldGeneratorArchetype*>(gen->GetArch());

    // The toughest generator's archetype dominates (signed compare).
    if (m_DominantGenArch == nullptr || m_DominantGenArch->Toughness < genArch->Toughness)
        m_DominantGenArch = genArch;

    // A running average in one x87 expression, rounded once.
    int const existingCount = (int)m_Gens->size();
    m_OfflineThreshold = (float)(((double)existingCount * (double)m_OfflineThreshold +
                                (double)genArch->OfflineThreshold) /
                               (double)(existingCount + 1));
    if (m_OfflineRebuildTime < genArch->OfflineRebuildTime)
        m_OfflineRebuildTime = genArch->OfflineRebuildTime;
    m_MaxHitPoints = genArch->MaxCapacity + m_MaxHitPoints;

    // CEShield's own overrides (may bring the shield back online).
    SetHitPoints(GetHitPoints() + genArch->MaxCapacity);

    m_Gens->push_back(gen);

    // The virtual CEShield::Update(0, 0): may reactivate a shield starved for generators.
    Update(0.0f, 0);
}

// Retail: 0x0629c820
void CEShield::RemGen(CEShieldGenerator* gen)
{
    // The aggregates are rebuilt from the remaining generators (the threshold is an average).
    // No gen, element or element archetype test.
    Archetype::CShieldGeneratorArchetype* oldDominantGenArch = m_DominantGenArch;

    m_DominantGenArch = nullptr;
    m_OfflineThreshold = 0.0f;
    m_OfflineRebuildTime = 0.0f;
    m_MaxHitPoints = 0.0f;

    for (std::vector<CEShieldGenerator*>::iterator it = m_Gens->begin(); it != m_Gens->end(); )
    {
        if (*it == gen)
        {
            // Every duplicate is removed too.
            it = m_Gens->erase(it);
            continue;
        }

        // Each float sum is rounded by its own store.
        Archetype::CShieldGeneratorArchetype* remArch = static_cast<Archetype::CShieldGeneratorArchetype*>((*it)->GetArch());
        if (m_DominantGenArch == nullptr || m_DominantGenArch->Toughness < remArch->Toughness)
            m_DominantGenArch = remArch;
        m_OfflineThreshold = remArch->OfflineThreshold + m_OfflineThreshold;  // running sum; averaged below
        if (m_OfflineRebuildTime < remArch->OfflineRebuildTime)
            m_OfflineRebuildTime = remArch->OfflineRebuildTime;
        m_MaxHitPoints = remArch->MaxCapacity + m_MaxHitPoints;
        ++it;
    }

    // Notify when the dominant archetype's nickname changed. The old one is dereferenced with
    // no null test (it cannot be null while a generator remains).
    if (m_DominantGenArch != nullptr && m_DominantGenArch->Nickname.ID != oldDominantGenArch->Nickname.ID)
    {
        Notify(INotify::SHIELD_GENERATOR_SET_CHANGED, nullptr);
    }

    unsigned const remainingCount = (unsigned)m_Gens->size();
    if (remainingCount != 0)
        m_OfflineThreshold = (float)((double)m_OfflineThreshold / (double)remainingCount);

    // Note: m_CurrentHitPoints is not clamped to a lowered m_MaxHitPoints unless it reaches 0.
    if (m_MaxHitPoints == 0.0f)
        SetHitPoints(0.0f);

    Update(0.0f, 0);
}

CEShield* __cdecl CEShield::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SHIELD)
        return nullptr;
    return static_cast<CEShield*>(equip);
}

CEShield const* __cdecl CEShield::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629ba20
float CEShield::GetMaxHitPoints() const
{
    return m_MaxHitPoints;
}

// Retail: 0x0629ba40
float CEShield::GetOfflineThreshold() const
{
    return m_OfflineThreshold;
}

// Retail: 0x0629ba50
float CEShield::GetOfflineRebuildTime() const
{
    return m_OfflineRebuildTime;
}

// Retail: 0x0629ba60
Archetype::CShieldGeneratorArchetype const* CEShield::ShieldGenArch() const
{
    // The dominant (toughest) generator's archetype.
    return m_DominantGenArch;
}

// Retail: 0x0629c9b0
double CEShield::GetWeaponModifier(IDString const& weaponType) const
{
    // The float-summed mean of WeaponModDBGetShieldMod over the generators, left unrounded
    // (hence double); 1.0 with none. No generator or archetype test.
    float sum = 0.0f;
    unsigned const count = (unsigned)m_Gens->size();
    for (unsigned index = 0; index < count; ++index)
    {
        Archetype::CShieldGeneratorArchetype const* genArch = (*m_Gens)[index]->ShieldGenArch();
        sum = WeaponModDBGetShieldMod(weaponType.ID, genArch->ShieldType.ID) + sum;
    }
    if (count == 0)
        return 1.0f;
    return (double)sum / (double)count;
}

// Retail: 0x0629fb90
Archetype::CShieldGeneratorArchetype const* CEShieldGenerator::ShieldGenArch() const
{
    return static_cast<Archetype::CShieldGeneratorArchetype const*>(m_Arch);
}

// Retail: 0x0629fb90
Archetype::CShieldArchetype const* CEShield::ShieldArch() const
{
    return static_cast<Archetype::CShieldArchetype const*>(m_Arch);
}

// Retail: 0x0629ba00
bool CEShield::IsLootable() const
{
    return false;
}

// Retail: 0x062ed730
void CEShield::SetFate(DamageEntry::SubObjFate fateValue)
{
    (void)fateValue;
}
