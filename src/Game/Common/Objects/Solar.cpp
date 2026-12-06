// CSolar: the solar object (station, planet, gate and other fixed objects of a system).
//
// init builds it from its archetype, ReadObj reads an [Object] section of a system INI, and
// update and activate handle its visit state and activation.
//
// Retail: Common.dll, Common\CSolar.cpp.

#include "Common/Object.h"
#include "Common/Solar.h"
#include "Common/UtilityEquip.h"
#include "ObjectInternal.h" // CmnCobject::GetObjectDBSystemID

#include "Common/Loadout.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "Common/AnimDB.h"  // AnimDB::Add/Rem (AnimDB.cpp)
#include "Common/Universe.h"
#include "Common/CmnMisc.h"    // SinglePlayer()

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h" // CI3DMathEngine::TransformMatrix (get_angular_velocity)

#include <list>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;

IDString const& CSolar::GetLoadout() const
{
    // FUN_0629ad10 (+0x1b0)
    return m_Loadout;
}

// FUN_062b7320. ContinualAnims (+0x1cc) default-constructs.
CSolar::CSolar(Class objectClass)
    : CEqObj(objectClass), m_Destructible(false), m_Dynamic(false), m_AtmosphereRange(0.0f),
      m_DestSystem(0), m_GateAnimDirection(0), m_GateAnimState(4), m_GateAnimTimer(0.0f),
      m_PrevRing(0), m_NextRing(0), m_TradelaneSpaceNameID(0), m_VisitValue(0)
{
    // Nickname +0x1a4, Loadout +0x1b0, m_DestGate +0x1b8, m_ParentNickname +0x1e8. m_GateAnim
    // starts at -1.
    m_Nickname.Clear();
    m_Loadout.Clear();
    m_DestGate.Clear();
    m_ParentNickname.Clear();
}

// FUN_0629a860. No callers (exported only). Retail has the CEqObj copy constructor inlined
// here; the port calls it. m_GateAnim's handle is copied raw, as in retail.
CSolar::CSolar(CSolar const& other)
    : CEqObj(other), m_Nickname(other.m_Nickname), m_Destructible(other.m_Destructible),
      m_Dynamic(other.m_Dynamic),
      m_AtmosphereRange(other.m_AtmosphereRange), m_Loadout(other.m_Loadout), m_DestSystem(other.m_DestSystem),
      m_DestGate(other.m_DestGate), m_GateAnimDirection(other.m_GateAnimDirection),
      m_GateAnim(other.m_GateAnim), m_GateAnimState(other.m_GateAnimState),
      m_GateAnimTimer(other.m_GateAnimTimer), m_ContinualAnims(other.m_ContinualAnims),
      m_PrevRing(other.m_PrevRing), m_NextRing(other.m_NextRing),
      m_TradelaneSpaceNameID(other.m_TradelaneSpaceNameID), m_VisitValue(other.m_VisitValue),
      m_ParentNickname(other.m_ParentNickname)
{
}

// FUN_062b7420: flush_animations inlined and the vibe release; the AnimScriptRef member
// destructors then stop and destroy the scripts.
CSolar::~CSolar()
{
    for (std::list<AnimScriptRef>::const_iterator it = m_ContinualAnims.begin();
         it != m_ContinualAnims.end(); ++it)
    {
        if (it->m_Index != -1)
            AnimDB::Rem(it->m_Index);
    }
    AnimDB::Rem(m_GateAnim.m_Index);
    CEqObj::FlushAnimations();

    // Waypoints (m_TypeBits & 0x200) own their vibe (+0x104).
    if ((m_TypeBits & OBJ_WAYPOINT) != 0)
    {
        int const vibe = (int)GetVibe();
        Reputation::Vibe::Free(vibe);
    }
}

void CSolar::Init(CreateParms const& parms)
{
    // FUN_062b7560. The solar fields live in CreateParms +0xb8..+0xe8.
    CEqObj::Init(parms);

    m_Nickname.m_ID = parms.nicknameSrc.m_ID;

    m_Destructible = parms.destructible != 0;
    m_Dynamic = parms.dynamic != 0;

    // Static solars start with weapons offline outside single-player.
    if (!SinglePlayer() && !m_Dynamic)
        m_WeaponsOffline = true;

    m_DestSystem = parms.destSystem;
    m_DestGate.m_ID = parms.destGateID;
    m_PrevRing = parms.prevRing;
    m_NextRing = parms.nextRing;
    m_TradelaneSpaceNameID = parms.tradelaneSpaceNameID;
    m_AtmosphereRange = parms.atmosphereRange;
    m_VisitValue = parms.visitValue;
    m_ParentNickname.m_ID = parms.parentNicknameID;

    // The gate's open animation (Archetype::Solar +0xa0; only its first char is tested).
    if (m_DestSystem != 0)
    {
        Archetype::CSolarArchetype* const solarArch = static_cast<Archetype::CSolarArchetype*>(GetArchetype());
        char const* const openAnimName = solarArch->m_OpenAnim.m_Value;
        if (openAnimName[0] != '\0')
        {
            m_GateAnim.m_Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                                     this->m_EngineInstanceID,
                                                     openAnimName, nullptr, nullptr);
            if (m_GateAnim.m_Index == -1)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0xe3, openAnimName,
                      GetArchetype()->m_Nickname.GetString());
            }
        }
    }

    m_DockingBaseID = parms.dockingBaseID;                           // +0x160

    unsigned const dockWithBaseID = parms.dockWithBaseID;
    m_DockingPointBaseID = dockWithBaseID;                           // +0x164

    // Diagnostic only.
    if ((m_TypeBits & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                     OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0 &&
        (m_TypeBits & OBJ_PLANET) == 0 &&
        (dockWithBaseID & 0x3fffffff) == 0 && (m_DestSystem & 0x3fffffff) == 0)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s is dockable, but doesn't have a valid base or system to go to ",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x6d,
              parms.nicknameSrc.GetString());
    }

    if ((m_TypeBits & (OBJ_SUN | OBJ_TRADELANE_RING)) != 0)
        m_VisitValue = 1;

    InitDockingPoints(dockWithBaseID);

    // Parms +0xe4 list.
    for (std::list<char const*>::const_iterator it = parms.continualAnims.begin();
         it != parms.continualAnims.end(); ++it)
        InitContinualAnim(*it);

    CSimple::UpdateZones(0.0f, 0);
}

void CSolar::InitContinualAnim(char const* animName)
{
    // FUN_062b7d90. A -1 entry is pushed at the front and then filled.
    {
        AnimScriptRef fresh;
        m_ContinualAnims.insert(m_ContinualAnims.begin(), fresh);
    }

    AnimScriptRef& front = m_ContinualAnims.front();
    front.m_Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                          this->m_EngineInstanceID, animName,
                                          nullptr, nullptr);
    if (front.m_Index == -1)
    {
        m_ContinualAnims.pop_front();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x194, animName,
              GetArchetype()->m_Nickname.GetString());
        return;
    }

    // Mode 2 (loop); the raw 0x3f800000 dwords are 1.0f.
    DALib::g_Anim->EvalPlayback(front.m_Index, 2, -2.0f, 1.0f, nullptr,
                              AsOpaqueDword(0x3f800000),
                              AsOpaqueDword(0x3f800000), nullptr);
    AnimDB::Add(front.m_Index);
}

void CSolar::FlushAnimations()
{
    // FUN_062b7fa0. m_GateAnim is removed even when -1; the list keeps its nodes.
    for (std::list<AnimScriptRef>::const_iterator it = m_ContinualAnims.begin();
         it != m_ContinualAnims.end(); ++it)
    {
        if (it->m_Index != -1)
            AnimDB::Rem(it->m_Index);
    }

    AnimDB::Rem(m_GateAnim.m_Index);
    CEqObj::FlushAnimations();
}

void CSolar::CachePhysicalProps()
{
    // FUN_062b7930. Unlike CSimple, children are included (compound solars).
    if (GetBodyPtr() != nullptr)
    {
        m_CachedRadius = PhySys::GetRadiusR(this, true, m_CachedCenterOfMass);
        return;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 200,
          "Missing ivp_real in CSimple::cache_physical_props()");
    CSimple::CachePhysicalProps();
}

float CSolar::GetMass() const
{
    // FUN_0629ad00. Never consults the IVP body; no null test on the archetype.
    return GetArchetype()->m_Mass;
}

Vector CSolar::GetVelocity() const
{
    // FUN_063623d0, ICF-folded with CAsteroid::get_velocity.
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    return zero;
}

Archetype::CSolarArchetype const* CSolar::Solararch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CSolarArchetype const*>(GetArchetype());
}

Vector CSolar::GetAngularVelocity() const
{
    // FUN_0629ac70. Only a planetary solar with a body spins; rotated to world as in CObject.
    if ((m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0 && GetBodyPtr() != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        Vector world;
        Acquire3DMathEngine()->TransformMatrix(world, m_Orientation, objSpace);
        return Vector{world.x, world.y, world.z};
    }
    return Vector{0.0f, 0.0f, 0.0f};
}

bool CSolar::IsPlanetary() const
{
    // FUN_0629a7f0 (m_TypeBits +0xe0)
    return (m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0;
}

bool CSolar::IsSystemGate() const
{
    // FUN_0629a800. Retail: true for any subset of 0xc40, m_TypeBits == 0 included.
    return m_TypeBits == (m_TypeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE));
}

bool CSolar::IsWaypoint() const
{
    // FUN_0629a820
    return ((m_TypeBits >> 9) & 1) != 0;
}

bool CSolar::IsLaneRing() const
{
    // FUN_0629a830
    return ((m_TypeBits >> 7) & 1) != 0;
}

bool CSolar::IsDestructible() const
{
    // FUN_0629a840 (+0x1a8)
    return m_Destructible;
}

bool CSolar::IsDynamic() const
{
    // FUN_0629a850
    return m_Dynamic;
}

float CSolar::GetAtmosphereRange() const
{
    // FUN_0629ad40
    return m_AtmosphereRange;
}

unsigned CSolar::GetPrevTradeRing() const
{
    // FUN_0629ad50
    return m_PrevRing;
}

unsigned CSolar::GetNextTradeRing() const
{
    // FUN_0629ad60
    return m_NextRing;
}

IDString const& CSolar::GetParentNickname() const
{
    // FUN_062b4f00 (+0x1e8)
    return m_ParentNickname;
}

unsigned CSolar::GetDestSystem() const
{
    // FUN_0629ad20
    return m_DestSystem;
}

IDString const& CSolar::GetDestGate() const
{
    // FUN_0629ad30
    return m_DestGate;
}

unsigned char CSolar::GetVisitValue() const
{
    return m_VisitValue;
}

void CSolar::SetVisitValue(unsigned char newValue)
{
    // FUN_062b8a60
    m_VisitValue = newValue;
}

unsigned int CSolar::GetTradelaneSpaceName() const
{
    // FUN_062b8a70. +0x1e0, a separate field from m_ParentNickname (+0x1e8).
    return m_TradelaneSpaceNameID;
}

void CSolar::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062b7780. Velocity is never read.
    (void)velocity;

    // Retail's seeded defaults are all overwritten below or zero; the port zeroes the bytes
    // retail leaves uninitialised. Name is radix 24.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.enableCollisions = 1;
    _itoa((int)GetID(), phy.name, 0x18);

    // Zero, negative or unordered spin makes the solar static.
    double const spinSq =
        ((double)angularVelocity.x * angularVelocity.x +
         (double)angularVelocity.y * angularVelocity.y) +
        (double)angularVelocity.z * angularVelocity.z;
    if (!(spinSq > 0.0))
    {
        phy.physicalUnmoveable = 1;
        phy.linearDamping = 1.0e6f;
        phy.angularDamping.x = 1.0e6f;
        phy.angularDamping.y = 1.0e6f;
        phy.angularDamping.z = 1.0e6f;
    }
    else
    {
        phy.physicalUnmoveable = 0;
        phy.linearDamping = 1.0e12f;
        phy.angularDamping.x = 0.0f;
        phy.angularDamping.y = 0.0f;
        phy.angularDamping.z = 0.0f;
    }

    // No null test on the archetype.
    Archetype::CSolarArchetype const* const solarArch = static_cast<Archetype::CSolarArchetype const*>(GetArchetype());
    phy.mass = GetArchetype()->m_Mass;
    phy.type = PhySys::ANIM_TECHNIQUE_GOLEM;
    phy.systemID = GetObjectDBSystemID(GetObjectDatabase());

    // A .sph m_DAArchetype (+0x0c) gets a sphere of m_SolarRadius (+0x98) when that is positive.
    char ext[256];
    _splitpath(solarArch->m_DAArchetype.m_Value, nullptr, nullptr, nullptr, ext);
    if (_stricmp(ext, ".sph") == 0)
    {
        float const radius = solarArch->m_SolarRadius;
        if (radius > 0.0f)
            PhySys::BuildIVPSphere(this, radius, phy);
    }
    else
    {
        PhySys::BuildIVPReal(this, phy);
    }

    if (phy.physicalUnmoveable == 0)
        PhySys::AddToAngularVelocityOS(this, angularVelocity);
}

void CSolar::ConfigureSystemGate(char const* animName)
{
    // FUN_062b7a00. The gate-animation start CSolar::init inlines. No null test on AnimName.
    if (animName[0] == '\0')
        return;

    m_GateAnim.m_Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                             this->m_EngineInstanceID, animName,
                                             nullptr, nullptr);
    if (m_GateAnim.m_Index != -1)
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
          "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0xe3, animName,
          GetArchetype()->m_Nickname.GetString());
}

int CSolar::Update(float dt, unsigned flags)
{
    // FUN_062b7a70. Retail inlines is_system_gate's test.
    CEqObj::Update(dt, flags);
    if (IsSystemGate())
        UpdateSystemGate(dt);
    return 0;
}

void CSolar::UpdateSystemGate(float dt)
{
    // FUN_062b7ab0. Notifications go through the virtual notify (vtable +0xc8) as event 1 with
    // &Code.
    int const state = m_GateAnimState;

    // The timer runs up in state 0, down in state 2, and is zeroed otherwise.
    if (state == 0)
        m_GateAnimTimer = dt + m_GateAnimTimer;
    else if (state == 2)
        m_GateAnimTimer = m_GateAnimTimer - dt;
    else
        m_GateAnimTimer = 0.0f;

    int code;
    if (m_GateAnimDirection != 0)
    {
        switch (state)
        {
        case 3:
        case 4:
            // Code 0 is sent before the state and timer reset.
            code = 0;
            Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
            m_GateAnimState = 0;
            m_GateAnimTimer = 0.0f;
            return;

        case 0:
            // 10.0f is DAT_0639e884; past it (unordered not) falls into the case-2 code.
            if (!(m_GateAnimTimer > 10.0f))
            {
                if (m_GateAnim.m_Index == -1)
                    return;
                DALib::g_Anim->EvalPlayback(m_GateAnim.m_Index, 0, -2.0f, 1.0f, nullptr,
                                          AsOpaqueDword(0x3f800000),
                                          AsOpaqueDword(0x3f800000), nullptr);
                AnimDB::Add(m_GateAnim.m_Index);
                return;
            }
            [[fallthrough]];
        case 2:
            m_GateAnimState = 1;
            code = 1;
            Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
            return;

        default:                                                   // case 1, above 4
            return;
        }
    }

    switch (state)
    {
    case 0:
    case 1:
        m_GateAnimState = 2;
        m_GateAnimTimer = 5.0f;
        return;

    case 2:
        // Unordered keeps waiting.
        if (!(m_GateAnimTimer <= 0.0f))
            return;
        if (m_GateAnim.m_Index != -1)
        {
            DALib::g_Anim->EvalPlayback(m_GateAnim.m_Index, 1, -2.0f, 1.0f, nullptr,
                                      AsOpaqueDword(0x3f800000),
                                      AsOpaqueDword(0x3f800000), nullptr);
            AnimDB::Add(m_GateAnim.m_Index);
        }
        // Code before state here; state before code in case 3.
        code = 2;
        Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
        m_GateAnimState = 3;
        return;

    case 3:
        // IAnimation2 slot 17 (+0x44).
        if (DALib::g_Anim->FilterObjects(reinterpret_cast<void*>(m_GateAnim.m_Index)) == 0)
            return;
        m_GateAnimState = 4;
        code = 3;
        Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
        return;

    default:                                                       // above 3
        return;
    }
}

ObjActivateResult CSolar::Activate(bool on, unsigned dockIndex)
{
    // FUN_062b7cc0
    if (IsSystemGate())
    {
        if (dockIndex != 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp",
                  0x15c, "UHH index not 0");
        }
        unsigned char const oldDirection = m_GateAnimDirection;
        m_GateAnimDirection = on ? 1 : 0;
        return (m_GateAnimDirection == oldDirection) ? OBJ_ACTIVATE_NO_CHANGE : OBJ_ACTIVATE_CHANGED;
    }
    // Lane rings always report a change.
    if (IsLaneRing())
        return OBJ_ACTIVATE_CHANGED;
    return CEqObj::Activate(on, dockIndex);
}

bool CSolar::GetActivateState(std::vector<bool>& outStates)
{
    // FUN_062b7d50. Retail inlines vector<bool>::push_back (FUN_062bac30).
    if (IsSystemGate())
    {
        outStates.push_back(m_GateAnimDirection != 0);
        return m_GateAnimDirection != 0;
    }
    if (IsLaneRing())
        return false;
    return CEqObj::GetActivateState(outStates);
}

CEquip* CSolar::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch, bool missionFlag)
{
    // FUN_062b7f00. Retail builds a CInternalEquip and stamps CETradeLaneEquip's vtable (the
    // inlined ctor). No null test on Arch.
    if (arch->GetClassType() == Archetype::A_CLASS_TRADE_LANE)
    {
        // operator new(0x20); a null block falls through to CEqObj::alloc_equip.
        CETradeLaneEquip* const equip = new CETradeLaneEquip(
            this, equipID, static_cast<Archetype::CTradeLaneEquipArchetype const*>(arch), missionFlag);
        if (equip != nullptr)
            return equip;
    }
    return CEqObj::AllocEquip(equipID, arch, missionFlag);
}

// Helpers local to this file.
namespace
{
    // The VC6 vector<EquipDesc> assignment ReadObj inlines (`Parms.Equipment = Map->Items`);
    // same three branches as EquipDescVector::operator=. Its self-assignment test never fires
    // here.
    void AssignEquipDescsFromLoadout(EquipDescVector& dst, std::vector<EquipDesc> const& src)
    {
        EquipDesc const* const srcBegin = src.data();
        EquipDesc const* const srcEnd = srcBegin + src.size();
        unsigned const srcCount = (unsigned)src.size();
        unsigned const dstSize = (dst.begin() != nullptr) ? (unsigned)(dst.end() - dst.begin()) : 0;

        if (srcCount <= dstSize)
        {
            EquipDesc* out = dst.begin();
            for (EquipDesc const* in = srcBegin; in != srcEnd; ++in, ++out)
                *out = *in;
            dst.SetEnd(dst.begin() + srcCount);
            return;
        }

        unsigned const dstCapacity = (dst.begin() != nullptr) ? (unsigned)(dst.GetCap() - dst.begin()) : 0;
        if (srcCount <= dstCapacity)
        {
            EquipDesc const* const srcMid = srcBegin + dstSize;
            EquipDesc* out = dst.begin();
            for (EquipDesc const* in = srcBegin; in != srcMid; ++in, ++out)
                *out = *in;
            out = dst.end();
            for (EquipDesc const* in = srcMid; in != srcEnd; ++in, ++out)
                new (out) EquipDesc(*in);
            dst.SetEnd(dst.begin() + srcCount);
            return;
        }

        ::operator delete(dst.begin());
        EquipDesc* const newBuf = (EquipDesc*)::operator new(srcCount * sizeof(EquipDesc));
        dst.SetBegin(newBuf);
        EquipDesc* out = newBuf;
        for (EquipDesc const* in = srcBegin; in != srcEnd; ++in, ++out)
            new (out) EquipDesc(*in);
        dst.SetEnd(out);
        dst.SetCap(out);
    }
} // namespace

bool CSolar::ReadObj(INIReader& reader, Archetype::CSolarArchetype*& outArch, CreateParms& parms)
{
    // FUN_062b7ff0. Static INI loader for one [Object] section of a system file. Retail
    // snapshots the reader state into a local it never reads again.
    INIReader::State savedState;
    reader.GetState(savedState);

    outArch = nullptr;
    IDString loadoutID;
    loadoutID.Clear();
    bool destructibleSet = false;
    bool atmosphereSet = false;

    while (reader.ReadValue())
    {
        if (reader.IsValue("archetype"))
        {
            IDString archName;
            archName.m_ID = CreateID(reader.GetValueString());
            // GetAsteroidID, as retail calls it (ICF-folded with GetSolarID).
            unsigned const archID = Archetype::GetAsteroidID(archName);
            outArch = Archetype::GetSolar(archID);
            if (outArch == nullptr)
            {
                char const* const nickStr = parms.nicknameSrc.GetString();
                char const* const archStr = archName.GetString();
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Archetype \"%s\" not found while reading Solar object \"%s\"\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x1da, archStr, nickStr);
                return false;
            }

            // Parms +0xac: one full-health desc per collision group.
            outArch->GetUndamagedCollisionGroupList(parms.archGroupDescs);
        }
        else if (reader.IsValue("nickname"))
        {
            unsigned const nickID = CreateID(reader.GetValueString());
            parms.nicknameSrc.m_ID = nickID;
            parms.id = nickID;
        }
        else if (reader.IsValue("pos"))
        {
            parms.pos.x = reader.GetValueFloat(0);
            parms.pos.y = reader.GetValueFloat(1);
            parms.pos.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("rotate"))
        {
            Vector rotateDegrees;
            rotateDegrees.x = reader.GetValueFloat(0);
            rotateDegrees.y = reader.GetValueFloat(1);
            rotateDegrees.z = reader.GetValueFloat(2);
            parms.orient = EulerMatrix(rotateDegrees);
        }
        else if (reader.IsValue("spin"))
        {
            parms.angularVelocity.x = reader.GetValueFloat(0);
            parms.angularVelocity.y = reader.GetValueFloat(1);
            parms.angularVelocity.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("visit"))
        {
            parms.visitValue = (unsigned char)reader.GetValueInt(0);
        }
        else if (reader.IsValue("parent"))
        {
            parms.parentNicknameID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("goto"))
        {
            unsigned const systemID = Universe::GetSystemID(reader.GetValueString(0));
            parms.destSystem = systemID;
            if ((systemID & 0x3fffffff) == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Jumpgate has invalid destination: %s\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x218, reader.GetValueString(0));
            }
            parms.destGateID = CreateID(reader.GetValueString(1));
        }
        else if (reader.IsValue("base"))
        {
            char const* baseName = reader.GetValueString();
            unsigned const baseID = Universe::GetBaseID(baseName);
            parms.dockingBaseID = baseID;                               // retail +0x5c
            if (baseID == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base %s for solar object.",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x224, baseName);
            }
        }
        else if (reader.IsValue("dock_with"))
        {
            char const* baseName = reader.GetValueString();
            unsigned const baseID = Universe::GetBaseID(baseName);
            parms.dockWithBaseID = baseID;
            if (baseID == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find docking target %s for solar object.",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x22c, baseName);
            }
        }
        else if (reader.IsValue("loadout"))
        {
            loadoutID.m_ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("atmosphere_range"))
        {
            // CreateParms +0xdc.
            parms.atmosphereRange = reader.GetValueFloat(0);
            atmosphereSet = true;
        }
        else if (reader.IsValue("anim"))
        {
            // Parms +0xe4 list.
            char const* animName = StringAlloc(reader.GetValueString(), false);
            parms.continualAnims.push_back(animName);
        }
        else if (reader.IsValue("prev_ring"))
        {
            parms.prevRing = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("next_ring"))
        {
            parms.nextRing = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("tradelane_space_name"))
        {
            parms.tradelaneSpaceNameID = (unsigned)reader.GetValueInt(0);
        }
        else if (reader.IsValue("destructible"))
        {
            destructibleSet = true;
            parms.destructible = reader.GetValueBool(0) ? 1 : 0;
        }
        else if (reader.IsValue("space_costume"))
        {
            // Parms +0x64..+0x97. Value 0 is the head (bodypart kind 1), value 1 the body.
            CostumeDescriptions const* costumes = GetCostumeDescriptions();
            Costume* costumeOut = &parms.spaceCostume;
            if (!reader.IsValueEmpty(0) && reader.GetValueString(0)[0] != '\0')
            {
                Bodypart const* head = costumes->FindBodypart(1, reader.GetValueString(0));
                if (head != nullptr)
                {
                    costumeOut->m_PartIDs[0] = head->m_ID;                 // +0x64
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: space costume head %s does not exist\n",
                          "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x25e, reader.GetValueString(0));
                }
            }
            if (!reader.IsValueEmpty(1) && reader.GetValueString(1)[0] != '\0')
            {
                Bodypart const* body = costumes->FindBodypart(0, reader.GetValueString(1));
                if (body != nullptr)
                {
                    costumeOut->m_PartIDs[1] = body->m_ID;                 // +0x68
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: space costume body %s does not exist\n",
                          "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x26f, reader.GetValueString(1));
                }
            }
            // Every further value is an accessory. Retail (062b7ff0) stores find_accessory's
            // result with no null test (an unknown nickname faults) and no bound (a ninth
            // accessory lands on the count itself, +0x94). The port skips an unknown accessory
            // and stores at most the eight m_AccessoryIDs.
            unsigned* const accessorySlots = costumeOut->m_AccessoryIDs;   // +0x74
            unsigned const MAX_ACCESSORIES =
                sizeof(costumeOut->m_AccessoryIDs) / sizeof(costumeOut->m_AccessoryIDs[0]);
            unsigned index = 2;
            while (!reader.IsValueEmpty(index))
            {
                Accessory const* const acc = costumes->FindAccessory(reader.GetValueString(index));
                ++index;
                if (acc == nullptr || costumeOut->m_AccessoryCount >= MAX_ACCESSORIES)
                    continue;
                unsigned const slot = costumeOut->m_AccessoryCount;
                accessorySlots[slot] = acc->m_ID;
                costumeOut->m_AccessoryCount = costumeOut->m_AccessoryCount + 1;
            }
            if (costumeOut->m_PartIDs[1] == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: space costume malformed %s",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x27c, reader.GetValueString());
            }
        }
        else if (reader.IsValue("voice"))
        {
            // Parms +0x98
            parms.voiceID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("comm_appr"))
        {
            CostumeDescriptions const* costumes = GetCostumeDescriptions();
            costumes->GetCostume(reader.GetValueString(), parms.spaceCostume);
        }
    }

    // Reported only when the solar radius (+0x98) is strictly larger (unordered is not).
    if (atmosphereSet && outArch != nullptr && parms.atmosphereRange < outArch->m_SolarRadius)
    {
        // Arguments fetched in retail's push order.
        char const* const fileName = reader.GetFileName();
        int const atmosphereInt = (int)parms.atmosphereRange;
        char const* const archStr = outArch->m_Nickname.GetString();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Solar with Archetype(%s) is larger than atmosphere %df in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x289, archStr, atmosphereInt, fileName);
    }

    if (outArch == nullptr)
    {
        char const* const fileName = reader.GetFileName();
        char const* const nickStr = parms.nicknameSrc.GetString();
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Solar with Nickname(%s) missing archetype in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x291, nickStr, fileName);
        return false;
    }

    if (parms.nicknameSrc.IsEmpty())
    {
        char const* const fileName = reader.GetFileName();
        char const* const archStr = outArch->m_Nickname.GetString();
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Solar with Archetype(%s) missing nickname in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x296, archStr, fileName);
        return false;
    }

    // Parms +0x60. The error test is on the stored value, not on Verify's result.
    unsigned const vibeID = Reputation::Vibe::Verify((int)parms.nicknameSrc.m_ID)
        ? parms.nicknameSrc.m_ID : (unsigned)-1;
    parms.vibeID = vibeID;
    if (vibeID == (unsigned)-1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to read reputation information for solar(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x2a3, parms.nicknameSrc.GetString());
        return false;
    }

    // Default: the archetype's loadout (+0xa8).
    if (loadoutID.IsEmpty())
        loadoutID.m_ID = outArch->m_Loadout.m_ID;
    if (!loadoutID.IsEmpty() && loadoutID.m_ID != 0)
    {
        Loadout::Map const* const loadoutMap = Loadout::Get(loadoutID.m_ID);
        if (loadoutMap != nullptr)
        {
            AssignEquipDescsFromLoadout(parms.equipment, loadoutMap->items);
        }
        else
        {
            // Not fatal.
            char const* const loadoutStr = loadoutID.GetString();
            char const* const nickStr = parms.nicknameSrc.GetString();
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Unable to find [Loadout] %s.",
                  "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x2c9, nickStr, loadoutStr);
        }
    }

    // Default: the archetype's byte (+0x94).
    if (!destructibleSet)
        parms.destructible = (unsigned char)outArch->m_Destructible;

    return true;
}

float CSolar::GetAtmosphereImmersion(Vector const& pos) const
{
    // FUN_062b7990. 1.0f strictly inside AtmosphereRange of the solar's position, else 0.0f.
    // Unrounded x87 sum, order (x, z, y).
    if (!(m_AtmosphereRange > 0.0f))
        return 0.0f;

    Vector const& worldPos = GetPosition();
    double const dx = (double)pos.x - worldPos.x;
    double const dy = (double)pos.y - worldPos.y;
    double const dz = (double)pos.z - worldPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    double const rangeSq = (double)m_AtmosphereRange * m_AtmosphereRange;
    if (rangeSq > distSq)
        return 1.0f;
    return 0.0f;
}
