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
#include "Common/AnimDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Math/X87Trig.h"
#include "Common/FLIDMaker.h"

#include <cmath>
#include <list>
#include <new>      // placement new (GetEquipDescList)
#include <string.h>

// Helpers local to this file.
namespace
{
    const char g_CEqObjSource[] = "E:\\FL\\Scratch\\Source\\Common\\CEqObj.cpp";

    // CAttachedEquip's family without EQUIP_TYPE_SHIELD, the walk mask of the GetTotal*
    // family.
    const int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                      EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                      EQUIP_TYPE_CLOAK;
    static_assert(ATTACHED_NO_SHIELD_MASK == 0x1ee0, "the 0x1ee0 traverser mask");

    // File-local shorthand for FLIDMaker::ID_VALUE_MASK, the value bits of an id.
    constexpr unsigned ID_VALUE_MASK = FLIDMaker::ID_VALUE_MASK;
} // namespace

// Retail: 0x062a9010
CEqObj::CEqObj(Class objectClass)

    : CSimple(objectClass)
{
    m_EquipManager.Init(this);
    m_VibeID = -1;
    // The accessory ids are left unwritten, as in the original.
    m_SpaceCostume.PartIDs[0] = 0;
    m_SpaceCostume.PartIDs[1] = 0;
    m_SpaceCostume.PartIDs[2] = 0;
    m_SpaceCostume.PartIDs[3] = 0;
    m_SpaceCostume.AccessoryCount = 0;
    VoiceID = 0;
    m_CloakPercent = 0.0f;
    m_ArchGroups.Init(this);
    m_WeaponsOffline = 0;
    m_DockingBaseID = 0;
    m_DockingPointBaseID = 0;
    // Only the client connects an INotify listener (Server.dll never calls connect), so a
    // server-side CEqObj keeps it null and Notify() is a no-op.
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
    BehaviorIndex = -1;
}

// No caller in any module (exported only because the class is). Copies member by member in
// declaration order; m_DockingPoints is copied at its exact size.
// Retail: 0x062872c0
CEqObj::CEqObj(CEqObj const& other)
    : CSimple(other)
    , m_EquipManager(other.m_EquipManager)
    , m_VibeID(other.m_VibeID)
    , m_SpaceCostume(other.m_SpaceCostume)
    , VoiceID(other.VoiceID)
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
    , BehaviorIndex(other.BehaviorIndex)
{
}

// Retail: 0x062a9190
CEqObj::~CEqObj()
{
    PhySys::SetCollisionState(this, false);

    EquipTraverser trav;
    for (CEquip* item = m_EquipManager.Traverse(trav); item != nullptr; item = m_EquipManager.Traverse(trav))
        item->DisableController();

    if (m_BehaviorMgr != nullptr)
    {
        delete m_BehaviorMgr;
        m_BehaviorMgr = nullptr;
    }

    m_EquipManager.Clear();
    m_ArchGroups.Clear();
}

// Retail: 0x062a9690
void CEqObj::LoadEquipAndCargo(EquipDescVector const& items, bool clear)
{
    if (clear)
        ClearEquipAndCargo();

    EquipDesc* it = items.begin();
    EquipDesc* end = items.End;
    for (; it != end; ++it)
        AddItem(*it);
}

// Retail: 0x062a96d0
void CEqObj::ClearEquipAndCargo()
{
    m_EquipManager.Clear();
}

// Retail: 0x062a96e0
bool CEqObj::AddItem(EquipDesc const& desc)
{
    if (desc.Equipped)
        return AddEquippedItem(desc);
    return AddCargoItem(desc);
}

// Retail: 0x062a9700
bool CEqObj::AddEquippedItem(EquipDesc const& desc)
{
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
    {
        // The object's archetype is read without a null test.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%X)\n",
              g_CEqObjSource, 0x127, GetArchetype()->Nickname.GetString(), desc.ArchID);
        return false;
    }

    CEquip* const equip = AllocEquip(desc.ID, arch, desc.Mission);
    if (equip == nullptr)
        return false;

    equip->SetHitPoints(desc.Health * arch->HitPts);
    if (!desc.IsInternal())
    {
        CExternalEquip* const ext = CExternalEquip::Cast(equip);
        if (ext != nullptr)
        {
            ext->Connect(desc.Hardpoint.Value);
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Object(%s) tried to connect internal type(%s) to "
                  "hardpoint(%s). Ignorable.",
                  g_CEqObjSource, 0x116, GetArchetype()->Nickname.GetString(),
                  arch->Nickname.GetString(), desc.Hardpoint.Value);
        }
    }
    m_EquipManager.AddNewEquipment(equip);
    return true;
}

// Retail: 0x062a9820
bool CEqObj::AddCargoItem(EquipDesc const& desc)
{
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%X)\n",
              g_CEqObjSource, 0x158, GetArchetype()->Nickname.GetString(), desc.ArchID);
        return false;
    }

    CECargo* const cargo = new CECargo(this, desc.ID, arch, desc.Mission);
    cargo->Init(desc.Health, (unsigned)desc.Count, desc.GetHardpoint());
    m_EquipManager.AddNewEquipment(cargo);
    return true;
}

// Retail: 0x062a9920
bool CEqObj::SyncCargo(EquipDescList const& list)
{
    // First pass: every existing cargo equip takes its count and hit points from the list
    // entry with its ID, or count 0.
    EquipTraverser trav(EQUIP_TYPE_CARGO);
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        EquipDesc const* const desc = list.FindEquipmentItem(item->GetID());
        CECargo* const cargo = static_cast<CECargo*>(item);
        if (desc != nullptr)
        {
            cargo->SetCount((unsigned)desc->Count);
            item->SetHitPoints(item->GetMaxHitPoints() * desc->Health);
        }
        else
        {
            cargo->SetCount(0);
        }
        item = m_EquipManager.Traverse(trav);
    }

    // Second pass: a new CECargo for every non-equipped entry without an equip, as
    // AddCargoItem builds one.
    for (std::list<EquipDesc>::const_iterator it = list.begin(); it != list.end(); ++it)
    {
        EquipDesc const& desc = *it;
        if (desc.Equipped)
            continue;
        if (m_EquipManager.FindByID(desc.ID) != nullptr)
            continue;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
        // The original builds the CECargo on the lookup without a test; here an entry whose
        // archetype is unknown is skipped, as AddCargoItem refuses one.
        if (arch == nullptr)
            continue;
        CECargo* const cargo = new CECargo(this, desc.ID, arch, desc.Mission);
        cargo->Init(desc.Health, (unsigned)desc.Count, desc.GetHardpoint());
        m_EquipManager.AddNewEquipment(cargo);
    }
    return true;
}

// Retail: 0x062a9a90
CEquip* CEqObj::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                            bool missionFlag)
{
    // No null test on arch.
    int const classType = (int)arch->GetClassType();

    // A gun or dropper whose projectile archetype does not exist is not created; the item is
    // left out.
    if (classType == Archetype::A_CLASS_GUN || classType == Archetype::A_CLASS_MINE_DROPPER ||
        classType == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
    {
        Archetype::CLauncherArchetype const* const launcherArch =
            static_cast<Archetype::CLauncherArchetype const*>(arch);
        if (Archetype::GetEquipment(launcherArch->ProjectileArchetype.ID) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Object(%s): launcher %s names projectile %s, which does not "
                  "exist; the launcher is left out\n",
                  g_CEqObjSource, __LINE__, GetArchetype()->Nickname.GetString(),
                  arch->Nickname.GetString(), launcherArch->ProjectileArchetype.GetString());
            return nullptr;
        }
    }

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
          g_CEqObjSource, 0x1cf, arch->Nickname.GetString());
    return nullptr;
}

// Retail: 0x062abbe0
void CEqObj::LinkShields()
{
    // No null test on the archetype.
    Archetype::CEqObjArchetype const* const eq = Eqobjarch();
    std::vector<Archetype::ShieldLink> const& links = eq->ShieldLinks;
    for (std::vector<Archetype::ShieldLink>::const_iterator linkIt = links.begin(); linkIt != links.end(); ++linkIt)
    {
        Archetype::ShieldLink const& link = *linkIt;
        CEShield* shield = nullptr;
        for (std::vector<CacheString>::const_iterator hpIt = link.GeneratorHps.begin();
             hpIt != link.GeneratorHps.end(); ++hpIt)
        {
            CEShieldGenerator* const gen = CEShieldGenerator::Cast(m_EquipManager.FindByHardpoint(*hpIt));
            if (gen == nullptr || gen->GetLinkedShield() != nullptr)
                continue;
            if (shield == nullptr)
            {
                Archetype::CEquipmentArchetype* const shieldArch = Archetype::GetEquipmentByName(link.ShieldArch);
                if (shieldArch == nullptr)
                {
                    // The whole function returns.
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Failed to create shield(%s) on hardpoint(%s). "
                          "(Ignorable)",
                          g_CEqObjSource, 0x579, link.ShieldArch.GetString(), link.Hardpoint.Value);
                    return;
                }
                shield = new CEShield(this, link.EquipID, static_cast<Archetype::CShieldArchetype const*>(shieldArch), false);
                shield->Connect(link.Hardpoint.Value);
                m_EquipManager.AddNewEquipment(shield);
            }
            gen->LinkShield(shield);
        }
    }
}

// Retail: 0x062a9420
void CEqObj::LoadArchGroups(std::list<CollisionGroupDesc> const& descs)
{
    // The archetype is not tested. Only an exact 0.0 health kills the group.
    Archetype::CEqObjArchetype* const eq = Eqobjarch();
    for (std::list<CollisionGroupDesc>::const_iterator it = descs.begin(); it != descs.end(); ++it)
    {
        Archetype::CollisionGroup const* const groupArch = eq->GetGroupByID(it->ID);
        // A description from another set of data (a server whose ship has other collision
        // groups) names a group the archetype does not have; it is left out.
        if (groupArch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Object 0x%08x: archetype 0x%08x has no collision group %u; "
                  "the group is left out\n",
                  g_CEqObjSource, __LINE__, GetID(), eq->GetID(), (unsigned int)it->ID);
            continue;
        }
        ArchGroup* const group = new ArchGroup(*groupArch, this);
        group->SetRelativeHealth(it->Health);
        if (it->Health == 0.0f)
            group->Kill(DamageEntry::SubObjFate::DISAPPEAR);
        m_ArchGroups.AddNewArchGroup(group);
    }
    m_ArchGroups.DestroyDeadGroups();
}

// Retail: 0x062a94f0
void CEqObj::ClearArchGroups()
{
    m_ArchGroups.Clear();
}

// Retail: 0x062a9500
void CEqObj::GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const
{
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = m_ArchGroups.Traverse(traverser); group != nullptr;
         group = m_ArchGroups.Traverse(traverser))
    {
        CollisionGroupDesc desc;
        group->GetCollisionGroupDesc(desc);
        outDescs.push_back(desc);
    }
}

// Retail: 0x062a9f00
void CEqObj::GetEquipDescList(EquipDescVector& outList) const
{
    // One descriptor is reused for every equip.
    EquipDesc desc;

    // VC6's reserve(size() + external count + internal count) written out, to exactly that
    // many elements.
    unsigned const oldSize = (outList.begin() != nullptr) ? (unsigned)(outList.End - outList.begin()) : 0;
    unsigned const wanted = m_EquipManager.GetInternalCount() + m_EquipManager.GetExternalCount() + oldSize;
    unsigned const capacity = (outList.begin() != nullptr) ? (unsigned)(outList.Cap - outList.begin()) : 0;
    if (capacity < wanted)
    {
        int allocCount = (int)wanted;
        if (allocCount < 0) // the allocator's own clamp
            allocCount = 0;
        EquipDesc* const newBuf = (EquipDesc*)::operator new(allocCount * sizeof(EquipDesc));
        EquipDesc* dst = newBuf;
        for (EquipDesc const* src = outList.begin(); src != outList.End; ++src, ++dst)
            new (dst) EquipDesc(*src);
        ::operator delete(outList.begin());
        outList.Cap = newBuf + wanted;
        outList.End = newBuf + ((outList.begin() != nullptr) ? (outList.End - outList.begin()) : 0);
        outList.Begin = newBuf;
    }

    // Default traverser over every equip; each equip whose GetEquipDesc(desc) returns true
    // goes through VC6's insert(end(), 1, desc), written out.
    EquipManager& mutableEquipManager = const_cast<EquipManager&>(m_EquipManager);
    EquipTraverser walk;
    for (CEquip const* eq = mutableEquipManager.Traverse(walk); eq != nullptr;
         eq = mutableEquipManager.Traverse(walk))
    {
        if (!eq->GetEquipDesc(desc))
            continue;
        if ((unsigned)(outList.Cap - outList.End) < 1)
        {
            // VC6 growth: size() + max(size(), 1).
            unsigned const size = (outList.begin() != nullptr) ? (unsigned)(outList.End - outList.begin()) : 0;
            unsigned const grown = size + (size > 1 ? size : 1);
            int allocCount = (int)grown;
            if (allocCount < 0)
                allocCount = 0;
            EquipDesc* const newBuf = (EquipDesc*)::operator new(allocCount * sizeof(EquipDesc));
            EquipDesc* dst = newBuf;
            for (EquipDesc const* src = outList.begin(); src != outList.End; ++src, ++dst)
                new (dst) EquipDesc(*src);
            new (dst) EquipDesc(desc);
            ::operator delete(outList.begin());
            outList.Cap = newBuf + grown;
            outList.End = newBuf + (size + 1);
            outList.Begin = newBuf;
        }
        else
        {
            new (outList.End) EquipDesc(desc);
            ++outList.End;
        }
    }
}

// Retail: 0x062aadc0
void CEqObj::InitDockingPoints(unsigned int baseID)
{
    m_DockingPointBaseID = baseID;

    // The vector is not cleared: entries are appended. No null test on the archetype.
    Archetype::CEqObjArchetype const* const arch = Eqobjarch();
    m_DockingPoints.reserve(arch->DockingSpheres.size());

    // A non-empty animation name is started with PlayScript; an empty one gives channel -1.
    for (std::vector<Archetype::CEqObjArchetype::DockingSphere>::const_iterator it = arch->DockingSpheres.begin();
         it != arch->DockingSpheres.end(); ++it)
    {
        Archetype::CEqObjArchetype::DockingSphere const& sphere = *it;
        int animChannel = -1;
        if (sphere.AnimName.c_str()[0] != '\0')
        {
            animChannel = DALib::g_Anim->PlayScript(AsOpaqueDword(arch->GetScriptIndex()),
                                                 this->m_EngineInstanceID,
                                                 sphere.AnimName.c_str(), nullptr, nullptr);
            if (animChannel == -1)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CEqObj.cpp",
                      0x359,
                      sphere.AnimName.c_str(),
                      this->GetArchetype()->Nickname.GetString());
            }
        }

        DockAnimInfo entry;
        entry.Active = false;
        entry.AnimChannel = animChannel;
        entry.LastDuration = 0.0f;
        entry.ArchPoint = &sphere;
        m_DockingPoints.push_back(entry);
    }
}

// Retail: 0x062a92e0
void CEqObj::Init(CreateParms const& parms)
{
    CSimple::Init(parms);

    m_VibeID = (int)parms.VibeID;
    m_SpaceCostume.PartIDs[0] = parms.SpaceCostume.PartIDs[0];
    m_SpaceCostume.PartIDs[1] = parms.SpaceCostume.PartIDs[1];
    m_SpaceCostume.PartIDs[2] = parms.SpaceCostume.PartIDs[2];
    m_SpaceCostume.PartIDs[3] = parms.SpaceCostume.PartIDs[3];

    // No Vibe::Alloc here; player/NPC Alloc is a separate Common helper.

    // The original stores the count unclamped and copies without a bound, so a count above 8
    // writes past the accessory array over the following members; here the copy stops at the
    // 8-entry array.
    m_SpaceCostume.AccessoryCount = parms.SpaceCostume.AccessoryCount;
    int const accessoryCount = (int)m_SpaceCostume.AccessoryCount;
    for (int accessoryIndex = 0; accessoryIndex < accessoryCount && accessoryIndex < 8; ++accessoryIndex)
        m_SpaceCostume.AccessoryIDs[accessoryIndex] = parms.SpaceCostume.AccessoryIDs[accessoryIndex];

    VoiceID = parms.VoiceID;

    LoadArchGroups(parms.ArchGroupDescs);

    LoadEquipAndCargo(parms.Equipment, true);

    if (m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD_GEN) != nullptr)
        LinkShields();

    // No cast and no class test on the power equips.
    m_MaxPower = 0.0f;
    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    for (CEquip* powerEquip = m_EquipManager.Traverse(powerWalk); powerEquip != nullptr;
         powerEquip = m_EquipManager.Traverse(powerWalk))
    {
        float const add = powerEquip->IsDestroyed()
                              ? 0.0f
                              : static_cast<Archetype::CPowerArchetype const*>(powerEquip->EquipArch())->Capacity;
        m_MaxPower = add + m_MaxPower;
    }
    m_Power = m_MaxPower;
}

// Retail: 0x06287270
CEqObj::DockAnimInfo::DockAnimInfo()
{
    Active = false;
    AnimChannel = -1;
    LastDuration = 0.0f;
    ArchPoint = nullptr;
}

// Retail: 0x06287240
bool CEqObj::IsTargetable() const
{
    // A NaN m_CloakPercent counts as targetable.
    if ((GetSimpleFlags() & SIMPLE_FLAG_TARGETABLE) == 0)
        return false;
    return !(m_CloakPercent >= 1.0f);
}

// Retail: 0x06262d50
Archetype::CEqObjArchetype* CEqObj::Eqobjarch() const
{
    return static_cast<Archetype::CEqObjArchetype*>(GetArchetype());
}

// Retail: 0x062a9590
bool CEqObj::IsDamagedObjAttached(CacheString const& name) const
{
    // The set is keyed by the Value pointer.
    return m_AttachedDamageObjs.find(name) != m_AttachedDamageObjs.end();
}

// Retail: 0x062a95f0
void CEqObj::AttachingDamagedObj(CacheString const& name)
{
    m_AttachedDamageObjs.insert(name);
}

// Retail: 0x062aa420
unsigned CEqObj::GetName() const
{
    // The Vibe name of m_VibeID; returns the first FmtStr's mad-lib id. Same call as
    // CShip::GetPilotName.
    FmtStr nameFmtA;
    FmtStr nameFmtB;
    wchar_t const* wideName = nullptr;
    Reputation::Vibe::GetName(m_VibeID, nameFmtA, nameFmtB, wideName);
    return nameFmtA.GetMadLibID();
}

// Retail: 0x06287230
float CEqObj::GetCloakPercentage() const
{
    return m_CloakPercent;
}

// Retail: 0x06287210
int CEqObj::IsCloaked() const
{
    // m_CloakPercent is a 0..1 fade fraction; 1.0 is fully cloaked (same threshold as
    // CELauncher::CanFire).
    return (m_CloakPercent >= 1.0f) ? 1 : 0;
}

// Retail: 0x062aa640
float CEqObj::AttitudeTowards(CEqObj const* other) const
{
    // No null test on other; 0.0f when the reputation call fails.
    float attitude = 0.0f;
    int const result = Reputation::Vibe::AttitudeTowards(m_VibeID, other->m_VibeID, attitude);
    if (result != 0)
        return 0.0f;
    return attitude;
}

// Retail: 0x062aa600
void CEqObj::AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                          float& outReverse) const
{
    // No null test on other; both outputs are zeroed only when the call fails.
    int const result = Reputation::Vibe::AttitudeTowardsSymmetrical(
        m_VibeID, other->m_VibeID, outAtt, outReverse);
    if (result != 0)
    {
        outAtt = 0.0f;
        outReverse = 0.0f;
    }
}

// Retail: 0x062aa3d0
void CEqObj::Disconnect(IObjRW* watcher)
{
    // Deletes the behavior manager when its owner object is watcher.
    if (m_BehaviorMgr == nullptr)
        return;
    if (m_BehaviorMgr->OwnerObject() != watcher)
        return;
    delete m_BehaviorMgr;
    m_BehaviorMgr = nullptr;
}

// Retail: 0x062aa2f0
void CEqObj::UnmakePhysical()
{
    // The shield walk stops at the first non-shield.
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->DestroyIntruderChecker();
    }
    CSimple::UnmakePhysical();
}

// Retail: 0x062aa360
void CEqObj::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    CObject::RemakePhysical(parms, radius);
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->AttachIntruderChecker();
    }
}

// Retail: 0x062aa520
int CEqObj::Update(float dt, unsigned flags)
{
    CObject::Update(dt, flags);

    // Unordered health does not count as destroyed.
    bool weaponsOfflineDestroyed = false;
    if (m_WeaponsOffline != 0)
    {
        double const relHealth = CSimple::GetRelativeHealth();
        weaponsOfflineDestroyed = (relHealth <= 0.0);
    }

    // Every equip type but lights, attached and internal effects, cargo and trade lanes.
    EquipTraverser trav((int)~(EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_CARGO |
                                EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE));
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        item->Update(dt, flags);
        item = m_EquipManager.Traverse(trav);
    }

    // The original brackets the tick with two calls to an empty function.
    if (m_BehaviorMgr != nullptr && !weaponsOfflineDestroyed && (flags & NO_BEHAVIOR) == 0 &&
        (m_ControlExclusion & 1) == 0)
    {
        m_BehaviorMgr->UpdateBehaviorTick(dt);
    }

    UpdateDockingAnimations(dt);
    return 0;
}

// Retail: 0x062ab130
ObjActivateResult CEqObj::Activate(bool on, unsigned dockIndex)
{
    // dockIndex is bounded by the archetype's docking spheres, from which InitDockingPoints
    // builds m_DockingPoints 1:1.
    if (dockIndex == 0xffffffff)
        return OBJ_ACTIVATE_FAILED;
    Archetype::CEqObjArchetype const* arch = Eqobjarch();
    if (dockIndex >= arch->DockingSpheres.size())
        return OBJ_ACTIVATE_FAILED;
    bool wasOn = m_DockingPoints[dockIndex].Active;
    m_DockingPoints[dockIndex].Active = on;
    return (on == wasOn) ? OBJ_ACTIVATE_NO_CHANGE : OBJ_ACTIVATE_CHANGED;
}

// Retail: 0x062ab190
bool CEqObj::GetActivateState(std::vector<bool>& outStates)
{
    // Appends every docking point's Active; true if any is active.
    bool anyActive = false;
    for (DockAnimInfo const& entry : m_DockingPoints)
    {
        bool active = entry.Active;
        outStates.push_back(active);
        if (active)
            anyActive = true;
    }
    return anyActive;
}

// Retail: 0x062ab330
bool CEqObj::GetSubObjVelocity(unsigned short subObjID, Vector& out) const
{
    // out is the object's own velocity on every path; a sub-object's velocity replaces it
    // only on success.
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
        if (!external->GetVelocity(local))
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

// Retail: 0x062ab3f0
bool CEqObj::GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const
{
    // out is left untouched on every failure path.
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

// Retail: 0x062ab820
bool CEqObj::GetSubObjMaxHitPts(unsigned short subObjID, float& out) const
{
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

// Retail: 0x062ab8a0
bool CEqObj::GetSubObjRelativeHealth(unsigned short subObjID, float& out) const
{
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

// Retail: 0x062ab990
long CEqObj::SubObjIDToInst(unsigned short subObjID) const
{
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

// Retail: 0x062ac240
IBehaviorManager* CEqObj::CreateBehaviorInterface(IObjRW* owner, int graphID)
{
    if (m_BehaviorMgr == nullptr)
        m_BehaviorMgr = new IBehaviorManager(owner);
    m_BehaviorMgr->ConnectObjectDB(GetObjectDatabase());
    m_BehaviorMgr->SetStateGraph(graphID, false);
    return m_BehaviorMgr;
}

// Retail: 0x062aa250
void CEqObj::EnableControllers()
{
    EquipTraverser trav; // all types
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->EnableController();
}

// Retail: 0x062aa2a0
void CEqObj::DisableControllers()
{
    EquipTraverser trav;
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->DisableController();
}

// Retail: 0x062aa980
bool CEqObj::LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const
{
    // hardpointIndex selects one of the archetype's docking spheres (no null test on the
    // archetype); an invalid index, or a hardpoint the model does not have, takes the fallback
    // below.
    Archetype::CEqObjArchetype* arch = Eqobjarch();
    if (hardpointIndex != -1 && (unsigned)hardpointIndex < (unsigned)arch->DockingSpheres.size())
    {
        char const* hpName = arch->DockingSpheres[(unsigned)hardpointIndex].HardpointName.c_str();
        if (HardpointPosition(this->m_EngineInstanceID, hpName, &outPos, &outOrient))
        {
            // A quaternion about column 1 of the hardpoint orientation by SPREAD_ANGLE (float
            // pi/2 held in a double). The scale is rounded to float for the Vector * float
            // product. No zero-length test.
            double const SPREAD_ANGLE = 1.5707963705062866;
            Vector const col1{ outOrient.e[0][1], outOrient.e[1][1], outOrient.e[2][1] };
            float const w = X87CosF(SPREAD_ANGLE);
            double const len = sqrt(((double)col1.z * col1.z + (double)col1.x * col1.x) + (double)col1.y * col1.y);
            float const scale = (float)(X87Sin(SPREAD_ANGLE) / len);
            Quaternion const quat{ w, scale * col1.x, scale * col1.y, scale * col1.z };

            // No null test on the math engine.
            CI3DMathEngine* math = Acquire3DMathEngine();
            Matrix spreadMatrix;
            math->QuaternionToMatrix(spreadMatrix, quat);
            Matrix product;
            math->MulMatrix(product, spreadMatrix, outOrient);
            outOrient = product;
            return true;
        }

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object 0x%08x: docking_sphere %d of archetype 0x%08x names "
              "hardpoint %s, which its model does not have; the launch uses the object's own "
              "position\n",
              g_CEqObjSource, __LINE__, GetID(), hardpointIndex, arch->GetID(), hpName);
    }

    // Fallback: the object's own pose, rows 0 and 2 rotated by FALLBACK_ANGLE (float pi held
    // in a double); each element is rounded once.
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

// Retail: 0x062abd50
bool CEqObj::GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // The sphere is cached in object space on first use; the centre is transformed by the
    // current pose (GetTransform()) on every call.
    if (!m_ExplosionDmgCached)
    {
        m_ExplosionDmgCached = true;
        ComputeExplosionDmgBoundingSphere(m_ExplosionDmgRadius, m_ExplosionDmgCenter);
    }
    outRadius = m_ExplosionDmgRadius;

    // The math engine is never null-tested.
    Vector world;
    Acquire3DMathEngine()->TransformXform(world, GetTransform(), m_ExplosionDmgCenter);
    outCenter = world;
    return true;
}

// Retail: 0x062abde0
void CEqObj::ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    // Same scheme as ArchGroup::GetBoundingSphere, over the root group's instances.
    // Gathered in world space; only the final centre goes back to object space.
    // No null tests (DALib::g_Engine, the math engine).

    CI3DMathEngine* const math = Acquire3DMathEngine();
    Transform const& xform = GetTransform();
    const InstanceIndex instance = m_EngineInstanceID;

    // The AABB starts as the root sphere's extent.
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

    // Every related instance in the root group. Bounds fold on the unrounded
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

    // InverseTransform back to object space.
    Vector localCenter;
    math->InverseTransform(localCenter, xform, outCenter);
    outCenter = localCenter;
}

// Retail: 0x062ac230
IBehaviorManager* CEqObj::GetBehaviorInterface()
{
    return m_BehaviorMgr;
}

// Retail: 0x062ac2e0
void CEqObj::SetControlExclusion(unsigned int flags)
{
    m_ControlExclusion = flags;
}

// Retail: 0x062ac2f0
bool CEqObj::IsControlExcluded(unsigned int flags) const
{
    return (m_ControlExclusion & flags) != 0;
}

// Retail: 0x06287690
unsigned CEqObj::GetBase() const
{
    return m_DockingBaseID;
}

// Retail: 0x06287670
bool CEqObj::IsBase() const
{
    return m_DockingBaseID != 0;
}

// Retail: 0x062876a0
unsigned int const& CEqObj::GetDockTarget() const
{
    return m_DockingPointBaseID;
}

// Retail: 0x06287680
bool CEqObj::IsDock() const
{
    return m_DockingPointBaseID != 0;
}

// Retail: 0x062876b0
float CEqObj::GetPower() const
{
    return m_Power;
}

// Retail: 0x062876c0
void CEqObj::SetPower(float newPower)
{
    m_Power = newPower;
}

// Retail: 0x062876d0
float CEqObj::GetMaxPower() const
{
    return m_MaxPower;
}

// Retail: 0x062876e0
float CEqObj::GetPowerRatio() const
{
    if (m_MaxPower <= 0.0f)
        return 0.0f;
    return m_Power / m_MaxPower;
}

// Retail: 0x06287710
int CEqObj::GetVibe() const
{
    return m_VibeID;
}

// Retail: 0x062aba80
int CEqObj::EnumerateSubObjs() const
{
    return (int)m_ArchGroups.Size() + (int)m_EquipManager.GetInternalCount() + (int)m_EquipManager.GetExternalCount();
}

// Retail: 0x062ab100
unsigned CEqObj::GetBaseName() const
{
    // The base's name string id; no null test on GetBase.
    if ((m_DockingBaseID & ID_VALUE_MASK) == 0)
        return 0;
    return (unsigned)Universe::GetBase(m_DockingBaseID)->GetStridName();
}

// Retail: 0x062ab4c0
float CEqObj::GetTotalHitPts() const
{
    // Own hit points + the attached equipment but the shield + living arch groups.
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

// Retail: 0x062ab570
float CEqObj::GetTotalMaxHitPts() const
{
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

// Retail: 0x062ab620
float CEqObj::GetTotalRelativeHealth() const
{
    // A NaN maximum still divides.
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

// Retail: 0x062ab720
bool CEqObj::GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const
{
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

// Retail: 0x062ab7a0
bool CEqObj::SetSubObjHitPts(unsigned short subObjID, float hitPts)
{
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

// Retail: 0x062ab940
unsigned short CEqObj::InstToSubobjID(long instance) const
{
    // Falls back to 1 (the root) when no equip or group claims the instance.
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

// Retail: 0x062aad30
void CEqObj::FlushAnimations()
{
    // DestroyScript here, where CShip::FlushAnimations uses StopPlayback. No null test on
    // DALib::g_Anim. The vector keeps its capacity.
    for (std::vector<DockAnimInfo>::iterator it = m_DockingPoints.begin(); it != m_DockingPoints.end(); ++it)
    {
        if (it->AnimChannel != -1)
        {
            AnimDB::Rem(it->AnimChannel);
            DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(it->AnimChannel));
        }
    }
    m_DockingPoints.clear();
}

// Retail: 0x062aab50
void CEqObj::UpdateDockingAnimations(float dt)
{
    // dt is never read. For GetScriptDuration see the note in CShip::OpenBay. No null test on
    // DALib::g_Anim.
    (void)dt;

    for (std::vector<DockAnimInfo>::iterator it = m_DockingPoints.begin(); it != m_DockingPoints.end(); ++it)
    {
        DockAnimInfo& entry = *it;
        if (entry.AnimChannel == -1)
            continue;

        float const duration = DALib::g_Anim->GetStoredDuration(entry.AnimChannel);
        float const position = DALib::g_Anim->GetScriptDuration(reinterpret_cast<void*>(entry.AnimChannel));

        if (entry.Active)
        {
            // NaN skips.
            if (duration < position)
            {
                if (duration == 0.0f)
                {
                    unsigned char flag = 1;
                    Notify(INotify::DOCK_ANIM_ENDED, &flag);
                    DALib::g_Anim->EvalPlayback(entry.AnimChannel, 0, 0.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                              AsOpaqueDword(1.0f), nullptr);
                    AnimDB::Add(entry.AnimChannel);
                }
                else if (duration <= entry.LastDuration)
                {
                    DALib::g_Anim->EvalPlayback(entry.AnimChannel, 0, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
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
                DALib::g_Anim->EvalPlayback(entry.AnimChannel, 1, -1.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                          AsOpaqueDword(1.0f), nullptr);
                AnimDB::Add(entry.AnimChannel);
            }
            else if (duration >= entry.LastDuration)
            {
                DALib::g_Anim->EvalPlayback(entry.AnimChannel, 1, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                                          AsOpaqueDword(1.0f), nullptr);
            }
        }

        entry.LastDuration = duration;
    }
}

// Retail: 0x062abaa0
void CEqObj::DestroyEquipment(DamageList const& damage, bool allowSeparation)
{
    for (DamageEntry const& entry : damage.Entries)
    {
        if (entry.Fate == DamageEntry::SubObjFate::NONE)
            continue;

        if (SubObjectID::IsEquipID(entry.SubObjID))
        {
            CEquip* equip = m_EquipManager.FindByID(entry.SubObjID);
            if (equip == nullptr)
                continue;

            // CARGO_EXPIRED for cargo, else EQUIP_EXPIRED, with the sub-object id as the context.
            if (damage.Cause == DamageCause::LOOT_DECAY)
                Notify((equip->GetType() == EQUIP_TYPE_CARGO ? INotify::CARGO_EXPIRED : INotify::EQUIP_EXPIRED), (void*)(unsigned)entry.SubObjID);


            CAttachedEquip* attached = CAttachedEquip::Cast(equip);
            if (attached != nullptr)
            {
                if (entry.Fate == DamageEntry::SubObjFate::SEPARATED && !allowSeparation)
                {
                    attached->SetFate(DamageEntry::SubObjFate::DISAPPEAR);
                    equip->Destroy();
                    continue;
                }
                attached->SetFate(entry.Fate);
            }
            equip->Destroy();
        }
        else if (SubObjectID::IsArchGroupID(entry.SubObjID))
        {
            // Empty in the base CEquip (see NotifyArchGroupDestroyed).
            EquipTraverser walk;
            CEquip* item = m_EquipManager.Traverse(walk);
            while (item != nullptr)
            {
                item->NotifyArchGroupDestroyed(entry.SubObjID);
                item = m_EquipManager.Traverse(walk);
            }
        }
    }
}

// Retail: 0x062aba50
void CEqObj::DestroySubObjs(DamageList const& list, bool allowSeparation)
{
    DestroyEquipment(list, allowSeparation);
    m_ArchGroups.DestroyGroups(list, allowSeparation);
}

// The IObjDB overload.
// Retail: 0x062aa190
void CEqObj::Connect(IObjDB* objDB)
{
    CSimple::Connect(objDB);
    if (m_BehaviorMgr != nullptr)
        m_BehaviorMgr->ConnectObjectDB(GetObjectDatabase());
}

// The IObjDB overload.
// Retail: 0x062aa1c0
void CEqObj::Disconnect(IObjDB* objDB)
{
    if (GetObjectDatabase() == nullptr || GetObjectDatabase() != objDB)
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
        scanner->EmptyResults();
    }
}

// Retail: 0x062a92a0
void CEqObj::Connect(INotify* notifyParam)
{
    m_Notify = notifyParam;
}

void CEqObj::Disconnect(INotify* notifyParam)
{
    m_Notify = nullptr;
}

// Retail: 0x062a92c0
void CEqObj::Notify(INotify::Event eventParam, void* context)
{
    // As CEquip::Notify, but with a single listener.
    if (m_Notify != nullptr)
        m_Notify->Notify(eventParam, context);
}
