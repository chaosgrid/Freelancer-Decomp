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
#include "Common/Csys.h"     // Acquire3DMathEngine
#include "Common/Fuse.h"
#include "Common/WeaponModDB.h"  // WeaponModDBGetShieldMod (CEShield::GetWeaponModifier)
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"   // Timing::GetGlobalTime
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

CEShieldGenerator::CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                                     Archetype::CShieldGeneratorArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD_GEN, ownerObj, equipID, archObj, missionFlag)
{
    // FUN_0629cd30: +0x54 is not written; the non-virtual CEquip::Activate.
    m_LinkedShield = nullptr;
    m_Opaque50Value = 0.0f;
    m_LastUpdateTime = Timing::GetGlobalTime();
    CEquip::Activate(true);
}

// RVA 0x3bc50. Retail quirk: m_LinkedShield is copied raw, not re-linked into the shield's
// generator list (as in CEShield's copy ctor).
CEShieldGenerator::CEShieldGenerator(CEShieldGenerator const& other)
    : CAttachedEquip(other)
{
    // The +0x54 gap is not copied.
    m_LinkedShield = other.m_LinkedShield;
    m_Opaque50Value = other.m_Opaque50Value;
    m_LastUpdateTime = other.m_LastUpdateTime;
}

CEShieldGenerator::~CEShieldGenerator()
{
    // RVA 0x3cdb0: unlink, then the non-virtual CExternalEquip::Destroy().
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
    CExternalEquip::Destroy();
}

bool CEShieldGenerator::IsFunctioning() const
{
    // FUN_0629ce20: CEquip::IsFunctioning plus a linked shield.
    if (IsActive() && !IsDisabled() && !IsDestroyed() && m_LinkedShield != nullptr)
        return true;
    return false;
}

bool CEShieldGenerator::Update(float dt, unsigned flags)
{
    // FUN_0629ce60. Retail quirk: Dt is replaced by the real elapsed global time (read twice).
    (void)dt;
    float realDt = (float)(Timing::GetGlobalTime() - m_LastUpdateTime);
    m_LastUpdateTime = Timing::GetGlobalTime();

    if (IsFunctioning())
    {
        // NaN health does not recharge.
        bool recharging = m_LinkedShield->GetRelativeHealth() < 1.0f;
        Archetype::CShieldGeneratorArchetype const* genArch = static_cast<Archetype::CShieldGeneratorArchetype const*>(m_Arch);
        // Kept on the x87 stack in retail.
        double draw = (double)(realDt) * genArch->m_ConstantPowerDraw;
        if (recharging)
            draw += (double)(realDt) * genArch->m_RebuildPowerDraw;
        // Not enough power (or NaN) skips both the draw and the regeneration.
        double power = m_Owner->GetPower();
        if (draw <= power)
        {
            m_Owner->SetPower((float)(power - draw));
            if (recharging)
            {
                float newHitPoints = (float)(
                    (double)(realDt) * genArch->m_RegenerationRate + m_LinkedShield->GetHitPoints());
                m_LinkedShield->SetHitPoints(newHitPoints);
            }
        }
    }
    return CAttachedEquip::Update(realDt, flags);
}

void CEShieldGenerator::Destroy()
{
    // RVA 0x3cf30, as the destructor.
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
    CExternalEquip::Destroy();
}

void CEShieldGenerator::LinkShield(CEShield* shield)
{
    // FUN_0629cf50; no null test.
    m_LinkedShield = shield;
    shield->AddGen(this);
}

bool CEShieldGenerator::IsLinked() const
{
    // RVA 0x3bc40
    return m_LinkedShield != nullptr;
}

void CEShieldGenerator::UnLinkShield()
{
    // RVA 0x3cf70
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
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

CEShield::CEShield(CEqObj* ownerObj, unsigned short equipID, Archetype::CShieldArchetype const* archObj,
                   bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD, ownerObj, equipID, archObj, missionFlag)
{
    // RVA 0x3bd70, in retail order.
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

    // Retail overrides the inherited Fate (1) with 3; the meaning of 3 is not identified.
    m_Fate = 3;

    // Retail inlines CEShield::Activate(true) here.
    Activate(true);
}

CEShield::CEShield(CEShield const& other)
    : CAttachedEquip(other)
{
    // RVA 0x3ba70. Retail quirk: the generators are copied without re-linking them to the new
    // shield.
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

CEShield::~CEShield()
{
    // FUN_0629bf00: CEShield::Destroy() inlined.
    CEShield::Destroy();
    delete m_Gens;
    m_Gens = nullptr;
}

void CEShield::Destroy()
{
    // FUN_0629c110. No null test of the generators.
    unsigned index = 0;
    for (; index < m_Gens->size(); ++index)
        (*m_Gens)[index]->SetLinkedShield(nullptr);
    m_Gens->clear();
    if (m_IntruderChecker != nullptr)
    {
        // Retail (0629c15b..0629c173, the inlined checker destructor) calls
        // DestroyPhantom(0) only when the checker's phantom is already null, so a live phantom
        // is never destroyed, and leaves m_IntruderChecker pointing at the deleted checker. The
        // port destroys a live phantom and clears the pointer. Nothing creates a checker, so
        // this does not run.
        if (m_IntruderChecker->GetPhantom() != nullptr)
            PhySys::DestroyPhantom(m_IntruderChecker->GetPhantom());
        delete m_IntruderChecker;
        m_IntruderChecker = nullptr;
    }
    CExternalEquip::Destroy();
}

bool CEShield::GetEquipDesc(EquipDesc& desc) const
{
    // RVA 0x3ba10 (an ICF-shared "return false"): unlike its siblings, no descriptor.
    (void)desc;
    return false;
}

bool CEShield::IsFunctioning() const
{
    // FUN_0629bfe0: CEquip::IsFunctioning plus m_Online.
    return IsActive() && !IsDisabled() && !IsDestroyed() && m_Online != 0;
}

bool CEShield::CanActivate() const
{
    // FUN_0629ca50. NaN fails both tests.
    if (!(Timing::GetGlobalTime() >= m_OfflineEndTime))
        return false;
    if (!(GetRelativeHealth() > m_OfflineThreshold))
        return false;
    if (m_IntruderChecker != nullptr && m_IntruderChecker->GetIntruderCount() != 0)
        return false;
    return true;
}

bool CEShield::ActivateInternal(bool on)
{
    // FUN_0629cad0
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

bool CEShield::Activate(bool on)
{
    // RVA 0x3c190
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

bool CEShield::Update(float dt, unsigned flags)
{
    // RVA 0x3c020
    if (!IsFunctioning() && IsActive() && CanActivate())
    {
        Notify(INotify::SHIELD_CAN_REACTIVATE, nullptr);
        ActivateInternal(true);
    }
    return CAttachedEquip::Update(dt, flags);
}

void CEShield::SetHitPoints(float hit)
{
    // RVA 0x3c2d0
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

float CEShield::GetHitPoints() const
{
    // RVA 0x3ba30 (ICF-shared with CEEngine::GetCruiseChargeTimeElapsed).
    return m_CurrentHitPoints;
}

bool CEShield::Connect(char const* hpName)
{
    // RVA 0x3c470
    if (!CAttachedEquip::Connect(hpName))
        return false;

    // inst_to_part is inlined in retail. No Attachment or owner test.
    CObject* physicsOwner = GetAttachment()->GetPhysicsOwner();
    physicsOwner->FlagPartAsShield(physicsOwner->InstToPart(GetAttachment()->GetRootIndex()));
    GetAttachment()->EnableCollisions(m_Online != 0);

    if (m_IntruderChecker != nullptr)
    {
        // AttachIntruderChecker inlined.
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), m_Online == 0);
    }

    // Publish the shield's physical sphere as the root instance's local-space extent. The
    // radius argument is the rounded float local. No null tests; math engine
    // DAT_063fc204.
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

void CEShield::Disconnect()
{
    // FUN_0629c5a0: DestroyIntruderChecker inlined.
    DestroyIntruderChecker();
    CAttachedEquip::Disconnect();
}

void CEShield::AttachIntruderChecker()
{
    // FUN_0629c950
    if (m_IntruderChecker != nullptr)
    {
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), m_Online == 0);
    }
}

void CEShield::DestroyIntruderChecker()
{
    // FUN_0629c980
    CEShieldIntruderChecker* checker = m_IntruderChecker;
    if (checker != nullptr)
    {
        checker->SetIntruderCount(-1);
        PhySys::DestroyPhantom(checker->GetPhantom());
        checker->SetPhantom(nullptr);
    }
}

void CEShieldIntruderChecker::Added(CObject* obj)
{
    // FUN_0629cd10
    (void)obj;
    ++m_IntruderCount;
}

void CEShieldIntruderChecker::Deleted(CObject* obj)
{
    // FUN_0629cd20
    (void)obj;
    --m_IntruderCount;
}

void CEShieldIntruderChecker::Attach(CEShield* shield)
{
    // FUN_0629cb70
    if (m_Phantom != nullptr)
    {
        m_IntruderCount = -1;
        PhySys::DestroyPhantom(m_Phantom);
        m_Phantom = nullptr;
    }
    if (shield == nullptr)
        return;
    CObject* body = shield->GetPhysicsOwner();   // non-virtual in retail
    if (body == nullptr)
        return;

    PhySys::PhantomParms parms;
    parms.systemID = 0;
    parms.physicalUnmoveable = 0;
    parms.resolveCompoundMindists = 0;
    parms.position.x = 0.0f;
    parms.position.y = 0.0f;
    parms.position.z = 0.0f;
    MatrixSetIdentity(parms.orientation);
    parms.listener = nullptr;
    char const* group = PhySys::GetCollisionGroup(body);
    unsigned byte = 0;
    do
    {
        parms.name[byte] = group[byte];   // inline strcpy, unbounded as in retail
    } while (group[byte++] != '\0');
    parms.systemID = body->GetPhysicsSystemID();
    shield->GetConnectionPosition(&parms.position, &parms.orientation);
    parms.listener = this;
    parms.resolveCompoundMindists = 1;

    // The part is looked up by the CRC half of the root instance's name.
    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, shield->GetRootIndex());
    PhyArch::Part const* part = shield->EquipArch()->GetPhyPart(name.crc);
    if (part != nullptr)
    {
        PhySys::CreatePhantom(parms, *part, m_Phantom);
        PhySys::AttachPhantom(body, m_Phantom);
        m_IntruderCount = 0;
        return;
    }
    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: Couldn't find shield geometry for shield intruder-checker: %s.",
          g_CEShieldSource, 0x1e9, body->GetArchetype()->m_Nickname.GetString());
}

void CEShield::ShieldBatteryBoost(float amount)
{
    // FUN_0629caa0: the argument is the new absolute hit points, not an increment.
    if (m_MaxHitPoints > 0.0f)
    {
        m_OfflineEndTime = 0.0;
        SetHitPoints(amount);
    }
}

void CEShield::AddGen(CEShieldGenerator* gen)
{
    // FUN_0629c5e0. No Gen or Gen->Arch test.
    Archetype::CShieldGeneratorArchetype* genArch = static_cast<Archetype::CShieldGeneratorArchetype*>(gen->GetArch());

    // The toughest generator's archetype dominates (signed compare).
    if (m_DominantGenArch == nullptr || m_DominantGenArch->m_Toughness < genArch->m_Toughness)
        m_DominantGenArch = genArch;

    // A running average in one x87 expression, rounded once.
    int const existingCount = (int)m_Gens->size();
    m_OfflineThreshold = (float)(((double)existingCount * (double)m_OfflineThreshold +
                                (double)genArch->m_OfflineThreshold) /
                               (double)(existingCount + 1));
    if (m_OfflineRebuildTime < genArch->m_OfflineRebuildTime)
        m_OfflineRebuildTime = genArch->m_OfflineRebuildTime;
    m_MaxHitPoints = genArch->m_MaxCapacity + m_MaxHitPoints;

    // CEShield's own overrides (may bring the shield back online).
    SetHitPoints(GetHitPoints() + genArch->m_MaxCapacity);

    m_Gens->push_back(gen);

    // The virtual CEShield::Update(0, 0): may reactivate a shield starved for generators.
    Update(0.0f, 0);
}

void CEShield::RemGen(CEShieldGenerator* gen)
{
    // RVA 0x3c820: the aggregates are rebuilt from the remaining generators (the threshold is
    // an average). No Gen, element or element Arch test.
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
        if (m_DominantGenArch == nullptr || m_DominantGenArch->m_Toughness < remArch->m_Toughness)
            m_DominantGenArch = remArch;
        m_OfflineThreshold = remArch->m_OfflineThreshold + m_OfflineThreshold;  // running sum; averaged below
        if (m_OfflineRebuildTime < remArch->m_OfflineRebuildTime)
            m_OfflineRebuildTime = remArch->m_OfflineRebuildTime;
        m_MaxHitPoints = remArch->m_MaxCapacity + m_MaxHitPoints;
        ++it;
    }

    // Notify when the dominant archetype's nickname changed. The old one is dereferenced with
    // no null test (it cannot be null while a generator remains).
    if (m_DominantGenArch != nullptr && m_DominantGenArch->m_Nickname.m_ID != oldDominantGenArch->m_Nickname.m_ID)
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
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

float CEShield::GetMaxHitPoints() const
{
    // RVA 0x3ba20
    return m_MaxHitPoints;
}

float CEShield::GetOfflineThreshold() const
{
    // RVA 0x3ba40
    return m_OfflineThreshold;
}

float CEShield::GetOfflineRebuildTime() const
{
    // RVA 0x3ba50
    return m_OfflineRebuildTime;
}

Archetype::CShieldGeneratorArchetype const* CEShield::ShieldGenArch() const
{
    // RVA 0x3ba60: the dominant (toughest) generator's archetype.
    return m_DominantGenArch;
}

double CEShield::GetWeaponModifier(IDString const& weaponType) const
{
    // FUN_0629c9b0: the float-summed mean of FUN_06341c70 over the generators, left unrounded
    // in ST0 (hence double); 1.0 with none. No Gen / Arch test.
    float sum = 0.0f;
    unsigned const count = (unsigned)m_Gens->size();
    for (unsigned index = 0; index < count; ++index)
    {
        Archetype::CShieldGeneratorArchetype const* genArch = (*m_Gens)[index]->ShieldGenArch();
        sum = WeaponModDBGetShieldMod(weaponType.m_ID, genArch->m_ShieldType.m_ID) + sum;
    }
    if (count == 0)
        return 1.0f;
    return (double)sum / (double)count;
}

Archetype::CShieldGeneratorArchetype const* CEShieldGenerator::ShieldGenArch() const
{
    return static_cast<Archetype::CShieldGeneratorArchetype const*>(m_Arch);
}

Archetype::CShieldArchetype const* CEShield::ShieldArch() const
{
    return static_cast<Archetype::CShieldArchetype const*>(m_Arch);
}

bool CEShield::IsLootable() const
{
    // RVA 0x3ba00 (ICF-shared).
    return false;
}

void CEShield::SetFate(DamageEntry::SubObjFate fateValue)
{
    // RVA 0x8d730 (an ICF-shared empty body).
    (void)fateValue;
}
