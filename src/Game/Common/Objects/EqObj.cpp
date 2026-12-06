// CEqObj: the object that carries equipment, the base of ships and solars, and
// CEqObj::DockAnimInfo.
//
// Owns the equipment manager and the collision groups of an object, creates them from the
// archetype in init, and handles activation (docking and the like), update and the connection to
// the object database.
//
// Retail: Common.dll, Common\CEqObj.cpp.

#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "Common/EShield.h"
#include "Common/Hierarchy.h"
#include "X86Math/X86Math.h"

#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Common/AnimDB.h"  // AnimDB::Add/Rem (AnimDB.cpp)
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h" // Geometry::Sphere

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Math/X87Trig.h"       // retail's inline FSIN / FCOS (CEqObj::launch_pos)

#include <cmath>
#include <list>
#include <new>      // placement new (get_equip_desc_list)
#include <string.h>

// Helpers local to this file.
namespace
{
    const char g_CEqObjSource[] = "E:\\FL\\Scratch\\Source\\Common\\CEqObj.cpp";

    // 0x1ee0: CAttachedEquip's family (0x1fe0) without EQUIP_TYPE_SHIELD, the walk mask of the
    // get_total_* family.
    const int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                      EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                      EQUIP_TYPE_CLOAK;
    static_assert(ATTACHED_NO_SHIELD_MASK == 0x1ee0, "the 0x1ee0 traverser mask");
} // namespace

CEqObj::CEqObj(Class objectClass)

    : CSimple(objectClass)
{
    // FUN_062a9010
    m_EquipManager.Init(this);
    m_VibeID = -1;
    // The accessory ids (+0x118..+0x134) are left unwritten, as retail does.
    m_SpaceCostume.m_PartIDs[0] = 0;
    m_SpaceCostume.m_PartIDs[1] = 0;
    m_SpaceCostume.m_PartIDs[2] = 0;
    m_SpaceCostume.m_PartIDs[3] = 0;
    m_SpaceCostume.m_AccessoryCount = 0;
    m_VoiceID = 0;
    m_CloakPercent = 0.0f;
    m_ArchGroups.Init(this);
    m_WeaponsOffline = 0;
    m_DockingBaseID = 0;
    m_DockingPointBaseID = 0;
    // Only the client connects an INotify listener (Server.dll never calls connect), so a
    // server-side CEqObj keeps it null and notify() is a no-op.
    m_Notify = nullptr;
    m_ExplosionDmgCached = false;
    m_ExplosionDmgRadius = 0.0f;
    m_ExplosionDmgCenter.x = 0.0f;
    m_ExplosionDmgCenter.y = 0.0f;
    m_ExplosionDmgCenter.z = 0.0f;
    m_ControlExclusion = 0;
    m_BehaviorMgr = nullptr;
    m_Power = 0.0f;
    m_MaxPower = 0.0f;
    m_BehaviorIndex = -1;
}

// FUN_062872c0, no caller in any module (exported only because the class is). Retail copies
// member by member in declaration order and inlines the copies of its members: CSimple
// (FUN_062811b0), CEquipManager (0x26fb0: Owner, both lists node by node at 06287446 and
// 0628745a, m_DecayingCargoCount at 0628745f), the 13 costume dwords (06287485), CArchGroupManager
// (FUN_06280bd0: 062874ab..062874da) and the m_DockingPoints vector at its exact size
// (06287551..062875a0). The port calls the same copy constructors.
CEqObj::CEqObj(CEqObj const& other)
    : CSimple(other)
    , m_EquipManager(other.m_EquipManager)
    , m_VibeID(other.m_VibeID)
    , m_SpaceCostume(other.m_SpaceCostume)
    , m_VoiceID(other.m_VoiceID)
    , m_CloakPercent(other.m_CloakPercent)
    , m_ArchGroups(other.m_ArchGroups)
    , m_WeaponsOffline(other.m_WeaponsOffline)
    , m_DockingBaseID(other.m_DockingBaseID)
    , m_DockingPointBaseID(other.m_DockingPointBaseID)
    , m_Notify(other.m_Notify)
    , m_ExplosionDmgCached(other.m_ExplosionDmgCached)
    , m_ExplosionDmgRadius(other.m_ExplosionDmgRadius)
    , m_ExplosionDmgCenter(other.m_ExplosionDmgCenter)
    , m_DockingPoints(other.m_DockingPoints)
    , m_ControlExclusion(other.m_ControlExclusion)
    , m_BehaviorMgr(other.m_BehaviorMgr)
    , m_Power(other.m_Power)
    , m_MaxPower(other.m_MaxPower)
    , m_BehaviorIndex(other.m_BehaviorIndex)
{
}

CEqObj::~CEqObj()
{
    // FUN_062a9190
    PhySys::SetCollisionState(this, false);

    EquipTraverser trav;
    for (CEquip* item = m_EquipManager.Traverse(trav); item != nullptr; item = m_EquipManager.Traverse(trav))
        item->DisableController();   // CEquip vtable +0x50

    if (m_BehaviorMgr != nullptr)
    {
        delete m_BehaviorMgr;   // ~IBehaviorManager FUN_062d2530
        m_BehaviorMgr = nullptr;
    }

    m_EquipManager.Clear();
    m_ArchGroups.Clear();
}

void CEqObj::LoadEquipAndCargo(EquipDescVector const& items, bool clear)
{
    if (clear)
        ClearEquipAndCargo();

    EquipDesc* it = items.m_Begin;
    EquipDesc* end = items.m_End;
    for (; it != end; ++it)
        AddItem(*it);
}

void CEqObj::ClearEquipAndCargo()
{
    m_EquipManager.Clear();
}

bool CEqObj::AddItem(EquipDesc const& desc)
{
    if (desc.m_Equipped)
        return AddEquippedItem(desc);
    return AddCargoItem(desc);
}

bool CEqObj::AddEquippedItem(EquipDesc const& desc)
{
    // FUN_062a9700
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.m_ArchID);
    if (arch == nullptr)
    {
        // The object's archetype is read without a null test.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%X)\n",
              g_CEqObjSource, 0x127, m_Archetype->m_Nickname.GetString(), desc.m_ArchID);
        return false;
    }

    CEquip* const equip = AllocEquip(desc.m_ID, arch, desc.m_Mission);   // vtable +0x104
    if (equip == nullptr)
        return false;

    equip->SetHitPoints(desc.m_Health * arch->m_HitPts);
    if (!desc.IsInternal())
    {
        CExternalEquip* const ext = CExternalEquip::Cast(equip);
        if (ext != nullptr)
        {
            ext->Connect(desc.m_Hardpoint);                              // vtable +0x5c
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Object(%s) tried to connect internal type(%s) to "
                  "hardpoint(%s). Ignorable.",
                  g_CEqObjSource, 0x116, m_Archetype->m_Nickname.GetString(),
                  arch->m_Nickname.GetString(), desc.m_Hardpoint);
        }
    }
    m_EquipManager.AddNewEquipment(equip);
    return true;
}

bool CEqObj::AddCargoItem(EquipDesc const& desc)
{
    // FUN_062a9820
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.m_ArchID);
    if (arch == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%X)\n",
              g_CEqObjSource, 0x158, m_Archetype->m_Nickname.GetString(), desc.m_ArchID);
        return false;
    }

    // CECargo is 0x2c bytes; Init is vtable +0x5c.
    CECargo* const cargo = new CECargo(this, desc.m_ID, arch, desc.m_Mission);
    cargo->Init(desc.m_Health, (unsigned)desc.m_Count, desc.GetHardpoint());
    m_EquipManager.AddNewEquipment(cargo);
    return true;
}

bool CEqObj::SyncCargo(EquipDescList const& list)
{
    // FUN_062a9920. First pass: every existing cargo equip takes Count and HitPoints from the
    // List entry with its Id, or Count 0.
    EquipTraverser trav(EQUIP_TYPE_CARGO);
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        EquipDesc const* const desc = list.FindEquipmentItem(item->GetID());
        CECargo* const cargo = static_cast<CECargo*>(item);
        if (desc != nullptr)
        {
            cargo->SetCount((unsigned)desc->m_Count);
            item->SetHitPoints(item->GetMaxHitPoints() * desc->m_Health);
        }
        else
        {
            cargo->SetCount(0);
        }
        item = m_EquipManager.Traverse(trav);
    }

    // Second pass: a new CECargo for every non-equipped entry without an equip, as
    // add_cargo_item builds one.
    for (std::list<EquipDesc>::const_iterator it = list.m_Items.begin(); it != list.m_Items.end(); ++it)
    {
        EquipDesc const& desc = *it;
        if (desc.m_Equipped)
            continue;
        if (m_EquipManager.FindByID(desc.m_ID) != nullptr)
            continue;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.m_ArchID);
        // Retail (062a99f1) builds the CECargo on the lookup without a test; the port skips an
        // entry whose archetype is unknown, as add_cargo_item refuses one.
        if (arch == nullptr)
            continue;
        CECargo* const cargo = new CECargo(this, desc.m_ID, arch, desc.m_Mission);
        cargo->Init(desc.m_Health, (unsigned)desc.m_Count, desc.GetHardpoint());
        m_EquipManager.AddNewEquipment(cargo);
    }
    return true;
}

CEquip* CEqObj::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                            bool missionFlag)
{
    // FUN_062a9a90. No null test on Arch.
    int const classType = (int)arch->GetClassType();

    switch (classType)
    {
    case Archetype::A_CLASS_CARGO_POD:
        return new CECargoPod(this, equipID, static_cast<Archetype::CCargoPodArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_POWER:
        return new CEPower(this, equipID, static_cast<Archetype::CPowerArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        return new CEShieldGenerator(this, equipID, static_cast<Archetype::CShieldGeneratorArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_GUN:
        return new CEGun(this, equipID, static_cast<Archetype::CGunArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_MINE_DROPPER:
        return new CEMineDropper(this, equipID, static_cast<Archetype::CMineDropperArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        return new CECounterMeasureDropper(this, equipID, static_cast<Archetype::CCounterMeasureDropperArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_SCANNER:
        return new CEScanner(this, equipID, static_cast<Archetype::CScannerArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_LIGHT:
        return new CELightEquip(this, equipID, static_cast<Archetype::CLightArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_ATTACHED_FX:
        return new CEAttachedFX(this, equipID, static_cast<Archetype::CAttachedFXEquipArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_INTERNAL_FX:
        return new CEInternalFX(this, equipID, static_cast<Archetype::CInternalFXEquipArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_REPAIR_DROID:
        return new CERepairDroid(this, equipID, static_cast<Archetype::CRepairDroidArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_CLOAKING_DEVICE:
        return new CECloakingDevice(this, equipID, static_cast<Archetype::CCloakingDeviceArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_ARMOR:
        return new CEArmor(this, equipID, static_cast<Archetype::CArmorArchetype const*>(arch), missionFlag);
    default:
        break;
    }

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: alloc_equip: Archetype[%s] not supported/equippable!",
          g_CEqObjSource, 0x1cf, arch->m_Nickname.GetString());
    return nullptr;
}

void CEqObj::LinkShields()
{
    // FUN_062abbe0. Shield links at Archetype+0x68/+0x6c; no null test on Archetype.
    Archetype::CEqObjArchetype const* const eq = Eqobjarch();
    std::vector<Archetype::ShieldLink> const& links = eq->m_ShieldLinks;
    for (std::vector<Archetype::ShieldLink>::const_iterator linkIt = links.begin(); linkIt != links.end(); ++linkIt)
    {
        Archetype::ShieldLink const& link = *linkIt;
        CEShield* shield = nullptr;
        for (std::vector<CacheString>::const_iterator hpIt = link.generatorHps.begin();
             hpIt != link.generatorHps.end(); ++hpIt)
        {
            CEShieldGenerator* const gen = CEShieldGenerator::Cast(m_EquipManager.FindByHardpoint(*hpIt));
            if (gen == nullptr || gen->m_LinkedShield != nullptr)        // +0x4c
                continue;
            if (shield == nullptr)
            {
                Archetype::CEquipmentArchetype* const shieldArch = Archetype::GetEquipmentByName(link.shieldArch);
                if (shieldArch == nullptr)
                {
                    // The whole function returns.
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Failed to create shield(%s) on hardpoint(%s). "
                          "(Ignorable)",
                          g_CEqObjSource, 0x579, link.shieldArch.GetString(), link.hardpoint.m_Value);
                    return;
                }
                shield = new CEShield(this, link.equipID, static_cast<Archetype::CShieldArchetype const*>(shieldArch), false);
                shield->Connect(link.hardpoint.m_Value);
                m_EquipManager.AddNewEquipment(shield);
            }
            gen->LinkShield(shield);
        }
    }
}

void CEqObj::LoadArchGroups(std::list<CollisionGroupDesc> const& descs)
{
    // FUN_062a9420. Neither the archetype nor get_group_by_id's result is tested. CArchGroup is
    // 0x34 bytes; only an exact 0.0 health kills the group.
    Archetype::CEqObjArchetype* const eq = Eqobjarch();
    for (std::list<CollisionGroupDesc>::const_iterator it = descs.begin(); it != descs.end(); ++it)
    {
        Archetype::CollisionGroup const* const groupArch = eq->GetGroupByID(it->id);
        ArchGroup* const group = new ArchGroup(*groupArch, this);
        group->SetRelativeHealth(it->health);
        if (it->health == 0.0f)
            group->Kill(DamageEntry::SubObjFate::HEALTH_PROXY);
        m_ArchGroups.AddNewArchGroup(group);
    }
    m_ArchGroups.DestroyDeadGroups();
}

void CEqObj::ClearArchGroups()
{
    // FUN_062a94f0
    m_ArchGroups.Clear();
}

void CEqObj::GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const
{
    // FUN_062a9500
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = m_ArchGroups.Traverse(traverser); group != nullptr;
         group = m_ArchGroups.Traverse(traverser))
    {
        CollisionGroupDesc desc;
        group->GetCollisionGroupDesc(desc);
        outDescs.push_back(desc);
    }
}

void CEqObj::GetEquipDescList(EquipDescVector& outList) const
{
    // FUN_062a9f00. One descriptor is reused for every equip.
    EquipDesc desc;

    // Inlined VC6 reserve(size() + m_ExternalCount (+0xf0) + m_InternalCount (+0xfc)), to exactly
    // that many elements.
    unsigned const oldSize = (outList.m_Begin != nullptr) ? (unsigned)(outList.m_End - outList.m_Begin) : 0;
    unsigned const wanted = m_EquipManager.GetInternalCount() + m_EquipManager.GetExternalCount() + oldSize;
    unsigned const capacity = (outList.m_Begin != nullptr) ? (unsigned)(outList.m_Cap - outList.m_Begin) : 0;
    if (capacity < wanted)
    {
        int allocCount = (int)wanted;
        if (allocCount < 0) // the allocator's own clamp
            allocCount = 0;
        EquipDesc* const newBuf = (EquipDesc*)::operator new(allocCount * sizeof(EquipDesc));
        EquipDesc* dst = newBuf;
        for (EquipDesc const* src = outList.m_Begin; src != outList.m_End; ++src, ++dst)
            new (dst) EquipDesc(*src);
        ::operator delete(outList.m_Begin);
        outList.m_Cap = newBuf + wanted;
        outList.m_End = newBuf + ((outList.m_Begin != nullptr) ? (outList.m_End - outList.m_Begin) : 0);
        outList.m_Begin = newBuf;
    }

    // 062a9fce-062aa17d: default traverser over every equip; vt+0x28 GetEquipDesc(Desc) true
    // -> the inlined VC6 insert(end(), 1, Desc).
    EquipManager& mutableEquipManager = const_cast<EquipManager&>(m_EquipManager);
    EquipTraverser walk;
    for (CEquip const* eq = mutableEquipManager.Traverse(walk); eq != nullptr;
         eq = mutableEquipManager.Traverse(walk))
    {
        if (!eq->GetEquipDesc(desc))
            continue;
        if ((unsigned)(outList.m_Cap - outList.m_End) < 1)
        {
            // VC6 growth: size() + max(size(), 1).
            unsigned const size = (outList.m_Begin != nullptr) ? (unsigned)(outList.m_End - outList.m_Begin) : 0;
            unsigned const grown = size + (size > 1 ? size : 1);
            int allocCount = (int)grown;
            if (allocCount < 0)
                allocCount = 0;
            EquipDesc* const newBuf = (EquipDesc*)::operator new(allocCount * sizeof(EquipDesc));
            EquipDesc* dst = newBuf;
            for (EquipDesc const* src = outList.m_Begin; src != outList.m_End; ++src, ++dst)
                new (dst) EquipDesc(*src);
            new (dst) EquipDesc(desc);
            ::operator delete(outList.m_Begin);
            outList.m_Cap = newBuf + grown;
            outList.m_End = newBuf + (size + 1);
            outList.m_Begin = newBuf;
        }
        else
        {
            new (outList.m_End) EquipDesc(desc);
            ++outList.m_End;
        }
    }
}

void CEqObj::InitDockingPoints(unsigned int baseID)
{
    // FUN_062aadc0
    m_DockingPointBaseID = baseID;                                       // +0x164

    // The vector is not cleared: entries are appended. No null test on the archetype.
    Archetype::CEqObjArchetype const* const arch = Eqobjarch();
    m_DockingPoints.reserve(arch->m_DockingSpheres.size());

    // A non-empty animation name is started with IAnimation2 slot 9 PlayScript; an empty one
    // gives channel -1.
    for (std::vector<Archetype::CEqObjArchetype::DockingSphere>::const_iterator it = arch->m_DockingSpheres.begin();
         it != arch->m_DockingSpheres.end(); ++it)
    {
        Archetype::CEqObjArchetype::DockingSphere const& sphere = *it;
        int animChannel = -1;
        if (sphere.animName.c_str()[0] != '\0')
        {
            animChannel = DALib::g_Anim->PlayScript(AsOpaqueDword(arch->GetScriptIndex()),
                                                 this->m_EngineInstanceID,
                                                 sphere.animName.c_str(), nullptr, nullptr);
            if (animChannel == -1)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CEqObj.cpp",
                      0x359,
                      sphere.animName.c_str(),
                      this->m_Archetype->m_Nickname.GetString());
            }
        }

        DockAnimInfo entry;
        entry.active = false;
        entry.animChannel = animChannel;
        entry.lastDuration = 0.0f;
        entry.archPoint = &sphere;
        m_DockingPoints.push_back(entry);
    }
}

void CEqObj::Init(CreateParms const& parms)
{
    CSimple::Init(parms);

    m_VibeID = (int)parms.vibeID;
    m_SpaceCostume.m_PartIDs[0] = parms.spaceCostume.m_PartIDs[0];
    m_SpaceCostume.m_PartIDs[1] = parms.spaceCostume.m_PartIDs[1];
    m_SpaceCostume.m_PartIDs[2] = parms.spaceCostume.m_PartIDs[2];
    m_SpaceCostume.m_PartIDs[3] = parms.spaceCostume.m_PartIDs[3];

    // No Vibe::Alloc here; player/NPC Alloc is a separate Common helper.

    // Deviation: retail stores the count (+0x138) unclamped and copies without a bound; a count
    // of 9 or 10 rewrites +0x138 / +0x13c with the same values, anything larger copies the
    // creation parameters' containers over CEqObj fields. The port stops at the 8-entry array.
    m_SpaceCostume.m_AccessoryCount = parms.spaceCostume.m_AccessoryCount;
    int const accessoryCount = (int)m_SpaceCostume.m_AccessoryCount;
    for (int accessoryIndex = 0; accessoryIndex < accessoryCount && accessoryIndex < 8; ++accessoryIndex)
        m_SpaceCostume.m_AccessoryIDs[accessoryIndex] = parms.spaceCostume.m_AccessoryIDs[accessoryIndex];

    m_VoiceID = parms.voiceID;                          // Parms +0x98 -> +0x13c

    LoadArchGroups(parms.archGroupDescs);           // Parms +0xac

    LoadEquipAndCargo(parms.equipment, true);      // virtual +0xa4

    if (m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD_GEN) != nullptr)
        LinkShields();

    // m_MaxPower +0x19c, Power +0x198. No cast and no class test on the power equips.
    m_MaxPower = 0.0f;
    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    for (CEquip* powerEquip = m_EquipManager.Traverse(powerWalk); powerEquip != nullptr;
         powerEquip = m_EquipManager.Traverse(powerWalk))
    {
        float const add = powerEquip->IsDestroyed()
                              ? 0.0f
                              : static_cast<Archetype::CPowerArchetype const*>(powerEquip->EquipArch())->m_Capacity;
        m_MaxPower = add + m_MaxPower;
    }
    m_Power = m_MaxPower;
}

CEqObj::DockAnimInfo::DockAnimInfo()
{
    // FUN_06287270. Padding bytes +1..+3 untouched.
    active = false;
    animChannel = -1;
    lastDuration = 0.0f;
    archPoint = nullptr;
}

bool CEqObj::IsTargetable() const
{
    // FUN_06287240. m_CloakPercent (+0x140) NaN counts as targetable.
    if ((m_SimpleFlags & SIMPLE_FLAG_TARGETABLE) == 0)
        return false;
    return !(m_CloakPercent >= 1.0f);
}

Archetype::CEqObjArchetype* CEqObj::Eqobjarch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CEqObjArchetype*>(m_Archetype);
}

bool CEqObj::IsDamagedObjAttached(CacheString const& name) const
{
    // FUN_062a9590. The set at +0xbc, keyed by the Value pointer.
    return m_AttachedDamageObjs.find(name) != m_AttachedDamageObjs.end();
}

void CEqObj::AttachingDamagedObj(CacheString const& name)
{
    // FUN_062a95f0
    m_AttachedDamageObjs.insert(name);
}

unsigned CEqObj::GetName() const
{
    // FUN_062aa420. The Vibe name (VibeId +0x104), not an archetype lookup; returns the first
    // FmtStr's mad-lib id. Same call as CShip::get_pilot_name.
    FmtStr nameFmtA;
    FmtStr nameFmtB;
    wchar_t const* wideName = nullptr;
    Reputation::Vibe::GetName(m_VibeID, nameFmtA, nameFmtB, wideName);
    return nameFmtA.m_MadLibID;
}

float CEqObj::GetCloakPercentage() const
{
    return m_CloakPercent;
}

int CEqObj::IsCloaked() const
{
    // m_CloakPercent is a 0..1 fade fraction; 1.0 is fully cloaked (same threshold as
    // CELauncher::get_fire_error).
    return (m_CloakPercent >= 1.0f) ? 1 : 0;
}

float CEqObj::AttitudeTowards(CEqObj const* other) const
{
    // FUN_062aa640. No null test on Other; 0.0f when the reputation call fails.
    float attitude = 0.0f;
    int const result = Reputation::Vibe::AttitudeTowards(m_VibeID, other->m_VibeID, attitude);
    if (result != 0)
        return 0.0f;
    return attitude;
}

void CEqObj::AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                          float& outReverse) const
{
    // FUN_062aa600. No null test on Other; both outputs are zeroed only when the call fails.
    int const result = Reputation::Vibe::AttitudeTowardsSymmetrical(
        m_VibeID, other->m_VibeID, outAtt, outReverse);
    if (result != 0)
    {
        outAtt = 0.0f;
        outReverse = 0.0f;
    }
}

void CEqObj::Disconnect(IObjRW* watcher)
{
    // FUN_062aa3d0. Deletes the behavior manager (+0x194) when its +0xF0 watcher holds Watcher.
    if (m_BehaviorMgr == nullptr)
        return;
    if (m_BehaviorMgr->OwnerObject() != watcher)
        return;
    delete m_BehaviorMgr;
    m_BehaviorMgr = nullptr;
}

void CEqObj::UnmakePhysical()
{
    // FUN_062aa2f0. The shield walk stops at the first non-shield.
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->DestroyIntruderChecker();
    }
    CSimple::UnmakePhysical();
}

void CEqObj::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    // FUN_062aa360
    CObject::RemakePhysical(parms, radius);
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->AttachIntruderChecker();
    }
}

int CEqObj::Update(float dt, unsigned flags)
{
    // FUN_062aa520
    CObject::Update(dt, flags);

    // Unordered health does not count as destroyed.
    bool weaponsOfflineDestroyed = false;
    if (m_WeaponsOffline != 0)
    {
        double const relHealth = CSimple::GetRelativeHealth();
        weaponsOfflineDestroyed = (relHealth <= 0.0);
    }

    // Mask 0xff3efffc. Update is vtable +0x24.
    EquipTraverser trav((int)~(EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_CARGO |
                                EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE));
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        item->Update(dt, flags);
        item = m_EquipManager.Traverse(trav);
    }

    // FUN_062d2b10. Retail brackets it with two calls to 062a8920, a bare RET.
    if (m_BehaviorMgr != nullptr && !weaponsOfflineDestroyed && (flags & NO_BEHAVIOR) == 0 &&
        (m_ControlExclusion & 1) == 0)
    {
        m_BehaviorMgr->UpdateBehaviorTick(dt);
    }

    UpdateDockingAnimations(dt);
    return 0;
}

ObjActivateResult CEqObj::Activate(bool on, unsigned dockIndex)
{
    // FUN_062ab130. Retail bounds DockIndex against the archetype's docking spheres
    // (Archetype+0x84), not against m_DockingPoints (+0x184), which init_docking_points builds
    // 1:1 from them.
    if (dockIndex == 0xffffffff)
        return OBJ_ACTIVATE_FAILED;
    Archetype::CEqObjArchetype const* arch = Eqobjarch();
    if (dockIndex >= arch->m_DockingSpheres.size())
        return OBJ_ACTIVATE_FAILED;
    bool wasOn = m_DockingPoints[dockIndex].active;
    m_DockingPoints[dockIndex].active = on;
    return (on == wasOn) ? OBJ_ACTIVATE_NO_CHANGE : OBJ_ACTIVATE_CHANGED;
}

bool CEqObj::GetActivateState(std::vector<bool>& outStates)
{
    // FUN_062ab190. Appends every docking point's bActive; true if any is active. Retail
    // inlines vector<bool>'s push_back.
    bool anyActive = false;
    for (DockAnimInfo const& entry : m_DockingPoints)
    {
        bool active = entry.active;
        outStates.push_back(active);
        if (active)
            anyActive = true;
    }
    return anyActive;
}

bool CEqObj::GetSubObjVelocity(unsigned short subObjID, Vector& out) const
{
    // FUN_062ab330. Out is the object's own velocity (vtable +0x54) on every path; a
    // sub-object's velocity replaces it only on success.
    out = GetVelocity();
    Vector local;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        CExternalEquip const* external = CExternalEquip::Cast(eq);
        if (external == nullptr)
            return false;
        if (!external->GetVelocity(local))                       // vtable +0x6c
            return false;
    }
    else
    {
        if (!SubObjectID::IsArchGroupID(subObjID))
            return false;
        ArchGroup* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
        if (group == nullptr)
            return false;
        if (!group->GetVelocity(local))
            return false;
    }
    out = local;
    return true;
}

bool CEqObj::GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const
{
    // FUN_062ab3f0. CExternalEquip::GetCenterOfMass is vtable +0x70. Out is left untouched on
    // every failure path.
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        CExternalEquip* external = CExternalEquip::Cast(const_cast<CEquip*>(eq));
        if (external == nullptr)
            return false;
        Vector local{ 0.0f, 0.0f, 0.0f };
        if (!external->GetCenterOfMass(local))
            return false;
        out = local;
        return true;
    }
    if (!SubObjectID::IsArchGroupID(subObjID))
        return false;

    ArchGroup* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
    if (group == nullptr)
        return false;
    Vector local{ 0.0f, 0.0f, 0.0f };
    if (!group->GetCenterOfMass(local))
        return false;
    out = local;
    return true;
}

bool CEqObj::GetSubObjMaxHitPts(unsigned short subObjID, float& out) const
{
    // FUN_062ab820
    out = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        out = eq->GetMaxHitPoints();
        return true;
    }
    if (!SubObjectID::IsArchGroupID(subObjID))
        return false;

    ArchGroup* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
    if (group == nullptr)
        return false;
    out = (float)group->GetMaxHitPoints();
    return true;
}

bool CEqObj::GetSubObjRelativeHealth(unsigned short subObjID, float& out) const
{
    // FUN_062ab8a0
    out = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        out = (float)eq->GetRelativeHealth();
        return true;
    }
    if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
        if (group == nullptr)
            return false;
        out = (float)group->GetRelativeHealth();
        return true;
    }
    if (subObjID == 1)
    {
        out = (float)CSimple::GetRelativeHealth();
        return true;
    }
    return false;
}

long CEqObj::SubObjIDToInst(unsigned short subObjID) const
{
    // FUN_062ab990
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return -1;
        CAttachedEquip* const attached = CAttachedEquip::Cast(const_cast<CEquip*>(eq));
        if (attached == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CEqObjSource, 0x4ee,
                  "Tried to get inst for non-attached equipment.");
            return -1;
        }
        // vtable +0x84 (slot 0639c6a0)
        return attached->GetRootIndex();
    }
    if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
        if (group == nullptr)
            return -1;
        return group->GetRootIndex();
    }
    if (subObjID == 1)
        return m_EngineInstanceID;
    return -1;
}

IBehaviorManager* CEqObj::CreateBehaviorInterface(IObjRW* owner, int graphID)
{
    // FUN_062ac240. operator_new(0x1cc) + ctor FUN_062d2220 when +0x194 is null; then
    // FUN_062d2830(m_ObjectDB +0xAC) and set_state_graph on both paths.
    if (m_BehaviorMgr == nullptr)
        m_BehaviorMgr = new IBehaviorManager(owner);
    m_BehaviorMgr->ConnectObjectDB(m_ObjectDB);
    m_BehaviorMgr->SetStateGraph(graphID, false);
    return m_BehaviorMgr;
}

void CEqObj::EnableControllers()
{
    // FUN_062aa250. Retail calls vtable +0x4c (EnableController) on every equip. The port's
    // CEquip declaration order differs from retail's vtable, so the named virtual is called.
    EquipTraverser trav; // all types
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->EnableController();
}

void CEqObj::DisableControllers()
{
    // FUN_062aa2a0. Retail vtable +0x50; see enable_controllers.
    EquipTraverser trav;
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->DisableController();
}

bool CEqObj::LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const
{
    // FUN_062aa980 (traced from the listing). HardpointIndex selects one of the archetype's
    // docking spheres (Archetype+0x88/+0x8c, 0x10-byte stride, name at +4; no null test on the
    // archetype); an invalid index takes the fallback below.
    Archetype::CEqObjArchetype* arch = Eqobjarch();
    if (hardpointIndex != -1 && (unsigned)hardpointIndex < (unsigned)arch->m_DockingSpheres.size())
    {
        char const* hpName = arch->m_DockingSpheres[(unsigned)hardpointIndex].hardpointName.c_str();
        HardpointPosition(this->m_EngineInstanceID, hpName, &outPos, &outOrient);

        // A quaternion about column 1 of the hardpoint orientation by A = DAT_0639e2d8 (float
        // pi/2 as a double). The scale is rounded to float for FUN_06288830 (Vector * float).
        // No zero-length test.
        double const SPREAD_ANGLE = 1.5707963705062866;
        Vector const col1{ outOrient.e[0][1], outOrient.e[1][1], outOrient.e[2][1] };
        float const w = X87CosF(SPREAD_ANGLE);
        double const len = sqrt(((double)col1.z * col1.z + (double)col1.x * col1.x) + (double)col1.y * col1.y);
        float const scale = (float)(X87Sin(SPREAD_ANGLE) / len);
        Quaternion const quat{ w, scale * col1.x, scale * col1.y, scale * col1.z };

        // QuaternionToMatrix +0x54, MulMatrix +0x20; no null test on the engine.
        CI3DMathEngine* math = Acquire3DMathEngine();
        Matrix spreadMatrix;
        math->QuaternionToMatrix(spreadMatrix, quat);
        Matrix product;
        math->MulMatrix(product, spreadMatrix, outOrient);
        outOrient = product;
        return true;
    }

    // Fallback: the object's own pose, rows 0 and 2 rotated by A = DAT_0639e2d0 (float pi as a
    // double); each element is rounded once.
    outPos = this->m_WorldPosition;
    outOrient = this->m_Orientation;

    double const FALLBACK_ANGLE = 3.1415927410125732;
    double const cosA = X87Cos(FALLBACK_ANGLE);
    double const sinA = X87Sin(FALLBACK_ANGLE);
    for (int col = 0; col < 3; ++col)
    {
        double const row0 = outOrient.e[0][col];
        double const row2 = outOrient.e[2][col];
        outOrient.e[0][col] = (float)(sinA * row2 + row0 * cosA);
        outOrient.e[2][col] = (float)(cosA * row2 - row0 * sinA);
    }
    return false;
}

bool CEqObj::GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // FUN_062abd50. The sphere is cached in object space on first use; the centre is
    // transformed by the current pose (this+8 as a Transform) on every call.
    if (!m_ExplosionDmgCached)
    {
        m_ExplosionDmgCached = true;
        ComputeExplosionDmgBoundingSphere(m_ExplosionDmgRadius, m_ExplosionDmgCenter);
    }
    outRadius = m_ExplosionDmgRadius;

    // Math engine slot +0x28, never null-tested.
    Vector world;
    Acquire3DMathEngine()->TransformXform(world, GetTransform(), m_ExplosionDmgCenter);
    outCenter = world;
    return true;
}

void CEqObj::ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // FUN_062abde0. Same scheme as CArchGroup::GetBoundingSphere, over the root group's
    // instances. Gathered in world space; only the final centre goes back to object space.
    // No null tests (DALib::g_Engine, the math engine).

    CI3DMathEngine* const math = Acquire3DMathEngine();     // DAT_063fc2e4 cache
    Transform const& xform = GetTransform();   // this+0x08
    const InstanceIndex instance = m_EngineInstanceID;

    // IEngine +0x88 extent; the AABB starts as the root sphere.
    float rootRadius;
    Vector rootLocal;
    DALib::g_Engine->GetInstanceExtent(instance, 1, &rootRadius, &rootLocal);
    Vector rootWorld;
    math->TransformXform(rootWorld, xform, rootLocal);
    float minX = rootWorld.x - rootRadius;
    float maxX = rootWorld.x + rootRadius;
    float minY = rootWorld.y - rootRadius;
    float maxY = rootWorld.y + rootRadius;
    float minZ = rootWorld.z - rootRadius;
    float maxZ = rootWorld.z + rootRadius;

    // Every related instance (IEngine +0xd8) in the root group. Bounds fold on the unrounded
    // value; equal or NaN replaces. Each child's world centre and extent is kept.
    std::vector<Geometry::Sphere> children;
    for (long child = DALib::g_Engine->GetRelatedInstance(instance, 0, INVALID_INSTANCE_INDEX);
         child != -1;
         child = DALib::g_Engine->GetRelatedInstance(instance, 0, child))
    {
        if (InstToSubobjID(child) != SUBOBJ_ID_ROOT)
            continue;

        float childRadius;
        Vector childLocal;
        DALib::g_Engine->GetInstanceExtent(child, 1, &childRadius, &childLocal);
        Transform const& childXform =
            *DALib::g_Engine->GetInstanceTransform(child);
        Geometry::Sphere sphere;
        math->TransformXform(sphere.center, childXform, childLocal);
        sphere.radius = childRadius;
        children.push_back(sphere);

        double const lowX = (double)(sphere.center.x) - sphere.radius;
        if (!(minX < lowX))
            minX = (float)(lowX);
        double const highX = (double)(sphere.center.x) + sphere.radius;
        if (!(maxX > highX))
            maxX = (float)(highX);
        double const lowY = (double)(sphere.center.y) - sphere.radius;
        if (!(minY < lowY))
            minY = (float)(lowY);
        double const highY = (double)(sphere.center.y) + sphere.radius;
        if (!(maxY > highY))
            maxY = (float)(highY);
        double const lowZ = (double)(sphere.center.z) - sphere.radius;
        if (!(minZ < lowZ))
            minZ = (float)(lowZ);
        double const highZ = (double)(sphere.center.z) + sphere.radius;
        if (!(maxZ > highZ))
            maxZ = (float)(highZ);
    }

    // The x and y sums stay unrounded, the z sum is rounded first.
    double const sumX = (double)(maxX) + minX;
    double const sumY = (double)(maxY) + minY;
    float const sumZ = (float)((double)(maxZ) + minZ);
    outCenter.x = (float)(sumX * 0.5f);
    outCenter.y = (float)(sumY * 0.5f);
    outCenter.z = (float)((double)(sumZ) * 0.5f);

    // Widest span: wx unrounded, wy and wz rounded; NaN takes the right-hand value.
    double const widthX = (double)(maxX) - minX;
    float const widthY = (float)((double)(maxY) - minY);
    float const widthZ = (float)((double)(maxZ) - minZ);
    double const bestXY = (widthX > widthY) ? widthX : (double)(widthY);
    double const widest = (bestXY > widthZ) ? bestXY : (double)(widthZ);
    double const half = widest * 0.5f;
    outRadius = (float)(half);

    // Grow to cover the root sphere, then every child sphere.
    {
        double const dx = (double)(outCenter.x) - rootWorld.x;
        double const dy = (double)(outCenter.y) - rootWorld.y;
        double const dz = (double)(outCenter.z) - rootWorld.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + rootRadius;
        if (reach > half)
            outRadius = (float)(reach);
    }

    for (std::vector<Geometry::Sphere>::const_iterator it = children.begin(); it != children.end(); ++it)
    {
        double const dx = (double)(it->center.x) - outCenter.x;
        double const dy = (double)(it->center.y) - outCenter.y;
        double const dz = (double)(it->center.z) - outCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + it->radius;
        if (reach > outRadius)
            outRadius = (float)(reach);
    }

    // InverseTransform (+0x3c) back to object space.
    Vector localCenter;
    math->InverseTransform(localCenter, xform, outCenter);
    outCenter = localCenter;
}

IBehaviorManager* CEqObj::GetBehaviorInterface()
{
    // FUN_062ac230
    return m_BehaviorMgr;
}

void CEqObj::SetControlExclusion(unsigned int flags)
{
    // FUN_062ac2e0
    m_ControlExclusion = flags;
}

bool CEqObj::IsControlExcluded(unsigned int flags) const
{
    return (m_ControlExclusion & flags) != 0;
}

unsigned CEqObj::GetBase() const
{
    return m_DockingBaseID;
}

bool CEqObj::IsBase() const
{
    // FUN_06287670 (+0x160)
    return m_DockingBaseID != 0;
}

unsigned int const& CEqObj::GetDockTarget() const
{
    return m_DockingPointBaseID;
}

bool CEqObj::IsDock() const
{
    // FUN_06287680 (+0x164)
    return m_DockingPointBaseID != 0;
}

float CEqObj::GetPower() const
{
    return m_Power;
}

// FUN_062876c0
void CEqObj::SetPower(float newPower)
{
    m_Power = newPower;
}

float CEqObj::GetMaxPower() const
{
    return m_MaxPower;
}

float CEqObj::GetPowerRatio() const
{
    // FUN_062876e0
    if (m_MaxPower <= 0.0f)
        return 0.0f;
    return m_Power / m_MaxPower;
}

int CEqObj::GetVibe() const
{
    return m_VibeID;
}

int CEqObj::EnumerateSubObjs() const
{
    // FUN_062aba80. Reads +0x158 (m_ArchGroups.Count), +0xfc (m_InternalCount), +0xf0
    // (m_ExternalCount).
    return (int)m_ArchGroups.Size() + (int)m_EquipManager.GetInternalCount() + (int)m_EquipManager.GetExternalCount();
}

unsigned CEqObj::GetBaseName() const
{
    // FUN_062ab100. The base's strid_name (IBase slot 2), not its nickname id; no null test on
    // get_base.
    if ((m_DockingBaseID & 0x3fffffff) == 0)
        return 0;
    return (unsigned)Universe::GetBase(m_DockingBaseID)->GetStridName();
}

float CEqObj::GetTotalHitPts() const
{
    // FUN_062ab4c0. Own hit points + the attached equipment but the shield + living arch groups.
    float total = GetHitPts();

    EquipManager& mutableEquipManager = const_cast<EquipManager&>(m_EquipManager);
    EquipTraverser trav(ATTACHED_NO_SHIELD_MASK);
    for (CEquip const* eq = mutableEquipManager.Traverse(trav); eq != nullptr; eq = mutableEquipManager.Traverse(trav))
        total += eq->GetHitPoints();

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
            total += group->GetHitPoints();
    }
    return total;
}

float CEqObj::GetTotalMaxHitPts() const
{
    // FUN_062ab570
    float total = GetMaxHitPts();

    EquipManager& mutableEquipManager = const_cast<EquipManager&>(m_EquipManager);
    EquipTraverser trav(ATTACHED_NO_SHIELD_MASK);
    for (CEquip const* eq = mutableEquipManager.Traverse(trav); eq != nullptr; eq = mutableEquipManager.Traverse(trav))
        total += eq->GetMaxHitPoints();

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
            total = (float)(total + group->GetMaxHitPoints());
    }
    return total;
}

float CEqObj::GetTotalRelativeHealth() const
{
    // FUN_062ab620. A NaN Max still divides; the quotient is returned in ST0.
    float hit = GetHitPts();
    float maximum = GetMaxHitPts();

    EquipManager& mutableEquipManager = const_cast<EquipManager&>(m_EquipManager);
    EquipTraverser trav(ATTACHED_NO_SHIELD_MASK);
    for (CEquip const* eq = mutableEquipManager.Traverse(trav); eq != nullptr; eq = mutableEquipManager.Traverse(trav))
    {
        hit += eq->GetHitPoints();
        maximum += eq->GetMaxHitPoints();
    }

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
        {
            hit += group->GetHitPoints();
            maximum = (float)(maximum + group->GetMaxHitPoints());
        }
    }
    if (maximum < 0.0f || maximum == 0.0f)
        return 0.0f;
    return hit / maximum;
}

bool CEqObj::GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const
{
    // FUN_062ab720
    outHitPts = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq != nullptr)
        {
            outHitPts = eq->GetHitPoints();
            return true;
        }
    }
    else if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup const* group = const_cast<ArchGroupManager&>(m_ArchGroups).FindByID(subObjID);
        if (group != nullptr)
        {
            outHitPts = group->GetHitPoints();
            return true;
        }
    }
    return false;
}

bool CEqObj::SetSubObjHitPts(unsigned short subObjID, float hitPts)
{
    // FUN_062ab7a0
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip* eq = m_EquipManager.FindByID(subObjID);
        if (eq != nullptr)
        {
            eq->SetHitPoints(hitPts);
            return true;
        }
    }
    else if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup* group = m_ArchGroups.FindByID(subObjID);
        if (group != nullptr)
        {
            group->SetHitPoints(hitPts);
            return true;
        }
    }
    return false;
}

unsigned short CEqObj::InstToSubobjID(long instance) const
{
    // FUN_062ab940. Falls back to 1 (the root) when no equip or group claims the instance.
    if (instance == m_EngineInstanceID)
        return 1;

    unsigned short subObjID = m_EquipManager.InstToSubObjID(instance);
    if (subObjID != 0)
        return subObjID;
    subObjID = m_ArchGroups.InstToSubObjID(instance);
    if (subObjID != 0)
        return subObjID;
    return 1;
}

void CEqObj::FlushAnimations()
{
    // FUN_062aad30. DestroyScript (IAnimation2 slot 10), not StopPlayback as in
    // CShip::flush_animations. No null test on DALib::g_Anim. The vector keeps its capacity.
    for (std::vector<DockAnimInfo>::iterator it = m_DockingPoints.begin(); it != m_DockingPoints.end(); ++it)
    {
        if (it->animChannel != -1)
        {
            AnimDB::Rem(it->animChannel);
            DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(it->animChannel));
        }
    }
    m_DockingPoints.clear();
}

void CEqObj::UpdateDockingAnimations(float dt)
{
    // FUN_062aab50. Dt is never read. Anim slot 0x40 (GetStoredDuration) and slot 0x14 (see the
    // note in CShip::open_bay). No null test on DALib::g_Anim.
    (void)dt;

    for (std::vector<DockAnimInfo>::iterator it = m_DockingPoints.begin(); it != m_DockingPoints.end(); ++it)
    {
        DockAnimInfo& entry = *it;
        if (entry.animChannel == -1)
            continue;

        float const duration = DALib::g_Anim->GetStoredDuration(entry.animChannel);
        float const position = DALib::g_Anim->GetScriptDuration(reinterpret_cast<void*>(entry.animChannel));

        if (entry.active)
        {
            // NaN skips. notify is vtable +0xc8.
            if (duration < position)
            {
                if (duration == 0.0f)
                {
                    unsigned char flag = 1;
                    Notify(INotify::DOCK_ANIM_ENDED, &flag);
                    DALib::g_Anim->EvalPlayback(entry.animChannel, 0, 0.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                              AsOpaqueDword(1.0f), nullptr);
                    AnimDB::Add(entry.animChannel);
                }
                else if (duration <= entry.lastDuration)
                {
                    DALib::g_Anim->EvalPlayback(entry.animChannel, 0, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                              AsOpaqueDword(1.0f), nullptr);
                }
            }
        }
        else if (duration > 0.0f)
        {
            if (duration >= position)
            {
                unsigned char flag = 0;
                Notify(INotify::DOCK_ANIM_ENDED, &flag);
                DALib::g_Anim->EvalPlayback(entry.animChannel, 1, -1.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                          AsOpaqueDword(1.0f), nullptr);
                AnimDB::Add(entry.animChannel);
            }
            else if (duration >= entry.lastDuration)
            {
                DALib::g_Anim->EvalPlayback(entry.animChannel, 1, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                          AsOpaqueDword(1.0f), nullptr);
            }
        }

        entry.lastDuration = duration;
    }
}

void CEqObj::DestroyEquipment(DamageList const& damage, bool param2)
{
    // FUN_062abaa0
    for (DamageEntry const& entry : damage.m_Entries)
    {
        if (entry.m_Fate == DamageEntry::SubObjFate::NONE)
            continue;

        if (SubObjectID::IsEquipID(entry.m_SubObjID))
        {
            CEquip* equip = m_EquipManager.FindByID(entry.m_SubObjID);
            if (equip == nullptr)
                continue;

            // Cause 0x14. Event 4 for cargo, else 3, with the SubObjId as the context.
            if (damage.m_Cause == DamageCause::LOOT_DECAY)
                Notify((equip->GetType() == EQUIP_TYPE_CARGO ? INotify::CARGO_EXPIRED : INotify::EQUIP_EXPIRED), (void*)(unsigned)entry.m_SubObjID);


            CAttachedEquip* attached = CAttachedEquip::Cast(equip);
            if (attached != nullptr)
            {
                if (entry.m_Fate == DamageEntry::SubObjFate::SEPARATED && !param2)
                {
                    attached->SetFate(DamageEntry::SubObjFate::HEALTH_PROXY);
                    equip->Destroy();
                    continue;
                }
                attached->SetFate(entry.m_Fate);
            }
            equip->Destroy();
        }
        else if (SubObjectID::IsArchGroupID(entry.m_SubObjID))
        {
            // vtable +0x1c; empty in the base CEquip (see NotifyArchGroupDestroyed).
            EquipTraverser walk;
            CEquip* item = m_EquipManager.Traverse(walk);
            while (item != nullptr)
            {
                item->NotifyArchGroupDestroyed(entry.m_SubObjID);
                item = m_EquipManager.Traverse(walk);
            }
        }
    }
}

void CEqObj::DestroySubObjs(DamageList const& list, bool param2)
{
    // FUN_062aba50
    DestroyEquipment(list, param2);
    m_ArchGroups.DestroyGroups(list, param2);
}

// FUN_062aa190 (the IObjDB overload).
void CEqObj::Connect(IObjDB* objDB)
{
    CSimple::Connect(objDB);
    // Tail jump to FUN_062d2830 on the behavior manager.
    if (m_BehaviorMgr != nullptr)
        m_BehaviorMgr->ConnectObjectDB(m_ObjectDB);
}

// FUN_062aa1c0 (the IObjDB overload).
void CEqObj::Disconnect(IObjDB* objDB)
{
    if (m_ObjectDB == nullptr || m_ObjectDB != objDB)
        return;

    if (m_BehaviorMgr != nullptr)
        m_BehaviorMgr->ConnectObjectDB(nullptr);
    CSimple::Disconnect(objDB);

    // The first scanner's scan and cargo results are emptied (storage kept). Retail uses
    // the FindFirst result without a type re-check.
    CEquip* eq = const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    if (eq != nullptr)
    {
        CEScanner* const scanner = static_cast<CEScanner*>(eq);
        scanner->m_Scans.Reset();
        scanner->m_CargoVecEnd = scanner->m_CargoVecBegin;
    }
}

// FUN_062a92a0
void CEqObj::Connect(INotify* notifyParam)
{
    m_Notify = notifyParam;
}

void CEqObj::Disconnect(INotify* notifyParam)
{
    m_Notify = nullptr;
}

void CEqObj::Notify(INotify::Event eventParam, void* context)
{
    // FUN_062a92c0. INotify slot 0, as in CEquip::Notify but with a single listener.
    if (m_Notify != nullptr)
        m_Notify->Notify(eventParam, context);
}
