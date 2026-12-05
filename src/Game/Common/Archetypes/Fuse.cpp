// Fuses: Fuse and FuseAction (lifetime, timed actions with per sub-object triggers, burn and
// unburn) and FuseDB, which remembers the fuse INI paths.
//
// The petal and weapon modifier databases that used to share this file are in PetalInterfaceDatabase.cpp
// and WeaponModDB.cpp.
//
// Retail: Common.dll, the Fuse classes.

#include "Common/Fuse.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath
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
    // FuseAction's "no range" m_AtTEnd and Fuse's default lifetime.
    float const MINUS_ONE = -1.0f;
    // .rdata:063997d0 = 2^-15, the rand() scale in FuseAction::Randomize.
    float const RAND_SCALE = 3.0517578125e-05f;
} // namespace

// ?m_FuseINIFiles@FuseDB@@1V?$list@U?$TString@$0BAE@@@...@std@@A (.data:063fc4c4; its
// dynamic initializer at .text:062be350 allocates the list head and registers the dtor).
std::list<FixedString<260>> FuseDB::s_FuseINIFiles;

void __cdecl FuseDB::AddFuseINIFile(char const* path)
{
    // .text:062be260. Nothing is opened or parsed here: the consumer modules read these files
    // themselves (freelancer.exe FUN_0052a7a0, Server.dll FUN_06cfd4b0).
    FixedString<260> stored;
    stored = path;
    s_FuseINIFiles.push_back(stored);
}

void __cdecl FuseDB::Shutdown()
{
    // .text:062be310
    s_FuseINIFiles.clear();
}

// ---------------------------------------------------------------------------
// FuseAction -- Common.dll .text:062bd3d0-062bd790 / 062bee90-062bef64.
// ---------------------------------------------------------------------------

CFuseAction::CFuseAction()
    : m_AtT(MINUS_ONE)
    , m_AtTEnd(MINUS_ONE)
    , m_RefCount(0)
    , m_Triggered(false)
{
    // .text:062bd3d0
}

CFuseAction::CFuseAction(CFuseAction const& other)
    : m_AtT(other.m_AtT)
    , m_AtTEnd(other.m_AtTEnd)
    , m_RefCount(other.m_RefCount)
    , m_Triggered(other.m_Triggered)
    , m_TriggeredSubObjs(other.m_TriggeredSubObjs)
{
    // .text:062bd460
}

CFuseAction::~CFuseAction()
{
    // .text:062bd400
}

CFuseAction& CFuseAction::operator=(CFuseAction const& other)
{
    // .text:062bd4e0: scalars unconditionally, the vector only when it is a different object.
    m_AtT = other.m_AtT;
    m_AtTEnd = other.m_AtTEnd;
    m_RefCount = other.m_RefCount;
    m_Triggered = other.m_Triggered;
    if (&m_TriggeredSubObjs != &other.m_TriggeredSubObjs)
        m_TriggeredSubObjs = other.m_TriggeredSubObjs;
    return *this;
}

int CFuseAction::Load()
{
    // .text:062bee90
    m_RefCount = m_RefCount + 1;
    return m_RefCount;
}

int CFuseAction::UnLoad()
{
    // .text:062beea0
    m_RefCount = m_RefCount - 1;
    return m_RefCount;
}

bool CFuseAction::IsTriggered() const
{
    // .text:06286e60 (ICF-shared with CEquip::IsActive).
    return m_Triggered;
}

bool CFuseAction::IsTriggered(unsigned short subObjID) const
{
    // .text:062bd6f0
    if (!m_Triggered)
        return false;
    std::vector<unsigned short>::const_iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    return it != m_TriggeredSubObjs.end();
}

void CFuseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // .text:062bd730. The source id is not used by the base class. The second find retail runs
    // after the insert has no side effect.
    (void)sourceID;
    m_Triggered = true;
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it == m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.insert(m_TriggeredSubObjs.end(), 1, subObjID);
}

void CFuseAction::UnTrigger(unsigned short subObjID)
{
    // .text:062bd790. The flag at +0x10 is left alone.
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
}

bool CFuseAction::ShouldRandomize() const
{
    // .text:062bd430: a bit-pattern compare with -1.0f.
    return m_AtTEnd != MINUS_ONE;
}

float CFuseAction::Randomize()
{
    // .text:062bef20. Unrounded until the final store.
    float const begin = m_AtT;
    float const end = m_AtTEnd;
    int const roll = rand();
    m_AtTEnd = MINUS_ONE;
    double const scaled = (double)roll * RAND_SCALE;
    double const span = (double)end - begin;
    m_AtT = (float)(scaled * span + begin);
    return m_AtT;
}

float CFuseAction::GetTriggerTime() const
{
    // .text:062bd450
    return m_AtT;
}

void CFuseAction::CopyArchProperties(CFuseAction const& other)
{
    // .text:062beeb0: copies the archetype part only -- +0x04 m_AtT and +0x08 m_AtTEnd.
    m_AtT = other.m_AtT;
    m_AtTEnd = other.m_AtTEnd;
}

bool CFuseAction::ReadFuseActionValue(INIReader& reader)
{
    // .text:062beed0: consumes only "at_t"; a non-empty value 1 makes it a random range.
    // Anything else -> false so the subclass handles it.
    if (!reader.IsValue("at_t"))
        return false;
    m_AtT = reader.GetValueFloat(0);
    if (!reader.IsValueEmpty(1))
        m_AtTEnd = reader.GetValueFloat(1);
    return true;
}

// ---------------------------------------------------------------------------
// Fuse -- Common.dll .text:062bd020-062be255.
// ---------------------------------------------------------------------------

CFuse::CFuse(IDString const& nicknameIn, float lifetimeIn)
    : m_Nickname(nicknameIn)
    , m_LifetimeSec(lifetimeIn)
    , m_DeathFuse(false)
    , m_NeedsRandomize(false)
{
    // .text:062bd020
}

CFuse::CFuse(CFuse const& other)
    : m_Nickname(other.m_Nickname)
    , m_LifetimeSec(other.m_LifetimeSec)
    , m_DeathFuse(other.m_DeathFuse)
    , m_NeedsRandomize(other.m_NeedsRandomize)
{
    // .text:062bd960. Ignitions are never copied. Retail's inlined FreeActions over the fresh
    // tree does nothing. Every action is cloned (no null check) and inserted under Other's key,
    // not the clone's trigger time.
    for (std::multimap<float, CFuseAction*>::const_iterator it = other.m_Actions.begin();
         it != other.m_Actions.end(); ++it)
    {
        CFuseAction* clone = it->second->Clone();
        m_Actions.insert(std::pair<float const, CFuseAction*>(it->first, clone));
    }
}

CFuse::~CFuse()
{
    // .text:062bd7e0
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end();
         ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    m_Actions.clear();
    m_Burns.clear();
}

CFuse& CFuse::operator=(CFuse const& other)
{
    // .text:062bd100, the compiler's memberwise assignment: the FuseAction pointers are shared,
    // not cloned (FUN_062be950).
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

void CFuse::FreeActions()
{
    // .text:062bdb80
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end();
         ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    m_Actions.clear();
}

bool CFuse::ReadFuseValues(INIReader& reader)
{
    // .text:062bdc50 (FreeActions through the vftable). Always true; +0x24 and the burn list
    // are not touched.
    FreeActions();
    m_Nickname.Clear();
    m_LifetimeSec = MINUS_ONE;
    m_DeathFuse = false;
    while (reader.ReadValue())
    {
        if (reader.IsValue("name"))
            m_Nickname.m_ID = CreateID(reader.GetValueString());
        else if (reader.IsValue("lifetime"))
            m_LifetimeSec = reader.GetValueFloat(0);
        else if (reader.IsValue("death_fuse"))
            m_DeathFuse = reader.GetValueBool(0);
    }
    return true;
}

bool CFuse::IsBurning() const
{
    // .text:062bd0f0
    return !m_Burns.empty();
}

bool CFuse::IsSpent() const
{
    // .text:062bdcf0: true for the first burn whose window is fully open (NaN fails).
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->lower <= 0.0f && it->upper >= 1.0f)
            return true;
    }
    return false;
}

bool CFuse::IsSpentAt(float t) const
{
    // .text:062bdd30: false for T outside [0, 1] or NaN; then true for the first burn whose
    // window holds T.
    if (!(t >= 0.0f))
        return false;
    if (!(t <= 1.0f))
        return false;
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->lower <= t && t <= it->upper)
            return true;
    }
    return false;
}

bool CFuse::IgniteAt(unsigned sourceID, unsigned short subObjID, float atTIn)
{
    // .text:062bdd90: an existing burn with the same sub-object and ignition time refuses.
    for (std::list<FuseBurn>::const_iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->subObjID == subObjID && it->igniteT == atTIn)
            return false;
    }
    FuseBurn newBurn;
    newBurn.sourceID = sourceID;
    newBurn.subObjID = subObjID;
    newBurn.igniteT = atTIn;
    newBurn.lower = atTIn;
    newBurn.upper = atTIn;
    m_Burns.push_back(newBurn);
    return true;
}

void CFuse::Burn(float dt)
{
    // .text:062bde40. Step is rounded to float. The first pass widens every window, clamped to
    // [0, 1] (unrounded compares). The second triggers every action keyed in [Lower, Upper]
    // (FUN_062becd0 / FUN_062bed30) not yet triggered for the burn's sub-object.
    if (m_Burns.empty())
        return;
    float const step = (float)((double)dt / m_LifetimeSec);

    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        double const lowerX = (double)it->lower - step;
        it->lower = (lowerX < 0.0) ? 0.0f : (float)lowerX;
        double const upperX = (double)step + it->upper;
        it->upper = (upperX > 1.0) ? 1.0f : (float)upperX;
    }

    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(it->lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(it->upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (!action->IsTriggered(it->subObjID))
                action->Trigger(it->sourceID, it->subObjID);
        }
    }
}

bool CFuse::UnBurn(unsigned short subObjID, float atTIn)
{
    // .text:062bdf50. Every action in the window that reports itself triggered at all (the
    // no-argument IsTriggered) is untriggered for SubObjId, then the burn is removed.
    for (std::list<FuseBurn>::iterator it = m_Burns.begin(); it != m_Burns.end(); ++it)
    {
        if (it->subObjID != subObjID || !(it->igniteT == atTIn))
            continue;

        std::multimap<float, CFuseAction*>::iterator first = m_Actions.lower_bound(it->lower);
        std::multimap<float, CFuseAction*>::iterator last = m_Actions.upper_bound(it->upper);
        for (std::multimap<float, CFuseAction*>::iterator actionIt = first; actionIt != last;
             ++actionIt)
        {
            CFuseAction* action = actionIt->second;
            if (action->IsTriggered())
                action->UnTrigger(it->subObjID);
        }

        m_Burns.erase(it);
        return true;
    }
    return false;
}

void CFuse::Load() const
{
    // .text:062be040, no null check.
    for (std::multimap<float, CFuseAction*>::const_iterator it = m_Actions.begin();
         it != m_Actions.end(); ++it)
        it->second->Load();
}

void CFuse::UnLoad() const
{
    // .text:062be070, no null check.
    for (std::multimap<float, CFuseAction*>::const_iterator it = m_Actions.begin();
         it != m_Actions.end(); ++it)
        it->second->UnLoad();
}

void CFuse::RandomizeActions()
{
    // .text:062be0a0: a randomizable action is erased (FUN_062be400 returns the successor),
    // randomized and re-inserted under its new trigger time.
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

bool CFuse::OverrideLifetime(float newLifetime)
{
    // .text:062be240: only while no burn is live.
    if (!m_Burns.empty())
        return false;
    m_LifetimeSec = newLifetime;
    return true;
}

// ===========================================================================
// Explicit STL instantiation exported like retail's. Retail Common.dll exports all 47
// members of its VC6 std::vector<unsigned short>, the type of FuseAction's
// sub-object id list (copy ctor 0x5d460, operator= 0x5d4e0). The element is a real
// unsigned short, not a VC6 wide character. Importing declaration: Fuse.h.
// ===========================================================================
template class COMMON_API std::vector<unsigned short>;
