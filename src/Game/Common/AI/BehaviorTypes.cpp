// The behavior type registry: the twenty-one behavior descriptors (id 0 "NULL" to id 20 "Delay"),
// BehaviorTypes::GetBehaviorID and GetBehaviorName, and the factory CreateBehavior.
//
// The descriptors register themselves by dynamic initialisation, so keep
// this file's globals together and in this order.
//
// Retail: Common.dll, class BehaviorTypes.

#include "Common/IObjInspectImpl.h"
#include "Behavior.h"

// The twenty-one concrete behavior classes the id 0..20 registry entries construct.
// BehaviorTypes' CreateBehavior() has to see every one of them, so this is the one
// translation unit that includes the whole family.
#include "AI/Behaviors/BuzzBehavior.h"
#include "AI/Behaviors/CruiseBehavior.h"
#include "AI/Behaviors/DelayBehavior.h"
#include "AI/Behaviors/DockBehavior.h"
#include "AI/Behaviors/DrasticEvadeBehavior.h"
#include "AI/Behaviors/EvadeBehavior.h"
#include "AI/Behaviors/FaceBehavior.h"
#include "AI/Behaviors/FleeBehavior.h"
#include "AI/Behaviors/FollowBehavior.h"
#include "AI/Behaviors/FormationBehavior.h"
#include "AI/Behaviors/FreeFlightBehavior.h"
#include "AI/Behaviors/GotoBehavior.h"
#include "AI/Behaviors/GuideBehavior.h"
#include "AI/Behaviors/IdleBehavior.h"
#include "AI/Behaviors/InstantTradeLaneBehavior.h"
#include "AI/Behaviors/LargeShipBehavior.h"
#include "AI/Behaviors/LaunchBehavior.h"
#include "AI/Behaviors/LootBehavior.h"
#include "AI/Behaviors/NullBehavior.h"
#include "AI/Behaviors/StrafeBehavior.h"
#include "AI/Behaviors/TrailBehavior.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstring>
#include <new>

// ============================================================================
// BehaviorTypes
// ============================================================================

// ----------------------------------------------------------------------------
// Behavior type registry.
//
// One static descriptor per behavior type registers itself at start-up: it stores its id and
// its name (at most 31 characters) and the name's length, then sets registry[id] to itself and
// increments the count.
//
// A descriptor answers GetTypeID(), CreateBehavior() and GetName(); only CreateBehavior()
// differs between the types. Each factory is `new (std::nothrow) T(typeID)`. Each type is a
// CBehaviorTypeDescImpl<T>, which adds no data and no new virtual function.
class CBehaviorTypeDesc;

// Variables local to this file.
namespace
{
    // The number of registered descriptors, and registry[id] = &descriptor, a fixed 21-entry
    // array. Static zero-initialisation clears both ahead of every dynamic initialiser in this
    // translation unit.
    int g_BehaviorCount;
    CBehaviorTypeDesc* g_BehaviorRegistry[0x15];
} // namespace

class CBehaviorTypeDesc
{
public:
    explicit CBehaviorTypeDesc(int inTypeID, char const* inName)
        : m_TypeID(inTypeID), m_NameLength(0)
    {
        int length = (int)strlen(inName);
        if (length > 0x1F)
            length = 0x1F;
        memcpy(m_Name, inName, (size_t)length);
        m_Name[length] = '\0';
        m_NameLength = length;
        g_BehaviorRegistry[m_TypeID] = this;
        ++g_BehaviorCount;
    }
    // No virtual destructor: the descriptors are statics and are never deleted.

    virtual int GetTypeID() const { return m_TypeID; }
    // Implemented by CBehaviorTypeDescImpl<T>, the only instances that register.
    virtual CBehavior* CreateBehavior() = 0;
    virtual char const* GetName() const { return m_Name; }

protected:
    int m_TypeID;

private:
    int m_NameLength;
    char m_Name[32];
};

// One C++ type per behavior type; it adds no data to CBehaviorTypeDesc.
//
// `new (std::nothrow)`: retail's MSVCRT `operator new` returns null on failure, and every
// factory body tests for it.
template <class BehaviorClassType>
class CBehaviorTypeDescImpl : public CBehaviorTypeDesc
{
public:
    CBehaviorTypeDescImpl(int inTypeID, char const* inName)
        : CBehaviorTypeDesc(inTypeID, inName)
    {
    }

    CBehavior* CreateBehavior() override
    {
        return new (std::nothrow) BehaviorClassType(m_TypeID);
    }
};

// Variables local to this file.
namespace
{
    // In id order.
    CBehaviorTypeDescImpl<CNullBehavior>             g_DescNull(BEHAVIOR_NULL, "NULL");
    CBehaviorTypeDescImpl<CBuzzBehavior>             g_DescBuzz(BEHAVIOR_BUZZ, "Buzz");
    CBehaviorTypeDescImpl<CGotoBehavior>             g_DescGoto(BEHAVIOR_GOTO, "Goto");
    CBehaviorTypeDescImpl<CTrailBehavior>            g_DescTrail(BEHAVIOR_TRAIL, "Trail");
    CBehaviorTypeDescImpl<CFleeBehavior>             g_DescFlee(BEHAVIOR_FLEE, "Flee");
    CBehaviorTypeDescImpl<CEvadeBehavior>            g_DescEvade(BEHAVIOR_EVADE, "Evade");
    CBehaviorTypeDescImpl<CIdleBehavior>             g_DescIdle(BEHAVIOR_IDLE, "Idle");
    CBehaviorTypeDescImpl<CDockBehavior>             g_DescDock(BEHAVIOR_DOCK, "Dock");
    CBehaviorTypeDescImpl<CLaunchBehavior>           g_DescLaunch(BEHAVIOR_LAUNCH, "Launch");
    CBehaviorTypeDescImpl<CInstantTradeLaneBehavior> g_DescItl(BEHAVIOR_INSTANT_TRADE_LANE, "InstantTradeLane");
    CBehaviorTypeDescImpl<CFormationBehavior>        g_DescFormation(BEHAVIOR_FORMATION, "Formation");
    CBehaviorTypeDescImpl<CLargeShipBehavior>        g_DescLargeShip(BEHAVIOR_LARGE_SHIP, "Large Ship (move)");
    CBehaviorTypeDescImpl<CCruiseBehavior>           g_DescCruise(BEHAVIOR_CRUISE, "Cruise");
    CBehaviorTypeDescImpl<CStrafeBehavior>           g_DescStrafe(BEHAVIOR_STRAFE, "Strafe");
    CBehaviorTypeDescImpl<CGuideBehavior>            g_DescGuide(BEHAVIOR_GUIDE, "Guide");
    CBehaviorTypeDescImpl<CFaceBehavior>             g_DescFace(BEHAVIOR_FACE, "Face");
    CBehaviorTypeDescImpl<CLootBehavior>             g_DescLoot(BEHAVIOR_LOOT, "Loot");
    CBehaviorTypeDescImpl<CFollowBehavior>           g_DescFollow(BEHAVIOR_FOLLOW, "Follow");
    CBehaviorTypeDescImpl<CDrasticEvadeBehavior>     g_DescDrasticEvade(BEHAVIOR_DRASTIC_EVADE, "DrasticEvade");
    CBehaviorTypeDescImpl<CFreeFlightBehavior>       g_DescFreeFlight(BEHAVIOR_FREE_FLIGHT, "FreeFlight");
    CBehaviorTypeDescImpl<CDelayBehavior>            g_DescDelay(BEHAVIOR_DELAY, "Delay");
} // namespace

// GetBehaviorName and CreateBehavior index the registry by id with no range test, as in the
// original: every id that reaches them is 0..20 (IBehaviorManager's CreateBehavior loop) or
// BEHAVIOR_NONE (handled by GetBehaviorName). An out-of-range id reads past the array.

// Retail: 0x062d1680
int __cdecl BehaviorTypes::GetBehaviorID(char const* name)
{
    // The count is re-read every pass; no null test on the entry; the entry's name goes first
    // to the compare.
    for (int i = 0; i < g_BehaviorCount; ++i)
    {
        if (CallDacomStricmp(g_BehaviorRegistry[i]->GetName(), name) == 0)
            return i;
    }
    return BEHAVIOR_NONE;
}

// Retail: 0x062d1650
char const* __cdecl BehaviorTypes::GetBehaviorName(int id)
{
    if (id == BEHAVIOR_NONE)
        return "BEHAVIOR_ID_NONE";
    CBehaviorTypeDesc* desc = g_BehaviorRegistry[id];
    if (desc == nullptr)
        return nullptr;
    return desc->GetName();
}

// Retail: 0x062d1630
CBehavior* __cdecl CreateBehavior(int typeID)
{
    CBehaviorTypeDesc* desc = g_BehaviorRegistry[typeID];
    if (desc == nullptr)
        return nullptr;
    return desc->CreateBehavior();
}
