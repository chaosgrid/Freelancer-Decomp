// Fuses: CFuse and CFuseAction (lifetime, timed actions with per sub-object triggers, burn and
// unburn) and FuseDB, which remembers the fuse INI paths.
//
// The petal and weapon modifier databases are in PetalInterfaceDatabase.cpp and WeaponModDB.cpp.
//
// Retail: Common.dll, the Fuse classes.

#include "Common/Fuse.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/CallDacomStricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

// Constants local to this file.
namespace
{
    // CFuseAction's "no range" m_AtTEnd and CFuse's default lifetime.
    float const MINUS_ONE = -1.0f;
    // 2^-15, the rand() scale in CFuseAction::Randomize.
    float const RAND_SCALE = 3.0517578125e-05f;
} // namespace

std::list<FixedString<260>> FuseDB::s_FuseINIFiles;

// Retail: 0x062be260
void __cdecl FuseDB::AddFuseINIFile(char const* path)
{
    // Nothing is opened or parsed here: the consumer modules (freelancer.exe, Server.dll) read
    // these files themselves.
    FixedString<260> stored;
    stored = path;
    s_FuseINIFiles.push_back(stored);
}

// Retail: 0x062be310
void __cdecl FuseDB::Shutdown()
{
    s_FuseINIFiles.clear();
}

// ---------------------------------------------------------------------------
// CFuseAction
// ---------------------------------------------------------------------------

// Retail: 0x062bd3d0
CFuseAction::CFuseAction()
    : m_AtT(MINUS_ONE)
    , m_AtTEnd(MINUS_ONE)
    , m_RefCount(0)
    , m_Triggered(false)
{
}

// Retail: 0x062bd460
CFuseAction::CFuseAction(CFuseAction const& other)
    : m_AtT(other.m_AtT)
    , m_AtTEnd(other.m_AtTEnd)
    , m_RefCount(other.m_RefCount)
    , m_Triggered(other.m_Triggered)
    , m_TriggeredSubObjs(other.m_TriggeredSubObjs)
{
}

// Retail: 0x062bd400
CFuseAction::~CFuseAction()
{
}

// Retail: 0x062bd4e0
CFuseAction& CFuseAction::operator=(CFuseAction const& other)
{
    // Scalars unconditionally, the vector only when it is a different object.
    m_AtT = other.m_AtT;
    m_AtTEnd = other.m_AtTEnd;
    m_RefCount = other.m_RefCount;
    m_Triggered = other.m_Triggered;
    if (&m_TriggeredSubObjs != &other.m_TriggeredSubObjs)
        m_TriggeredSubObjs = other.m_TriggeredSubObjs;
    return *this;
}

// Retail: 0x062bee90
int CFuseAction::Load()
{
    m_RefCount = m_RefCount + 1;
    return m_RefCount;
}

// Retail: 0x062beea0
int CFuseAction::UnLoad()
{
    m_RefCount = m_RefCount - 1;
    return m_RefCount;
}

// Retail: 0x06286e60
bool CFuseAction::IsTriggered() const
{
    return m_Triggered;
}

// Retail: 0x062bd6f0
bool CFuseAction::IsTriggered(unsigned short subObjID) const
{
    if (!m_Triggered)
        return false;
    std::vector<unsigned short>::const_iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    return it != m_TriggeredSubObjs.end();
}

// Retail: 0x062bd730
void CFuseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // The source id is not used by the base class. The original runs a second find after the
    // insert; it has no side effect.
    (void)sourceID;
    m_Triggered = true;
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it == m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.insert(m_TriggeredSubObjs.end(), 1, subObjID);
}

// Retail: 0x062bd790
void CFuseAction::UnTrigger(unsigned short subObjID)
{
    // m_Triggered is left alone.
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
}

// Retail: 0x062bd430
bool CFuseAction::ShouldRandomize() const
{
    // An exact compare with -1.0f.
    return m_AtTEnd != MINUS_ONE;
}

// Retail: 0x062bef20
float CFuseAction::Randomize()
{
    // Kept in double until the final store.
    float const begin = m_AtT;
    float const end = m_AtTEnd;
    int const roll = rand();
    m_AtTEnd = MINUS_ONE;
    double const scaled = (double)roll * RAND_SCALE;
    double const span = (double)end - begin;
    m_AtT = (float)(scaled * span + begin);
    return m_AtT;
}

// Retail: 0x062bd450
float CFuseAction::GetTriggerTime() const
{
    return m_AtT;
}

// Retail: 0x062beeb0
void CFuseAction::CopyArchProperties(CFuseAction const& other)
{
    // Copies the archetype part only: m_AtT and m_AtTEnd.
    m_AtT = other.m_AtT;
    m_AtTEnd = other.m_AtTEnd;
}

// Retail: 0x062beed0
bool CFuseAction::ReadFuseActionValue(INIReader& reader)
{
    // Consumes only "at_t"; a non-empty value 1 makes it a random range.
    // Anything else -> false so the subclass handles it.
    if (!reader.IsValue("at_t"))
        return false;
    m_AtT = reader.GetValueFloat(0);
    if (!reader.IsValueEmpty(1))
        m_AtTEnd = reader.GetValueFloat(1);
    return true;
}

// ---------------------------------------------------------------------------
// CFuse
// ---------------------------------------------------------------------------

// Retail: 0x062bd020
CFuse::CFuse(IDString const& nicknameIn, float lifetimeIn)
    : m_Nickname(nicknameIn)
    , m_LifetimeSec(lifetimeIn)
    , m_DeathFuse(false)
    , m_NeedsRandomize(false)
{
}

// Retail: 0x062bd960
CFuse::CFuse(CFuse const& other)
    : m_Nickname(other.m_Nickname)
    , m_LifetimeSec(other.m_LifetimeSec)
    , m_DeathFuse(other.m_DeathFuse)
    , m_NeedsRandomize(other.m_NeedsRandomize)
{
    // Burns are never copied. Every action is cloned (no null check) and inserted under
    // other's key rather than the clone's trigger time.
    for (std::multimap<float, CFuseAction*>::const_iterator it = other.m_Actions.begin();
         it != other.m_Actions.end(); ++it)
    {
        CFuseAction* clone = it->second->Clone();
        m_Actions.insert(std::pair<float const, CFuseAction*>(it->first, clone));
    }
}

// Retail: 0x062bd7e0
CFuse::~CFuse()
{
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end();
         ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    m_Actions.clear();
    m_Burns.clear();
}

// Retail: 0x062bd100
CFuse& CFuse::operator=(CFuse const& other)
{
    // Memberwise assignment: the CFuseAction pointers are shared, not cloned.
    m_Nickname = other.m_Nickname;
    m_LifetimeSec = other.m_LifetimeSec;
    m_DeathFuse = other.m_DeathFuse;
    if (&m_Actions != &other.m_Actions)
        m_Actions = other.m_Actions;
    m_NeedsRandomize = other.m_NeedsRandomize;
    if (&m_Burns != &other.m_Burns)
        m_Burns = other.m_Burns;
    return *this;
}

// Retail: 0x062bdb80
void CFuse::FreeActions()
{
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end();
         ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    m_Actions.clear();
}

// Retail: 0x062bdc50
bool CFuse::ReadFuseValues(INIReader& reader)
{
    // FreeActions is a virtual call. Always true; m_NeedsRandomize and the burn list are not
    // touched.
    FreeActions();
    m_Nickname.Clear();
    m_LifetimeSec = MINUS_ONE;
    m_DeathFuse = false;
    while (reader.ReadValue())
    {
        if (reader.IsValue("name"))
            m_Nickname.ID = CreateID(reader.GetValueString());
        else if (reader.IsValue("lifetime"))
            m_LifetimeSec = reader.GetValueFloat(0);
        else if (reader.IsValue("death_fuse"))
            m_DeathFuse = reader.GetValueBool(0);
    }
    return true;
}

// Retail: 0x062bd0f0
bool CFuse::IsBurning() const
{
    return !m_Burns.empty();
}

// Retail: 0x062bdcf0
bool CFuse::IsSpent() const
{
    // True for the first burn whose window is fully open (NaN fails).
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->Lower <= 0.0f && it->Upper >= 1.0f)
            return true;
    }
    return false;
}

// Retail: 0x062bdd30
bool CFuse::IsSpentAt(float t) const
{
    // False for t outside [0, 1] or NaN; then true for the first burn whose window holds t.
    if (!(t >= 0.0f))
        return false;
    if (!(t <= 1.0f))
        return false;
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->Lower <= t && t <= it->Upper)
            return true;
    }
    return false;
}

// Retail: 0x062bdd90
bool CFuse::IgniteAt(unsigned sourceID, unsigned short subObjID, float atTIn)
{
    // An existing burn with the same sub-object and ignition time refuses.
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->SubObjID == subObjID && it->IgniteT == atTIn)
            return false;
    }
    FuseBurn newBurn;
    newBurn.SourceID = sourceID;
    newBurn.SubObjID = subObjID;
    newBurn.IgniteT = atTIn;
    newBurn.Lower = atTIn;
    newBurn.Upper = atTIn;
    m_Burns.push_back(newBurn);
    return true;
}

// Retail: 0x062bde40
void CFuse::Burn(float dt)
{
    // The step is rounded to float. The first pass widens every window, clamped to [0, 1]
    // (compares on the unrounded values). The second triggers every action keyed in
    // [Lower, Upper] not yet triggered for the burn's sub-object.
    if (m_Burns.empty())
        return;
    float const step = (float)((double)dt / m_LifetimeSec);

    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        double const lowerX = (double)it->Lower - step;
        it->Lower = (lowerX < 0.0) ? 0.0f : (float)lowerX;
        double const upperX = (double)step + it->Upper;
        it->Upper = (upperX > 1.0) ? 1.0f : (float)upperX;
    }

    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(it->Lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(it->Upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (!action->IsTriggered(it->SubObjID))
                action->Trigger(it->SourceID, it->SubObjID);
        }
    }
}

// Retail: 0x062bdf50
bool CFuse::UnBurn(unsigned short subObjID, float atTIn)
{
    // The burn is removed, then every action in its window that reports itself triggered at
    // all (the no-argument IsTriggered) is untriggered for its sub-object. The removal comes
    // first because an ignite_fuse action whose chain leads back to this fuse unlights it again
    // from inside the loop; that inner call finds no burn and changes nothing.
    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->SubObjID != subObjID || !(it->IgniteT == atTIn))
            continue;

        FuseBurn const burn = *it;
        m_Burns.erase(it);

        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(burn.Lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(burn.Upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (action->IsTriggered())
                action->UnTrigger(burn.SubObjID);
        }
        return true;
    }
    return false;
}

// Retail: 0x062be040
void CFuse::Load() const
{
    // No null check.
    for (std::multimap<float, CFuseAction*>::const_iterator it = m_Actions.begin();
         it != m_Actions.end(); ++it)
        it->second->Load();
}

// Retail: 0x062be070
void CFuse::UnLoad() const
{
    // No null check.
    for (std::multimap<float, CFuseAction*>::const_iterator it = m_Actions.begin();
         it != m_Actions.end(); ++it)
        it->second->UnLoad();
}

// Retail: 0x062be0a0
void CFuse::RandomizeActions()
{
    // A randomizable action is erased, randomized and re-inserted under its new trigger time.
    if (!m_NeedsRandomize)
        return;

    std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin();
    while (it != m_Actions.end())
    {
        CFuseAction* action = it->second;
        if (action->ShouldRandomize())
        {
            it = m_Actions.erase(it);
            action->Randomize();
            m_Actions.insert(std::pair<float const, CFuseAction*>(action->GetTriggerTime(), action));
        }
        else
        {
            ++it;
        }
    }
    m_NeedsRandomize = false;
}

// Retail: 0x062be240
bool CFuse::OverrideLifetime(float newLifetime)
{
    // Only while no burn is live.
    if (!m_Burns.empty())
        return false;
    m_LifetimeSec = newLifetime;
    return true;
}

// ===========================================================================
// Explicit STL instantiation exported like retail's. Retail Common.dll exports all 47
// members of its VC6 std::vector<unsigned short>, the type of CFuseAction's
// sub-object id list. The element is a real unsigned short, not a VC6 wide character.
// Importing declaration: Fuse.h.
// ===========================================================================
template class COMMON_API std::vector<unsigned short>;
