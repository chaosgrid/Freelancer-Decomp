// CSolar: the solar object (station, planet, gate and other fixed objects of a system).
//
// Init builds it from its archetype, ReadObj reads an [Object] section of a system INI, and
// Update and Activate drive its gate animation and activation.
//
// Retail: Common.dll, Common\CSolar.cpp.

#include "Common/Object.h"
#include "Common/Solar.h"
#include "Common/UtilityEquip.h"
#include "ObjectInternal.h"

#include "Common/Loadout.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "Common/AnimDB.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <list>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;

// Retail: 0x0629ad10
IDString const& CSolar::GetLoadout() const
{
    return m_Loadout;
}

// m_ContinualAnims default-constructs.
// Retail: 0x062b7320
CSolar::CSolar(Class objectClass)
    : CEqObj(objectClass), m_Destructible(false), m_Dynamic(false), m_AtmosphereRange(0.0f),
      m_DestSystem(0), m_GateAnimDirection(0), m_GateAnimState(4), m_GateAnimTimer(0.0f),
      m_PrevRing(0), m_NextRing(0), m_TradelaneSpaceNameID(0), m_VisitValue(0)
{
    // m_GateAnim starts at -1.
    m_Nickname.Clear();
    m_Loadout.Clear();
    m_DestGate.Clear();
    m_ParentNickname.Clear();
}

// No callers (exported only). Calls the CEqObj copy constructor, then copies the CSolar
// fields. m_GateAnim's handle is copied raw, as in the original.
// Retail: 0x0629a860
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

// FlushAnimations' body, then the vibe release; the AnimScriptRef member destructors then stop
// and destroy the scripts.
// Retail: 0x062b7420
CSolar::~CSolar()
{
    for (std::list<AnimScriptRef>::const_iterator it = m_ContinualAnims.begin();
         it != m_ContinualAnims.end(); ++it)
    {
        if (it->Index != -1)
            AnimDB::Rem(it->Index);
    }
    AnimDB::Rem(m_GateAnim.Index);
    CEqObj::FlushAnimations();

    // Waypoints own their vibe.
    if ((m_TypeBits & OBJ_WAYPOINT) != 0)
    {
        int const vibe = (int)GetVibe();
        Reputation::Vibe::Free(vibe);
    }
}

// Retail: 0x062b7560
void CSolar::Init(CreateParms const& parms)
{
    CEqObj::Init(parms);

    m_Nickname.ID = parms.NicknameSrc.ID;

    m_Destructible = parms.Destructible != 0;
    m_Dynamic = parms.Dynamic != 0;

    // Static solars start with weapons offline outside single-player.
    if (!SinglePlayer() && !m_Dynamic)
        m_WeaponsOffline = true;

    m_DestSystem = parms.DestSystem;
    m_DestGate.ID = parms.DestGateID;
    m_PrevRing = parms.PrevRing;
    m_NextRing = parms.NextRing;
    m_TradelaneSpaceNameID = parms.TradelaneSpaceNameID;
    m_AtmosphereRange = parms.AtmosphereRange;
    m_VisitValue = parms.VisitValue;
    m_ParentNickname.ID = parms.ParentNicknameID;

    // The gate's open animation (the archetype's OpenAnim; only its first char is tested).
    if (m_DestSystem != 0)
    {
        Archetype::CSolarArchetype* const solarArch = static_cast<Archetype::CSolarArchetype*>(GetArchetype());
        char const* const openAnimName = solarArch->OpenAnim.Value;
        if (openAnimName[0] != '\0')
        {
            m_GateAnim.Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                                     this->m_EngineInstanceID,
                                                     openAnimName, nullptr, nullptr);
            if (m_GateAnim.Index == -1)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0xe3, openAnimName,
                      GetArchetype()->Nickname.GetString());
            }
        }
    }

    m_DockingBaseID = parms.DockingBaseID;

    unsigned const dockWithBaseID = parms.DockWithBaseID;
    m_DockingPointBaseID = dockWithBaseID;

    // Diagnostic only.
    if ((m_TypeBits & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                     OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0 &&
        (m_TypeBits & OBJ_PLANET) == 0 &&
        (dockWithBaseID & FLIDMaker::ID_VALUE_MASK) == 0 && (m_DestSystem & FLIDMaker::ID_VALUE_MASK) == 0)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s is dockable, but doesn't have a valid base or system to go to ",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x6d,
              parms.NicknameSrc.GetString());
    }

    if ((m_TypeBits & (OBJ_SUN | OBJ_TRADELANE_RING)) != 0)
        m_VisitValue = 1;

    InitDockingPoints(dockWithBaseID);

    for (std::list<char const*>::const_iterator it = parms.ContinualAnims.begin();
         it != parms.ContinualAnims.end(); ++it)
        InitContinualAnim(*it);

    CSimple::UpdateZones(0.0f, 0);
}

// Retail: 0x062b7d90
void CSolar::InitContinualAnim(char const* animName)
{
    // A -1 entry is pushed at the front and then filled.
    {
        AnimScriptRef fresh;
        m_ContinualAnims.insert(m_ContinualAnims.begin(), fresh);
    }

    AnimScriptRef& front = m_ContinualAnims.front();
    front.Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                          this->m_EngineInstanceID, animName,
                                          nullptr, nullptr);
    if (front.Index == -1)
    {
        m_ContinualAnims.pop_front();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x194, animName,
              GetArchetype()->Nickname.GetString());
        return;
    }

    // Mode 2 (loop); the two opaque dwords are 1.0f.
    DALib::g_Anim->EvalPlayback(front.Index, 2, -2.0f, 1.0f, nullptr,
                              AsOpaqueDword(0x3f800000),
                              AsOpaqueDword(0x3f800000), nullptr);
    AnimDB::Add(front.Index);
}

// Retail: 0x062b7fa0
void CSolar::FlushAnimations()
{
    // m_GateAnim is removed even when -1; the list keeps its nodes.
    for (std::list<AnimScriptRef>::const_iterator it = m_ContinualAnims.begin();
         it != m_ContinualAnims.end(); ++it)
    {
        if (it->Index != -1)
            AnimDB::Rem(it->Index);
    }

    AnimDB::Rem(m_GateAnim.Index);
    CEqObj::FlushAnimations();
}

// Retail: 0x062b7930
void CSolar::CachePhysicalProps()
{
    // Unlike CSimple, children are included (compound solars).
    if (BodyPtr != nullptr)
    {
        m_CachedRadius = PhySys::GetRadiusR(this, true, m_CachedCenterOfMass);
        return;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 200,
          "Missing ivp_real in CSimple::cache_physical_props()");
    CSimple::CachePhysicalProps();
}

// Retail: 0x0629ad00
float CSolar::GetMass() const
{
    // Never consults the physics body; no null test on the archetype.
    return GetArchetype()->Mass;
}

// Retail: 0x063623d0
Vector CSolar::GetVelocity() const
{
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    return zero;
}

// Retail: 0x06262d50
Archetype::CSolarArchetype const* CSolar::Solararch() const
{
    return static_cast<Archetype::CSolarArchetype const*>(GetArchetype());
}

// Retail: 0x0629ac70
Vector CSolar::GetAngularVelocity() const
{
    // Only a planetary solar with a body spins; rotated to world as in CObject.
    if ((m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0 && BodyPtr != nullptr)
    {
        Vector const objSpace = PhySys::GetAngularVelocityOS(this);
        Vector world;
        Acquire3DMathEngine()->TransformMatrix(world, m_Orientation, objSpace);
        return Vector{world.x, world.y, world.z};
    }
    return Vector{0.0f, 0.0f, 0.0f};
}

// Retail: 0x0629a7f0
bool CSolar::IsPlanetary() const
{
    return (m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0;
}

// Retail: 0x0629a800
bool CSolar::IsSystemGate() const
{
    // As in the original: true for any subset of the three gate bits, m_TypeBits == 0
    // included.
    return m_TypeBits == (m_TypeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE));
}

// Retail: 0x0629a820
bool CSolar::IsWaypoint() const
{
    return ((m_TypeBits >> 9) & 1) != 0;
}

// Retail: 0x0629a830
bool CSolar::IsLaneRing() const
{
    return ((m_TypeBits >> 7) & 1) != 0;
}

// Retail: 0x0629a840
bool CSolar::IsDestructible() const
{
    return m_Destructible;
}

// Retail: 0x0629a850
bool CSolar::IsDynamic() const
{
    return m_Dynamic;
}

// Retail: 0x0629ad40
float CSolar::GetAtmosphereRange() const
{
    return m_AtmosphereRange;
}

// Retail: 0x0629ad50
unsigned CSolar::GetPrevTradeRing() const
{
    return m_PrevRing;
}

// Retail: 0x0629ad60
unsigned CSolar::GetNextTradeRing() const
{
    return m_NextRing;
}

// Retail: 0x062b4f00
IDString const& CSolar::GetParentNickname() const
{
    return m_ParentNickname;
}

// Retail: 0x0629ad20
unsigned CSolar::GetDestSystem() const
{
    return m_DestSystem;
}

// Retail: 0x0629ad30
IDString const& CSolar::GetDestGate() const
{
    return m_DestGate;
}

// Retail: 0x062b8a50
unsigned char CSolar::GetVisitValue() const
{
    return m_VisitValue;
}

// Retail: 0x062b8a60
void CSolar::SetVisitValue(unsigned char newValue)
{
    m_VisitValue = newValue;
}

// Retail: 0x062b8a70
unsigned int CSolar::GetTradelaneSpaceName() const
{
    // A separate field from m_ParentNickname.
    return m_TradelaneSpaceNameID;
}

// Retail: 0x062b7780
void CSolar::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // velocity is never read.
    (void)velocity;

    // The dampings, mass and type of the defaults are all overwritten below. Name is radix 24.
    PhySys::CreateParms phy;
    _itoa((int)GetID(), phy.Name, 0x18);

    // Zero, negative or unordered spin makes the solar static.
    double const spinSq =
        ((double)angularVelocity.x * angularVelocity.x +
         (double)angularVelocity.y * angularVelocity.y) +
        (double)angularVelocity.z * angularVelocity.z;
    if (!(spinSq > 0.0))
    {
        phy.PhysicalUnmoveable = 1;
        phy.LinearDamping = 1.0e6f;
        phy.AngularDamping.x = 1.0e6f;
        phy.AngularDamping.y = 1.0e6f;
        phy.AngularDamping.z = 1.0e6f;
    }
    else
    {
        phy.PhysicalUnmoveable = 0;
        phy.LinearDamping = 1.0e12f;
        phy.AngularDamping.x = 0.0f;
        phy.AngularDamping.y = 0.0f;
        phy.AngularDamping.z = 0.0f;
    }

    // No null test on the archetype.
    Archetype::CSolarArchetype const* const solarArch = static_cast<Archetype::CSolarArchetype const*>(GetArchetype());
    phy.Mass = GetArchetype()->Mass;
    phy.Type = PhySys::ANIM_TECHNIQUE_GOLEM;
    phy.SystemID = GetObjectDBSystemID(GetObjectDatabase());

    // A .sph DAArchetype gets a sphere of SolarRadius when that is positive; otherwise the
    // solar has no physics body.
    char ext[256];
    _splitpath(solarArch->DAArchetype.Value, nullptr, nullptr, nullptr, ext);
    if (_stricmp(ext, ".sph") == 0)
    {
        float const radius = solarArch->SolarRadius;
        if (radius > 0.0f)
        {
            PhySys::BuildIVPSphere(this, radius, phy);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Solar archetype 0x%08x has the sphere model %s and no "
                  "positive solar_radius; the solar has no physics body\n",
                  "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", __LINE__, solarArch->GetID(),
                  solarArch->DAArchetype.Value);
        }
    }
    else
    {
        PhySys::BuildIVPReal(this, phy);
    }

    if (phy.PhysicalUnmoveable == 0)
        PhySys::AddToAngularVelocityOS(this, angularVelocity);
}

// Retail: 0x062b7a00
void CSolar::ConfigureSystemGate(char const* animName)
{
    // The same gate-animation start as in CSolar::Init. No null test on animName.
    if (animName[0] == '\0')
        return;

    m_GateAnim.Index = DALib::g_Anim->PlayScript(AsOpaqueDword(GetArchetype()->GetScriptIndex()),
                                             this->m_EngineInstanceID, animName,
                                             nullptr, nullptr);
    if (m_GateAnim.Index != -1)
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
          "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0xe3, animName,
          GetArchetype()->Nickname.GetString());
}

// Retail: 0x062b7a70
int CSolar::Update(float dt, unsigned flags)
{
    CEqObj::Update(dt, flags);
    if (IsSystemGate())
        UpdateSystemGate(dt);
    return 0;
}

// Retail: 0x062b7ab0
void CSolar::UpdateSystemGate(float dt)
{
    // Notifications go through the virtual Notify as INotify::SOLAR_GATE_STATE_CHANGED with
    // &code.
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
            // Past 10 seconds (unordered not) falls into the case-2 code.
            if (!(m_GateAnimTimer > 10.0f))
            {
                if (m_GateAnim.Index == -1)
                    return;
                DALib::g_Anim->EvalPlayback(m_GateAnim.Index, 0, -2.0f, 1.0f, nullptr,
                                          AsOpaqueDword(0x3f800000),
                                          AsOpaqueDword(0x3f800000), nullptr);
                AnimDB::Add(m_GateAnim.Index);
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
        if (m_GateAnim.Index != -1)
        {
            DALib::g_Anim->EvalPlayback(m_GateAnim.Index, 1, -2.0f, 1.0f, nullptr,
                                      AsOpaqueDword(0x3f800000),
                                      AsOpaqueDword(0x3f800000), nullptr);
            AnimDB::Add(m_GateAnim.Index);
        }
        // Code before state here; state before code in case 3.
        code = 2;
        Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
        m_GateAnimState = 3;
        return;

    case 3:
        if (DALib::g_Anim->FilterObjects(reinterpret_cast<void*>(m_GateAnim.Index)) == 0)
            return;
        m_GateAnimState = 4;
        code = 3;
        Notify(INotify::SOLAR_GATE_STATE_CHANGED, &code);
        return;

    default:                                                       // above 3
        return;
    }
}

// Retail: 0x062b7cc0
ObjActivateResult CSolar::Activate(bool on, unsigned dockIndex)
{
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

// Retail: 0x062b7d50
bool CSolar::GetActivateState(std::vector<bool>& outStates)
{
    if (IsSystemGate())
    {
        outStates.push_back(m_GateAnimDirection != 0);
        return m_GateAnimDirection != 0;
    }
    if (IsLaneRing())
        return false;
    return CEqObj::GetActivateState(outStates);
}

// Retail: 0x062b7f00
CEquip* CSolar::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch, bool missionFlag)
{
    // No null test on arch.
    if (arch->GetClassType() == Archetype::A_CLASS_TRADE_LANE)
    {
        // A null block falls through to CEqObj::AllocEquip.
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
    // The vector<EquipDesc> assignment ReadObj makes (parms.Equipment = the loadout's Items);
    // same three branches as EquipDescVector::operator=. Its self-assignment test never fires
    // here.
    void AssignEquipDescsFromLoadout(EquipDescVector& dst, std::vector<EquipDesc> const& src)
    {
        EquipDesc const* const srcBegin = src.data();
        EquipDesc const* const srcEnd = srcBegin + src.size();
        unsigned const srcCount = (unsigned)src.size();
        unsigned const dstSize = (dst.begin() != nullptr) ? (unsigned)(dst.End - dst.begin()) : 0;

        if (srcCount <= dstSize)
        {
            EquipDesc* out = dst.begin();
            for (EquipDesc const* in = srcBegin; in != srcEnd; ++in, ++out)
                *out = *in;
            dst.End = dst.begin() + srcCount;
            return;
        }

        unsigned const dstCapacity = (dst.begin() != nullptr) ? (unsigned)(dst.Cap - dst.begin()) : 0;
        if (srcCount <= dstCapacity)
        {
            EquipDesc const* const srcMid = srcBegin + dstSize;
            EquipDesc* out = dst.begin();
            for (EquipDesc const* in = srcBegin; in != srcMid; ++in, ++out)
                *out = *in;
            out = dst.End;
            for (EquipDesc const* in = srcMid; in != srcEnd; ++in, ++out)
                new (out) EquipDesc(*in);
            dst.End = dst.begin() + srcCount;
            return;
        }

        ::operator delete(dst.begin());
        EquipDesc* const newBuf = (EquipDesc*)::operator new(srcCount * sizeof(EquipDesc));
        dst.Begin = newBuf;
        EquipDesc* out = newBuf;
        for (EquipDesc const* in = srcBegin; in != srcEnd; ++in, ++out)
            new (out) EquipDesc(*in);
        dst.End = out;
        dst.Cap = out;
    }
} // namespace

// Retail: 0x062b7ff0
bool CSolar::ReadObj(INIReader& reader, Archetype::CSolarArchetype*& outArch, CreateParms& parms)
{
    // Static INI loader for one [Object] section of a system file. As in the original, the
    // reader state is snapshot into a local that is never read again.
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
            archName.ID = CreateID(reader.GetValueString());
            // GetAsteroidID, as the original calls it; it has the same body as GetSolarID.
            unsigned const archID = Archetype::GetAsteroidID(archName);
            outArch = Archetype::GetSolar(archID);
            if (outArch == nullptr)
            {
                char const* const nickStr = parms.NicknameSrc.GetString();
                char const* const archStr = archName.GetString();
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Archetype \"%s\" not found while reading Solar object \"%s\"\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x1da, archStr, nickStr);
                return false;
            }

            // One full-health desc per collision group.
            outArch->GetUndamagedCollisionGroupList(parms.ArchGroupDescs);
        }
        else if (reader.IsValue("nickname"))
        {
            unsigned const nickID = CreateID(reader.GetValueString());
            parms.NicknameSrc.ID = nickID;
            parms.ID = nickID;
        }
        else if (reader.IsValue("pos"))
        {
            parms.Pos.x = reader.GetValueFloat(0);
            parms.Pos.y = reader.GetValueFloat(1);
            parms.Pos.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("rotate"))
        {
            Vector rotateDegrees;
            rotateDegrees.x = reader.GetValueFloat(0);
            rotateDegrees.y = reader.GetValueFloat(1);
            rotateDegrees.z = reader.GetValueFloat(2);
            parms.Orient = EulerMatrix(rotateDegrees);
        }
        else if (reader.IsValue("spin"))
        {
            parms.AngularVelocity.x = reader.GetValueFloat(0);
            parms.AngularVelocity.y = reader.GetValueFloat(1);
            parms.AngularVelocity.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("visit"))
        {
            parms.VisitValue = (unsigned char)reader.GetValueInt(0);
        }
        else if (reader.IsValue("parent"))
        {
            parms.ParentNicknameID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("goto"))
        {
            unsigned const systemID = Universe::GetSystemID(reader.GetValueString(0));
            parms.DestSystem = systemID;
            if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Jumpgate has invalid destination: %s\n",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x218, reader.GetValueString(0));
            }
            parms.DestGateID = CreateID(reader.GetValueString(1));
        }
        else if (reader.IsValue("base"))
        {
            char const* baseName = reader.GetValueString();
            unsigned const baseID = Universe::GetBaseID(baseName);
            parms.DockingBaseID = baseID;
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
            parms.DockWithBaseID = baseID;
            if (baseID == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find docking target %s for solar object.",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x22c, baseName);
            }
        }
        else if (reader.IsValue("loadout"))
        {
            loadoutID.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("atmosphere_range"))
        {
            parms.AtmosphereRange = reader.GetValueFloat(0);
            atmosphereSet = true;
        }
        else if (reader.IsValue("anim"))
        {
            char const* animName = StringAlloc(reader.GetValueString(), false);
            parms.ContinualAnims.push_back(animName);
        }
        else if (reader.IsValue("prev_ring"))
        {
            parms.PrevRing = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("next_ring"))
        {
            parms.NextRing = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("tradelane_space_name"))
        {
            parms.TradelaneSpaceNameID = (unsigned)reader.GetValueInt(0);
        }
        else if (reader.IsValue("destructible"))
        {
            destructibleSet = true;
            parms.Destructible = reader.GetValueBool(0) ? 1 : 0;
        }
        else if (reader.IsValue("space_costume"))
        {
            // Value 0 is the head (bodypart kind 1), value 1 the body.
            CostumeDescriptions const* costumes = GetCostumeDescriptions();
            Costume* costumeOut = &parms.SpaceCostume;
            if (!reader.IsValueEmpty(0) && reader.GetValueString(0)[0] != '\0')
            {
                Bodypart const* head = costumes->FindBodypart(1, reader.GetValueString(0));
                if (head != nullptr)
                {
                    costumeOut->PartIDs[0] = head->ID;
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
                    costumeOut->PartIDs[1] = body->ID;
                }
                else
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: space costume body %s does not exist\n",
                          "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x26f, reader.GetValueString(1));
                }
            }
            // Every further value is an accessory. The original stores FindAccessory's result
            // with no null test (an unknown nickname faults) and no bound (a ninth accessory
            // overwrites the count). Here an unknown accessory is skipped and at most the eight
            // AccessoryIDs are stored.
            unsigned* const accessorySlots = costumeOut->AccessoryIDs;
            unsigned const MAX_ACCESSORIES =
                sizeof(costumeOut->AccessoryIDs) / sizeof(costumeOut->AccessoryIDs[0]);
            unsigned index = 2;
            while (!reader.IsValueEmpty(index))
            {
                Accessory const* const acc = costumes->FindAccessory(reader.GetValueString(index));
                ++index;
                if (acc == nullptr || costumeOut->AccessoryCount >= MAX_ACCESSORIES)
                    continue;
                unsigned const slot = costumeOut->AccessoryCount;
                accessorySlots[slot] = acc->ID;
                costumeOut->AccessoryCount = costumeOut->AccessoryCount + 1;
            }
            if (costumeOut->PartIDs[1] == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: space costume malformed %s",
                      "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x27c, reader.GetValueString());
            }
        }
        else if (reader.IsValue("voice"))
        {
            parms.VoiceID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("comm_appr"))
        {
            CostumeDescriptions const* costumes = GetCostumeDescriptions();
            costumes->GetCostume(reader.GetValueString(), parms.SpaceCostume);
        }
    }

    // Reported only when the solar radius is strictly larger (unordered is not).
    if (atmosphereSet && outArch != nullptr && parms.AtmosphereRange < outArch->SolarRadius)
    {
        // Arguments fetched in the original's order.
        char const* const fileName = reader.GetFileName();
        int const atmosphereInt = (int)parms.AtmosphereRange;
        char const* const archStr = outArch->Nickname.GetString();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Solar with Archetype(%s) is larger than atmosphere %df in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x289, archStr, atmosphereInt, fileName);
    }

    if (outArch == nullptr)
    {
        char const* const fileName = reader.GetFileName();
        char const* const nickStr = parms.NicknameSrc.GetString();
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Solar with Nickname(%s) missing archetype in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x291, nickStr, fileName);
        return false;
    }

    if (parms.NicknameSrc.IsEmpty())
    {
        char const* const fileName = reader.GetFileName();
        char const* const archStr = outArch->Nickname.GetString();
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Solar with Archetype(%s) missing nickname in INI File(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x296, archStr, fileName);
        return false;
    }

    // The error test is on the stored value, not on Verify's result.
    unsigned const vibeID = Reputation::Vibe::Verify((int)parms.NicknameSrc.ID)
        ? parms.NicknameSrc.ID : (unsigned)-1;
    parms.VibeID = vibeID;
    if (vibeID == (unsigned)-1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to read reputation information for solar(%s)!",
              "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x2a3, parms.NicknameSrc.GetString());
        return false;
    }

    // Default: the archetype's loadout.
    if (loadoutID.IsEmpty())
        loadoutID.ID = outArch->Loadout.ID;
    if (!loadoutID.IsEmpty() && loadoutID.ID != 0)
    {
        Loadout::Map const* const loadoutMap = Loadout::Get(loadoutID.ID);
        if (loadoutMap != nullptr)
        {
            AssignEquipDescsFromLoadout(parms.Equipment, loadoutMap->Items);
        }
        else
        {
            // Not fatal.
            char const* const loadoutStr = loadoutID.GetString();
            char const* const nickStr = parms.NicknameSrc.GetString();
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Unable to find [Loadout] %s.",
                  "E:\\FL\\Scratch\\Source\\Common\\CSolar.cpp", 0x2c9, nickStr, loadoutStr);
        }
    }

    // Default: the archetype's Destructible.
    if (!destructibleSet)
        parms.Destructible = (unsigned char)outArch->Destructible;

    return true;
}

// Retail: 0x062b7990
float CSolar::GetAtmosphereImmersion(Vector const& pos) const
{
    // 1.0f strictly inside m_AtmosphereRange of the solar's position, else 0.0f.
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
