// Parse, Matches and the save / load hooks of every mission trigger condition (Cnd_*) declared
// in MissionCnd.h.
//
// Retail: Content.dll.

#include "MissionCnd.h"
#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Universe/SystemInfo.h"
#include "MissionAct.h"
#include "MissionScript.h"
#include "NPCs/ContentNpcShip.h"            // CContentNpcShip : CContentShipBase (Cnd_InTradelane)
#include "NPCs/ContentShipBase.h"
#include "Bases/RTCScripts.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/GameObjectEvents.h"       // the records of controller messages 0x0d, 0x18, 0x39

#include <cmath>
#include <cstdlib>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // DAT_06fb4448 (raw 00 00 00 38) = 2^-15: rand() scale in Cnd_Timer::Parse.
    float const RAND_UNIT_SCALE = 1.0f / 32768.0f;

    // DAT_06fcefc8 (TU21 initializer LAB_06ebf730): CreateID(null), the default of the
    // Cnd_DistVecLbl and Cnd_LootAcquired label fields.
    unsigned int const NULL_ID = CreateID(nullptr);

    // DAT_06fcefc4..06fcefb4 (TU21 initializers 06ec4200-06ec4290): the state names
    // Cnd_WatchTrigger compares against.
    unsigned int const ID_STATE_ACTIVE = CreateID("ACTIVE");
    unsigned int const ID_STATE_INACTIVE = CreateID("INACTIVE");
    unsigned int const ID_STATE_COMPLETE = CreateID("COMPLETE");
    unsigned int const ID_STATE_ON = CreateID("ON");
    unsigned int const ID_STATE_OFF = CreateID("OFF");

    // FUN_06f49b00 followed by the mission's cached player state (+0x08, FUN_06f1ca50).
    CContentPlayerState* GetMissionPlayerState(CMissionScript* mission)
    {
        if (FindContentPlayerState(mission->PlayerID) == nullptr)
            return nullptr;
        return mission->PlayerState;
    }

    // Shared Parse of Cnd_BaseEnter/Cnd_BaseExit (FUN_06ebf770). "ANY" (DAT_06fb579c) is
    // case-sensitive.
    void ParseBaseCondition(INIReader& reader, unsigned int& baseID)
    {
        FixedString<0x20> name;
        name.Clear();
        name = reader.GetValueString(0);
        if (strcmp(name.Data, "ANY") != 0)
            pub::GetBaseID(baseID, name.Data);
    }

    // Shared Matches LAB_06ebf750 (Cnd_BaseEnter/Exit, Cnd_SpaceEnter/Exit): an unset id
    // matches anything.
    bool MatchesIDOrAny(unsigned int id, void const* eventParms)
    {
        if (eventParms == nullptr)
            return false;
        if ((id & ID_VALUE_MASK) == 0)
            return true;
        return *static_cast<unsigned int const*>(eventParms) == id;
    }

    // Shared Parse of Cnd_LocEnter/Cnd_LocExit (FUN_06ec2f70).
    void ParseLocationCondition(INIReader& reader, unsigned int& locationID, unsigned int& baseID)
    {
        pub::GetBaseID(baseID, reader.GetValueString(1));
        locationID = pub::GF::FindLocation(baseID, reader.GetValueString(0));
    }

    // Shared Matches of Cnd_LocEnter/Cnd_LocExit (FUN_06ec2fc0), on a LocationMessage.
    bool MatchesPlayerLocation(CMissionScript* mission, unsigned int locationID,
                               unsigned int baseID, void const* eventParms)
    {
        if (eventParms == nullptr)
            return false;
        if (FindContentPlayerState(mission->PlayerID) == nullptr)
            return false;
        CContentBase* const base = mission->PlayerState->GetBaseRecord();
        if (base == nullptr)
            return false;
        if (base->BaseID != baseID)
            return false;
        return locationID ==
            static_cast<pub::Controller::LocationMessage const*>(eventParms)->LocationID;
    }

    // Shared Parse of Cnd_CharSelect/Cnd_RumorHeard (FUN_06ebfa20).
    void ParseCharacterCondition(INIReader& reader, FixedString<0x20>& name, unsigned int& baseID,
                                 unsigned int& locationID)
    {
        name = reader.GetValueString(0);
        pub::GetBaseID(baseID, reader.GetValueString(2));
        locationID = pub::GF::FindLocation(baseID, reader.GetValueString(1));
    }

    // Shared Parse of Cnd_SpaceEnter/Cnd_SpaceExit (FUN_06ec1d00). "no_params" is
    // case-sensitive.
    void ParseSpaceCondition(INIReader& reader, unsigned int& systemID)
    {
        FixedString<0x40> name;
        name.Data[0] = '\0';
        name = reader.GetValueString(0);
        if (reader.IsValueEmpty(0))
            return;
        if (strcmp(name.Data, "no_params") == 0)
            return;
        pub::GetSystemID(systemID, reader.GetValueString(0));
    }

    // The three x87 square-if-positive idioms of the distance parsers differ only in how
    // they treat 0 and NaN.
    // Squared only when Value > 0.
    float SquareIfGreater(float value)
    {
        if (value > 0.0f)
            return value * value;
        return value;
    }

    // Squared when greater or unordered.
    float SquareUnlessLessOrEqual(float value)
    {
        if (!(value <= 0.0f))
            return value * value;
        return value;
    }

    // Squared when greater, equal or unordered.
    float SquareUnlessLess(float value)
    {
        if (!(value < 0.0f))
            return value * value;
        return value;
    }

    // Cnd_DistShip / Cnd_DistVec TickMode (+0x84 / +0x5c): when the timer runs.
    enum CndTickMode
    {
        CND_TICK_ALWAYS = 0,       // "TICK_ALWAYS"
        CND_TICK_TOWARDS = 1,      // "TICK_TOWARDS": while the distance does not grow
        CND_TICK_AWAY = 2,         // "TICK_AWAY": while it does not shrink
    };

    // Cnd_DistShip / Cnd_DistVec: a missing or unknown slot leaves the mode unchanged.
    void ParseTickMode(INIReader& reader, unsigned int slot, int& tickMode)
    {
        if (reader.IsValueEmpty(slot))
            return;
        if (_stricmp("TICK_AWAY", reader.GetValueString(slot)) == 0)
        {
            tickMode = CND_TICK_AWAY;
            return;
        }
        if (_stricmp("TICK_TOWARDS", reader.GetValueString(slot)) == 0)
        {
            tickMode = CND_TICK_TOWARDS;
            return;
        }
        if (_stricmp("TICK_ALWAYS", reader.GetValueString(slot)) == 0)
            tickMode = CND_TICK_ALWAYS;
    }

    // Shared tail of Cnd_DistShip / Cnd_DistVec Matches. DistanceSq is the float the x87 sum
    // was stored to.
    bool TickDistanceCondition(float distanceSq, float limitSq, unsigned char inside,
                               float& tickTimer, float tickInterval, int tickMode,
                               float& lastDistanceSq, float deltaSeconds)
    {
        // Out of range (and unordered) reloads the timer and fails.
        bool const inRange = (inside != 0) ? (distanceSq < limitSq) : (distanceSq > limitSq);
        if (!inRange)
        {
            tickTimer = tickInterval;
            return false;
        }
        double const delta = (double)distanceSq - (double)lastDistanceSq;
        lastDistanceSq = distanceSq;
        bool tick = false;
        if (tickMode == CND_TICK_ALWAYS)
            tick = true;
        // TICK_TOWARDS ticks when the distance did not grow.
        else if (delta <= 0.0 && tickMode == CND_TICK_TOWARDS)
            tick = true;
        // TICK_AWAY ticks when it did not shrink.
        else if (delta >= 0.0 && tickMode == CND_TICK_AWAY)
            tick = true;
        if (tick)
            tickTimer -= deltaSeconds;
        return tickTimer <= 0.0f;
    }

    // FUN_06f1d430 (TU38): non-empty and starts with a digit or '-'.
    bool IsNumericToken(char const* text)
    {
        if (text == nullptr)
            return false;
        char const first = text[0];
        if (first == '\0')
            return false;
        if (first >= '0' && first <= '9')
            return true;
        return first == '-';
    }
} // namespace

// Inlined in FUN_06ebb850 and the Cnd_* ctors.
CCnd::CCnd(CMissionScript* inMission)
    : m_Mission(inMission)
    , m_TriggerID(0)
{
}

// Retail: 0x06ebf6d0
CCnd::~CCnd()
{
}

// Retail: 0x06ebf720
void CCnd::OnActivate()
{
}

// Retail: 0x06ebf720
void CCnd::OnMissionEnd()
{
}

// Retail: 0x06ebf6f0
void CCnd::Save(FILE* /*File*/)
{
}

// Retail: 0x06ebf6f0
void CCnd::Load(INIReader* /*Reader*/)
{
}

// Retail: 0x06ebf700
void CCnd::SetTriggerID(unsigned int id)
{
    m_TriggerID = id;
}

// ---------------------------------------------------------------------------------------
// Cnd_BaseEnter / Cnd_BaseExit
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndBaseEnter::CCndBaseEnter(CMissionScript* inMission)
    : CCnd(inMission)
    , m_BaseID(0)
{
}

// Retail: 0x06ebf770
void CCndBaseEnter::Parse(INIReader& reader)
{
    ParseBaseCondition(reader, m_BaseID);
}

// Parms = {base id, ...}.
// Retail: 0x06ebf750
bool CCndBaseEnter::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesIDOrAny(m_BaseID, eventParms);
}

// Inlined in FUN_06ebb850.
CCndBaseExit::CCndBaseExit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_BaseID(0)
{
}

// Retail: 0x06ebf770
void CCndBaseExit::Parse(INIReader& reader)
{
    ParseBaseCondition(reader, m_BaseID);
}

// Retail: 0x06ebf750
bool CCndBaseExit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesIDOrAny(m_BaseID, eventParms);
}

// ---------------------------------------------------------------------------------------
// Cnd_CargoScanned
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndCargoScanned::CCndCargoScanned(CMissionScript* inMission)
    : CCnd(inMission)
    , m_ScannerID(0)
    , m_ScannedID(0)
{
    m_ScannerLabel.Clear();
    m_ScannedLabel.Clear();
}

// Only when slots 0 and 1 are both present.
// Retail: 0x06ebf810
void CCndCargoScanned::Parse(INIReader& reader)
{
    if (reader.IsValueEmpty(0))
        return;
    if (reader.IsValueEmpty(1))
        return;
    m_ScannerLabel = reader.GetValueString(0);
    m_ScannedLabel = reader.GetValueString(1);
}

// FUN_06ebf940. A label "none" (DAT_06fb57a0, case-sensitive)
// is not resolved; unresolved ids are looked up lazily (GetLabelShipID = FUN_06f15940).
bool CCndCargoScanned::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    bool scannerMissing = false;
    if (strcmp(m_ScannerLabel.Data, "none") != 0 && (m_ScannerID & ID_VALUE_MASK) == 0)
    {
        m_ScannerID = m_Mission->GetLabelShipID(&m_ScannerLabel);
        if ((m_ScannerID & ID_VALUE_MASK) == 0)
            scannerMissing = true;
    }
    if (strcmp(m_ScannedLabel.Data, "none") != 0 && (m_ScannedID & ID_VALUE_MASK) == 0)
    {
        m_ScannedID = m_Mission->GetLabelShipID(&m_ScannedLabel);
        if ((m_ScannedID & ID_VALUE_MASK) == 0)
            return false;
    }
    if (scannerMissing)
        return false;
    pub::Controller::CargoScannedMessage const* scan =
        static_cast<pub::Controller::CargoScannedMessage const*>(eventParms);
    bool const scannerMatch = m_ScannerID == scan->ScannerID;
    bool const scannedMatch = m_ScannedID == scan->ScannedID;
    if ((m_ScannerID & ID_VALUE_MASK) != 0 && (m_ScannedID & ID_VALUE_MASK) != 0)
        return scannerMatch && scannedMatch;
    if ((m_ScannerID & ID_VALUE_MASK) == 0)
        return false;
    return scannerMatch;
}

// Retail: 0x06ebf8f0
void CCndCargoScanned::OnActivate()
{
    if (strcmp(m_ScannerLabel.Data, "none") != 0)
        m_ScannerID = m_Mission->GetLabelShipID(&m_ScannerLabel);
    if (strcmp(m_ScannedLabel.Data, "none") != 0)
        m_ScannedID = m_Mission->GetLabelShipID(&m_ScannedLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_CharSelect
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndCharSelect::CCndCharSelect(CMissionScript* inMission)
    : CCnd(inMission)
    , m_LocationID(0)
    , m_BaseID(0)
{
    m_Character.Clear();
}

// Retail: 0x06ebfa20
void CCndCharSelect::Parse(INIReader& reader)
{
    ParseCharacterCondition(reader, m_Character, m_BaseID, m_LocationID);
}

// FUN_06ebfac0 (FindRoomState = FUN_06eac110, FindCharacter = FUN_06eac240).
bool CCndCharSelect::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    // No null test on this base record, as in retail; the second lookup below is the tested
    // one.
    if (m_Mission->PlayerState->GetBaseRecord()->BaseID != m_BaseID)
        return false;
    // The mission's current location is +0x308.
    if (m_LocationID != m_Mission->GetCurrentLocationID())
        return false;
    CContentBase* const base = m_Mission->PlayerState->GetBaseRecord();
    if (base == nullptr)
        return false;
    unsigned int const locationID = m_Mission->GetCurrentLocationID();
    BaseRoomState* const room = base->FindRoomState(&locationID);
    if (room == nullptr)
        return false;
    BarCharacterList::iterator found;
    if (!room->FindCharacter(&m_Character, m_Mission->PlayerID, &found))
        return false;
    return found->CharacterID ==
        static_cast<pub::Controller::BarCharacterSelectMessage const*>(eventParms)->CharacterID;
}

// ---------------------------------------------------------------------------------------
// Cnd_CommComplete
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndCommComplete::CCndCommComplete(CMissionScript* inMission)
    : CCnd(inMission)
    , m_CommID(0)
    , m_SourceObjID(0)
{
    m_SourceLabel.Clear();
}

// Retail: 0x06ec0ee0
void CCndCommComplete::Parse(INIReader& reader)
{
    m_CommID = pub::GetNicknameID(reader.GetValueString(0));
    if (!reader.IsValueEmpty(1))
        m_SourceLabel = reader.GetValueString(1);
}

// The line's last text and, with a source label, its speaker.
// Retail: 0x06ec0f90
bool CCndCommComplete::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::CommCompleteMessage const* done =
        static_cast<pub::Controller::CommCompleteMessage const*>(eventParms);
    if (m_SourceLabel.Length == 0)
        return done->LastTextID == m_CommID;
    m_SourceObjID = m_Mission->GetLabelShipID(&m_SourceLabel);
    if ((m_SourceObjID & ID_VALUE_MASK) == 0)
        return false;
    if (done->LastTextID != m_CommID)
        return false;
    return done->SpeakerID == m_SourceObjID;
}

// Retail: 0x06ec0f70
void CCndCommComplete::OnActivate()
{
    if (m_SourceLabel.Length != 0)
        m_SourceObjID = m_Mission->GetLabelShipID(&m_SourceLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_CmpToPlane
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndCmpToPlane::CCndCmpToPlane(CMissionScript* inMission)
    : CCnd(inMission)
    , m_PlaneA(0.0f)
    , m_PlaneB(0.0f)
    , m_PlaneC(0.0f)
    , m_PlaneD(0.0f)
    , m_Side(CND_PLANE_INSIDE)
    , m_ObjectID(0)
{
    m_ObjectLabel.Clear();
}

// Retail: 0x06ec0ff0
void CCndCmpToPlane::Parse(INIReader& reader)
{
    if (_stricmp("inside", reader.GetValueString(0)) == 0)
        m_Side = CND_PLANE_INSIDE;
    else if (_stricmp("outside", reader.GetValueString(0)) == 0)
        m_Side = CND_PLANE_OUTSIDE;
    m_ObjectLabel = reader.GetValueString(1);
    m_PlaneA = reader.GetValueFloat(2);
    m_PlaneB = reader.GetValueFloat(3);
    m_PlaneC = reader.GetValueFloat(4);
    m_PlaneD = reader.GetValueFloat(5);
}

// Below the plane matches "inside", above it "outside"; on the plane (or NaN)
// neither.
// Retail: 0x06ec10e0
bool CCndCmpToPlane::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    CContentPlayerState* player = GetMissionPlayerState(m_Mission);
    if (player == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    if ((m_ObjectID & ID_VALUE_MASK) == 0)
        m_ObjectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
    if ((m_ObjectID & ID_VALUE_MASK) == 0)
        return false;
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(m_ObjectID, position, orientation) != 0)
        return false;
    float const value = position.z * m_PlaneC + position.y * m_PlaneB + position.x * m_PlaneA + m_PlaneD;
    if (0.0f > value && m_Side == CND_PLANE_INSIDE)
        return true;
    if (0.0f < value)
        return m_Side == CND_PLANE_OUTSIDE;
    return false;
}

// Retail: 0x06ec10c0
void CCndCmpToPlane::OnActivate()
{
    m_ObjectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_Destroyed
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850; +0x10 takes a register that holds -1 at that point.
CCndDestroyed::CCndDestroyed(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Count(0)
    , m_Needed(-1)
    , m_Label(0)
    , m_KillerObjID(0)
    , m_Mode(CND_DESTROYED_ALL_IGNORE_LANDING)
{
    m_KillerLabel.Clear();
}

// Retail: 0x06ec0b90
void CCndDestroyed::Parse(INIReader& reader)
{
    m_Label = CreateID(reader.GetValueString(0));
    // The count is taken only when >= -1.
    if (!reader.IsValueEmpty(1) && reader.GetValueInt(1) >= -1)
        m_Needed = reader.GetValueInt(1);
    if (!reader.IsValueEmpty(2))
    {
        char const* modeName = reader.GetValueString(2);
        if (_stricmp(modeName, "EXPLODE") == 0)
            m_Mode = CND_DESTROYED_EXPLODE;
        else if (_stricmp(modeName, "SILENT") == 0)
            m_Mode = CND_DESTROYED_SILENT;
        else if (_stricmp(modeName, "ALL") == 0)
            m_Mode = CND_DESTROYED_ALL;
        else if (_stricmp(modeName, "ALL_IGNORE_LANDING") == 0)
            m_Mode = CND_DESTROYED_ALL_IGNORE_LANDING;
    }
    if (!reader.IsValueEmpty(3))
        m_KillerLabel = reader.GetValueString(3);
}

// The event is an ObjectDestroyedMessage.
// Retail: 0x06ec0cf0
bool CCndDestroyed::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    ObjectDestroyedMessage const* destroyed =
        static_cast<ObjectDestroyedMessage const*>(eventParms);
    // A different destroy type only passes for ALL, or for ALL_IGNORE_LANDING while the
    // player has a ship.
    if (destroyed->Kind != m_Mode && m_Mode != CND_DESTROYED_ALL)
    {
        if (m_Mission->PlayerState->GetShipObject() == nullptr)
            return false;
        if (m_Mode != CND_DESTROYED_ALL_IGNORE_LANDING)
            return false;
    }
    if (!m_Mission->HasObjectLabel(destroyed->ObjID, &m_Label))
        return false;
    if (m_KillerLabel.Length != 0 && (m_KillerObjID & ID_VALUE_MASK) == 0)
        m_KillerObjID = m_Mission->GetLabelShipID(&m_KillerLabel);
    if ((m_KillerObjID & ID_VALUE_MASK) != 0 && m_KillerObjID != destroyed->KillerID)
        return false;
    if (m_Needed == -1)
    {
        // Retail takes the equal_range in the mission +0xec multimap: true unless more than
        // one entry is left.
        return m_Mission->LabelObjects.count(m_Label) <= 1;
    }
    ++m_Count;
    return m_Count == m_Needed;
}

// Retail: 0x06ec0cc0
void CCndDestroyed::OnActivate()
{
    m_Count = 0;
    if (m_KillerLabel.Length != 0)
        m_KillerObjID = m_Mission->GetLabelShipID(&m_KillerLabel);
}

// Retail: 0x06ec0e70
void CCndDestroyed::Save(FILE* file)
{
    fprintf(file, "Cnd_Destroyed = %d\n", m_Count);
}

// Retail: 0x06ec0e90
void CCndDestroyed::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_Destroyed"))
            m_Count = reader->GetValueInt(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_DistCircle
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850 (no "" assignment).
CCndDistCircle::CCndDistCircle(CMissionScript* inMission)
    : CCnd(inMission)
    , m_CircleObjID(0)
    , m_Radius(0.0f)
    , m_PlaneOffset(0.0f)
{
    m_ObjectLabel.Clear();
    m_CircleObj.Clear();
    m_LastPosition.x = m_LastPosition.y = m_LastPosition.z = 0.0f;
    m_CircleCenter.x = m_CircleCenter.y = m_CircleCenter.z = 0.0f;
    m_Normal.x = m_Normal.y = m_Normal.z = 0.0f;
}

// Retail: 0x06ec0360
void CCndDistCircle::Parse(INIReader& reader)
{
    m_ObjectLabel = reader.GetValueString(0);
    m_CircleObj = reader.GetValueString(1);
}

// True when the object's move since the last tick crosses the circle's plane
// in the axis direction, within Radius of the circle centre.
// Retail: 0x06ec0530
bool CCndDistCircle::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    unsigned int const objectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    if ((objectID & ID_VALUE_MASK) == 0)
        return false;
    // Retail copies its stack vector into +0x78 even when GetLocation fails; the port starts
    // it at zero instead of an indeterminate value.
    Vector position;
    position.x = position.y = position.z = 0.0f;
    Matrix orientation;
    bool result = false;
    if (pub::SpaceObj::GetLocation(objectID, position, orientation) == 0)
    {
        double const dx = (double)position.x - m_LastPosition.x;
        double const dy = (double)position.y - m_LastPosition.y;
        double const dz = (double)position.z - m_LastPosition.z;
        // A move parallel to the plane fails.
        double const denom = dy * m_Normal.y + dz * m_Normal.z + dx * m_Normal.x;
        if (!(denom == 0.0))
        {
            double const param = ((double)position.y * m_Normal.y +
                                  (double)position.z * m_Normal.z +
                                  (double)position.x * m_Normal.x + m_PlaneOffset) /
                                 denom;
            // The move direction, normalised (dz goes through a float).
            float const dzFloat = (float)dz;
            double const length = sqrt(dz * dzFloat + dx * dx + dy * dy);
            float const invLength = (float)(1.0 / length);
            float const dirX = (float)(dx * invLength);
            float const dirY = (float)(dy * invLength);
            float const dirZ = (float)((double)dzFloat * invLength);
            if (0.0 < param && param < 1.0)
            {
                double const along = (double)dirZ * m_Normal.z +
                                     (double)dirY * m_Normal.y +
                                     (double)dirX * m_Normal.x;
                if (along > 0.0)
                {
                    double const cx = (double)m_CircleCenter.x - position.x;
                    double const cy = (double)m_CircleCenter.y - position.y;
                    double const cz = (double)m_CircleCenter.z - position.z;
                    if (sqrt(cz * cz + cx * cx + cy * cy) < m_Radius)
                        result = true;
                }
            }
        }
    }
    m_LastPosition = position;
    return result;
}

// Retail: 0x06ec0410
void CCndDistCircle::OnActivate()
{
    m_CircleObjID = pub::GetNicknameID(m_CircleObj.Data);
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_CircleObjID, m_CircleCenter, orientation);
    Vector forward;
    forward = {0.0f, 0.0f, -1.0f};
    // TransformMatrix is engine vtbl +0x2c.
    Vector axis;
    ContentMathEngine()->TransformMatrix(axis, orientation, forward);
    m_Normal = axis;
    // (x*x + y*y) + z*z, 1/sqrt kept on the x87 stack.
    double const invLength =
        1.0 / sqrt((double)m_Normal.x * m_Normal.x +
                   (double)m_Normal.y * m_Normal.y +
                   (double)m_Normal.z * m_Normal.z);
    m_Normal.x = (float)(invLength * m_Normal.x);
    m_Normal.y = (float)(invLength * m_Normal.y);
    m_Normal.z = (float)(invLength * m_Normal.z);
    m_PlaneOffset = (float)(-((double)m_CircleCenter.z * m_Normal.z +
                                       (double)m_CircleCenter.y * m_Normal.y +
                                       (double)m_CircleCenter.x * m_Normal.x));
    // GetRadius overwrites the centre (+0x84) after the plane offset is taken.
    pub::SpaceObj::GetRadius(m_CircleObjID, m_Radius, m_CircleCenter);
    unsigned int const objectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
    if ((objectID & ID_VALUE_MASK) != 0)
    {
        Matrix objectOrientation;
        pub::SpaceObj::GetLocation(objectID, m_LastPosition, objectOrientation);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_DistShip
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndDistShip::CCndDistShip(CMissionScript* inMission)
    : CCnd(inMission)
    , m_DistanceSq(0.0f)
    , m_Inside(0)
    , m_TickTimer(0.0f)
    , m_TickInterval(0.0f)
    , m_TickMode(CND_TICK_ALWAYS)
    , m_LastDistanceSq(0.0f)
    , m_ObjectAID(0)
    , m_ObjectBID(0)
{
    m_ObjectA.Clear();
    m_ObjectB.Clear();
}

// Retail: 0x06ec0720
void CCndDistShip::Parse(INIReader& reader)
{
    char const* sideName = reader.GetValueString(0);
    if (_stricmp(sideName, "inside") == 0)
        m_Inside = 1;
    else if (_stricmp(sideName, "outside") == 0)
        m_Inside = 0;
    m_ObjectA = reader.GetValueString(1);
    m_ObjectB = reader.GetValueString(2);
    m_DistanceSq = SquareIfGreater(reader.GetValueFloat(3));
    if (!reader.IsValueEmpty(4) && reader.GetValueFloat(4) > 0.0f)
        m_TickInterval = reader.GetValueFloat(4);
    ParseTickMode(reader, 5, m_TickMode);
}

// Parms: the frame time (float). Both ids are re-resolved every tick.
// Retail: 0x06ec0930
bool CCndDistShip::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    m_ObjectAID = m_Mission->GetLabelObjectID(&m_ObjectA);
    if ((m_ObjectAID & ID_VALUE_MASK) == 0)
        return false;
    Vector positionA;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(m_ObjectAID, positionA, orientation) != 0)
        return false;
    m_ObjectBID = m_Mission->GetLabelObjectID(&m_ObjectB);
    if ((m_ObjectBID & ID_VALUE_MASK) == 0)
        return false;
    Vector positionB;
    if (pub::SpaceObj::GetLocation(m_ObjectBID, positionB, orientation) != 0)
        return false;
    // Both objects must be in the same system (GetSystem results ignored).
    unsigned int systemA = 0;
    unsigned int systemB = 0;
    pub::SpaceObj::GetSystem(m_ObjectAID, systemA);
    pub::SpaceObj::GetSystem(m_ObjectBID, systemB);
    if (systemA != systemB)
        return false;
    // (dz*dz + dy*dy) + dx*dx on the x87 stack, stored as float.
    double const dx = (double)positionA.x - (double)positionB.x;
    double const dy = (double)positionA.y - (double)positionB.y;
    double const dz = (double)positionA.z - (double)positionB.z;
    float const currentSq = (float)(dz * dz + dy * dy + dx * dx);
    return TickDistanceCondition(currentSq, m_DistanceSq, m_Inside, m_TickTimer, m_TickInterval,
                                 m_TickMode, m_LastDistanceSq,
                                 *static_cast<float const*>(eventParms));
}

// Retail: 0x06ec08e0
void CCndDistShip::OnActivate()
{
    if (m_ObjectA.Length != 0)
        m_ObjectAID = m_Mission->GetLabelObjectID(&m_ObjectA);
    if (m_ObjectB.Length != 0)
        m_ObjectBID = m_Mission->GetLabelObjectID(&m_ObjectB);
    m_TickTimer = m_TickInterval;
    m_LastDistanceSq = 0.0f;
}

// Retail: 0x06ec0b00
void CCndDistShip::Save(FILE* file)
{
    fprintf(file, "Cnd_DistShip = %f, %f\n", (double)m_TickTimer,
            (double)m_LastDistanceSq);
}

// Retail: 0x06ec0b30
void CCndDistShip::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_DistShip"))
        {
            m_TickTimer = reader->GetValueFloat(0);
            m_LastDistanceSq = reader->GetValueFloat(1);
        }
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_DistVec
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndDistVec::CCndDistVec(CMissionScript* inMission)
    : CCnd(inMission)
    , m_PositionX(0.0f)
    , m_PositionY(0.0f)
    , m_PositionZ(0.0f)
    , m_DistanceSq(0.0f)
    , m_Inside(0)
    , m_TickTimer(0.0f)
    , m_TickInterval(0.0f)
    , m_TickMode(CND_TICK_ALWAYS)
    , m_LastDistanceSq(0.0f)
    , m_ObjectID(0)
{
    m_ObjectLabel.Clear();
}

// Retail: 0x06ebfb60
void CCndDistVec::Parse(INIReader& reader)
{
    char const* sideName = reader.GetValueString(0);
    if (_stricmp(sideName, "inside") == 0)
        m_Inside = 1;
    else if (_stricmp(sideName, "outside") == 0)
        m_Inside = 0;
    m_ObjectLabel = reader.GetValueString(1);
    m_PositionX = reader.GetValueFloat(2);
    m_PositionY = reader.GetValueFloat(3);
    m_PositionZ = reader.GetValueFloat(4);
    m_DistanceSq = SquareUnlessLessOrEqual(reader.GetValueFloat(5));
    if (!reader.IsValueEmpty(6) && reader.GetValueFloat(6) >= 0.0f)
        m_TickInterval = reader.GetValueFloat(6);
    ParseTickMode(reader, 7, m_TickMode);
}

// LAB_06ebfd20. Parms: the frame time (float). The id is re-resolved every tick with
// FUN_06f15b90 (OnActivate uses FUN_06f15940).
bool CCndDistVec::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    m_ObjectID = m_Mission->GetLabelObjectID(&m_ObjectLabel);
    if ((m_ObjectID & ID_VALUE_MASK) == 0)
        return false;
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(m_ObjectID, position, orientation) != 0)
        return false;
    // (dz*dz + dx*dx) + dy*dy on the x87 stack, stored as float.
    double const dx = (double)position.x - (double)m_PositionX;
    double const dy = (double)position.y - (double)m_PositionY;
    double const dz = (double)position.z - (double)m_PositionZ;
    float const currentSq = (float)(dz * dz + dx * dx + dy * dy);
    return TickDistanceCondition(currentSq, m_DistanceSq, m_Inside, m_TickTimer, m_TickInterval,
                                 m_TickMode, m_LastDistanceSq,
                                 *static_cast<float const*>(eventParms));
}

// Retail: 0x06ebfcf0
void CCndDistVec::OnActivate()
{
    if (m_ObjectLabel.Length != 0)
        m_ObjectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
    m_TickTimer = m_TickInterval;
    m_LastDistanceSq = 0.0f;
}

// Retail: 0x06ebfe60
void CCndDistVec::Save(FILE* file)
{
    fprintf(file, "Cnd_DistVec = %f, %f\n", (double)m_TickTimer,
            (double)m_LastDistanceSq);
}

// Retail: 0x06ebfe90
void CCndDistVec::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_DistVec"))
        {
            m_TickTimer = reader->GetValueFloat(0);
            m_LastDistanceSq = reader->GetValueFloat(1);
        }
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_DistVecLbl
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndDistVecLbl::CCndDistVecLbl(CMissionScript* inMission)
    : CCnd(inMission)
    , m_PositionX(0.0f)
    , m_PositionY(0.0f)
    , m_PositionZ(0.0f)
    , m_Label(NULL_ID)
    , m_DistanceSq(0.0f)
    , m_Inside(0)
    , m_Any(0)
    , m_TickTimer(0.0f)
    , m_TickInterval(0.0f)
{
}

// Retail: 0x06ebfef0
void CCndDistVecLbl::Parse(INIReader& reader)
{
    char const* sideName = reader.GetValueString(0);
    if (_stricmp(sideName, "inside") == 0)
        m_Inside = 1;
    else if (_stricmp(sideName, "outside") == 0)
        m_Inside = 0;
    m_Any = (_stricmp(reader.GetValueString(1), "any") == 0) ? 1 : 0;
    m_Label = CreateID(reader.GetValueString(2));
    m_PositionX = reader.GetValueFloat(3);
    m_PositionY = reader.GetValueFloat(4);
    m_PositionZ = reader.GetValueFloat(5);
    m_DistanceSq = SquareUnlessLessOrEqual(reader.GetValueFloat(6));
    if (!reader.IsValueEmpty(7) && reader.GetValueFloat(7) >= 0.0f)
        m_TickInterval = reader.GetValueFloat(7);
}

// Parms: the frame time (float).
// Retail: 0x06ec0280
bool CCndDistVecLbl::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    float const deltaSeconds = *static_cast<float const*>(eventParms);
    if (m_Any != 0)
        return MatchesAny(deltaSeconds);
    return MatchesAll(deltaSeconds);
}

// Each labelled object whose location is known either reloads the timer (out
// of range) or ticks it; the first tick that reaches <= 0 wins.
// Retail: 0x06ec0000
bool CCndDistVecLbl::MatchesAny(float deltaSeconds)
{
    typedef std::multimap<unsigned int, unsigned int>::const_iterator MemberIterator;
    MemberIterator it = m_Mission->LabelObjects.lower_bound(m_Label);
    while (it != m_Mission->LabelObjects.upper_bound(m_Label))
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(it->second, position, orientation) == 0)
        {
            // (dz*dz + dx*dx) + dy*dy, kept on the x87 stack.
            double const dx = (double)position.x - (double)m_PositionX;
            double const dy = (double)position.y - (double)m_PositionY;
            double const dz = (double)position.z - (double)m_PositionZ;
            double const currentSq = dz * dz + dx * dx + dy * dy;
            bool const inRange = (m_Inside != 0) ? (currentSq < m_DistanceSq) : (currentSq > m_DistanceSq);
            if (inRange)
            {
                m_TickTimer -= deltaSeconds;
                if (m_TickTimer <= 0.0f)
                    return true;
            }
            else
            {
                m_TickTimer = m_TickInterval;
            }
        }
        ++it;
    }
    return false;
}

// Counts the objects in range, then the whole equal_range; ticks only when
// the two counts agree (an empty range ticks), else reloads the timer.
// Retail: 0x06ec0110
bool CCndDistVecLbl::MatchesAll(float deltaSeconds)
{
    typedef std::multimap<unsigned int, unsigned int>::const_iterator MemberIterator;
    int inRange = 0;
    MemberIterator it = m_Mission->LabelObjects.lower_bound(m_Label);
    while (it != m_Mission->LabelObjects.upper_bound(m_Label))
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(it->second, position, orientation) == 0)
        {
            // (dz*dz + dy*dy) + dx*dx, kept on the x87 stack.
            double const dx = (double)position.x - (double)m_PositionX;
            double const dy = (double)position.y - (double)m_PositionY;
            double const dz = (double)position.z - (double)m_PositionZ;
            double const currentSq = dz * dz + dy * dy + dx * dx;
            bool const inRangeFlag = (m_Inside != 0) ? (currentSq < m_DistanceSq) : (currentSq > m_DistanceSq);
            if (inRangeFlag)
                ++inRange;
        }
        ++it;
    }
    int const total = (int)m_Mission->LabelObjects.count(m_Label);
    if (inRange != total)
    {
        m_TickTimer = m_TickInterval;
        return false;
    }
    m_TickTimer -= deltaSeconds;
    return m_TickTimer <= 0.0f;
}

// Retail: 0x06ebfff0
void CCndDistVecLbl::OnActivate()
{
    m_TickTimer = m_TickInterval;
}

// Retail: 0x06ec02f0
void CCndDistVecLbl::Save(FILE* file)
{
    fprintf(file, "Cnd_DistVecLbl = %f\n", (double)m_TickTimer);
}

// Retail: 0x06ec0310
void CCndDistVecLbl::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_DistVecLbl"))
            m_TickTimer = reader->GetValueFloat(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_EncLaunched
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndEncLaunched::CCndEncLaunched(CMissionScript* inMission)
    : CCnd(inMission)
    , m_EncounterID(0)
{
}

// FUN_06ec7900 (shared with Act_ActTrig / Act_DeactTrig / Act_NagOff).
void CCndEncLaunched::Parse(INIReader& reader)
{
    m_EncounterID = CreateID(reader.GetValueString(0));
}

// True when the id is in the launched list.
// Retail: 0x06ec25d0
bool CCndEncLaunched::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    std::list<unsigned int> const* launched = static_cast<std::list<unsigned int> const*>(eventParms);
    std::list<unsigned int>::const_iterator it = launched->begin();
    for (; it != launched->end(); ++it)
    {
        if (*it == m_EncounterID)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------
// Cnd_HasMsn
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850 (+0x0c not set).
CCndHasMsn::CCndHasMsn(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Wanted(0)
{
}

// Case-sensitive; anything else leaves the field.
// Retail: 0x06ec2600
void CCndHasMsn::Parse(INIReader& reader)
{
    FixedString<0x40> answer;
    answer.Data[0] = '\0';
    answer = reader.GetValueString(0);
    if (strcmp(answer.Data, "yes") == 0)
    {
        m_Wanted = 0;
        return;
    }
    if (strcmp(answer.Data, "no") == 0)
        m_Wanted = 1;
}

// FUN_06ec26b0: the player's +0xd8 (FUN_06f487c0) is the live mission controller id.
bool CCndHasMsn::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    CContentPlayerState* player = GetMissionPlayerState(m_Mission);
    if (player == nullptr)
        return false;
    if ((player->GetLiveMission() & ID_VALUE_MASK) != 0)
        return m_Wanted == 0;
    return m_Wanted == 1;
}

// ---------------------------------------------------------------------------------------
// Cnd_HealthDec
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndHealthDec::CCndHealthDec(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Health(0.0f)
    , m_ObjectID(0)
    , m_AttackerID(0)
{
    m_ObjectLabel.Clear();
    m_AttackerLabel.Clear();
}

// Retail: 0x06ec2a90
void CCndHealthDec::Parse(INIReader& reader)
{
    m_ObjectLabel = reader.GetValueString(0);
    m_Health = reader.GetValueFloat(1);
    if (!reader.IsValueEmpty(2))
        m_AttackerLabel = reader.GetValueString(2);
}

// Damage parms (message 0xd): +0x00 object, +0x08 attacker, +0x0c/+0x10 must be
// 0, float +0x20 new relative health. Without parms (activation) only an object label without
// an attacker label is tested, by GetRelativeHealth. Both compares are <= (NaN fails).
// Retail: 0x06ec2ba0
bool CCndHealthDec::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
    {
        if (m_ObjectLabel.Length == 0)
            return false;
        if (m_AttackerLabel.Length != 0)
            return false;
        CContentPlayerState* player = GetMissionPlayerState(m_Mission);
        if (player == nullptr)
            return false;
        if (player->GetShipObject() == nullptr)
            return false;
        m_ObjectID = m_Mission->GetLabelObjectID(&m_ObjectLabel);
        if ((m_ObjectID & ID_VALUE_MASK) == 0)
            return false;
        float relative = 0.0f;
        pub::SpaceObj::GetRelativeHealth(m_ObjectID, relative);
        return relative < m_Health || relative == m_Health;
    }

    bool objectMissing = false;
    if ((m_ObjectID & ID_VALUE_MASK) == 0 && m_ObjectLabel.Length != 0)
    {
        m_ObjectID = m_Mission->GetLabelObjectID(&m_ObjectLabel);
        if ((m_ObjectID & ID_VALUE_MASK) == 0)
            objectMissing = true;
    }
    if ((m_AttackerID & ID_VALUE_MASK) == 0 && m_AttackerLabel.Length != 0)
    {
        m_AttackerID = m_Mission->GetLabelObjectID(&m_AttackerLabel);
        if ((m_AttackerID & ID_VALUE_MASK) == 0)
            return false;
    }
    if (objectMissing)
        return false;
    ObjectDamagedMessage const* parms = static_cast<ObjectDamagedMessage const*>(eventParms);
    if (m_ObjectID != parms->ObjID)
        return false;
    if (parms->DamagedEquipType != EQUIP_TYPE_NONE)
        return false;
    if (parms->CollisionGroupType != Archetype::CollisionGroup::GROUP_TYPE_NONE)
        return false;
    float const newHealth = parms->RelativeHealth;
    if (!(newHealth < m_Health || newHealth == m_Health))
        return false;
    if (m_AttackerLabel.Length == 0)
        return true;
    return m_AttackerID == parms->InflictorID;
}

// Retail: 0x06ec2b60
void CCndHealthDec::OnActivate()
{
    if (m_ObjectLabel.Length != 0)
        m_ObjectID = m_Mission->GetLabelObjectID(&m_ObjectLabel);
    if (m_AttackerLabel.Length != 0)
        m_AttackerID = m_Mission->GetLabelObjectID(&m_AttackerLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_InSpace
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndInSpace::CCndInSpace(CMissionScript* inMission)
    : CCnd(inMission)
    , m_InSpace(1)
{
}

// FUN_06ecdb30 (shared with several Act_* parsers).
void CCndInSpace::Parse(INIReader& reader)
{
    m_InSpace = reader.GetValueBool(0) ? 1 : 0;
}

// "in space" means the player state holds a ship object (+0x10).
// Retail: 0x06ec2700
bool CCndInSpace::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    CContentPlayerState* player = GetMissionPlayerState(m_Mission);
    if (player == nullptr)
        return false;
    if (m_InSpace != 0)
        return player->GetShipObject() != nullptr;
    return player->GetShipObject() == nullptr;
}

// ---------------------------------------------------------------------------------------
// Cnd_InTradelane
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndInTradelane::CCndInTradelane(CMissionScript* inMission)
    : CCnd(inMission)
    , m_InLane(1)
{
    m_ObjectLabel.Clear();
}

// Retail: 0x06ec2750
void CCndInTradelane::Parse(INIReader& reader)
{
    m_InLane = reader.GetValueBool(0) ? 1 : 0;
    m_ObjectLabel = reader.GetValueString(1);
}

// FUN_06ec27c0 (FindNpcByName = FUN_06f15710). HasField120 (FUN_06f57710) is called twice,
// as in retail.
bool CCndInTradelane::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    CContentShipBase* object = nullptr;
    if (_stricmp("Player", m_ObjectLabel.Data) == 0)
        object = m_Mission->PlayerState->GetShipObject();
    else
        object = m_Mission->FindNpcByName(&m_ObjectLabel);
    if (object == nullptr)
        return false;
    if (object->IsInTradeLane() && m_InLane != 0)
        return true;
    if (object->IsInTradeLane())
        return false;
    return m_InLane == 0;
}

// ---------------------------------------------------------------------------------------
// Cnd_InZone
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndInZone::CCndInZone(CMissionScript* inMission)
    : CCnd(inMission)
    , m_InZone(1)
    , m_ZoneFlags(0)
    , m_ObjectID(0)
{
    m_ObjectLabel.Clear();
}

// Retail: 0x06ec2850
void CCndInZone::Parse(INIReader& reader)
{
    m_InZone = reader.GetValueBool(0) ? 1 : 0;
    m_ObjectLabel = reader.GetValueString(1);
    if (reader.IsValueEmpty(2))
        return;
    if (_stricmp("OBJECT_ZONE", reader.GetValueString(2)) == 0)
    {
        m_ZoneFlags = Universe::ZONE_PROP_OBJECT_ZONE;
        return;
    }
    if (_stricmp("EXCLUSION_ZONE", reader.GetValueString(2)) == 0)
    {
        m_ZoneFlags = Universe::ZONE_PROP_EXCLUSION_ZONE;
        return;
    }
    if (_stricmp("NEBULA_ZONE", reader.GetValueString(2)) == 0)
    {
        m_ZoneFlags = Universe::ZONE_PROP_NEBULA;
        return;
    }
    if (_stricmp("DUST_ZONE", reader.GetValueString(2)) == 0)
        m_ZoneFlags = Universe::ZONE_PROP_SPACEDUST;
}

// Retail: 0x06ec2980
bool CCndInZone::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    m_ObjectID = m_Mission->GetLabelShipID(&m_ObjectLabel);
    if ((m_ObjectID & ID_VALUE_MASK) == 0)
        return false;
    CSystemInfo* const systemRecord = m_Mission->PlayerState->GetSystemRecord();
    if (systemRecord == nullptr)
        return false;
    unsigned int const systemID = systemRecord->GetSystemID();
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(m_ObjectID, position, orientation) != 0)
        return false;
    // At most 8 zones around the point (radius 0).
    unsigned int zones[8];
    unsigned int zoneCount;
    pub::System::InZones(systemID, position, 0.0f, zones, 8, zoneCount);
    bool matched = false;
    for (unsigned int index = 0; index < zoneCount; ++index)
    {
        unsigned long properties;
        pub::Zone::GetProperties(zones[index], properties);
        if ((m_ZoneFlags & properties) != 0)
            matched = true;
    }
    if (m_InZone != 0)
        return matched;
    if (!matched)
        return true;
    return m_ZoneFlags == 0;
}

// FUN_06ec2960 (GetLabelObjectID, unlike Matches' GetLabelShipID).
void CCndInZone::OnActivate()
{
    m_ObjectID = m_Mission->GetLabelObjectID(&m_ObjectLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_JumpgateAct
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndJumpgateAct::CCndJumpgateAct(CMissionScript* inMission)
    : CCnd(inMission)
    , m_GateID(0)
{
    m_Jumpgate.Clear();
}

// Retail: 0x06ec2cf0
void CCndJumpgateAct::Parse(INIReader& reader)
{
    m_Jumpgate = reader.GetValueString(0);
    m_GateID = pub::GetNicknameID(m_Jumpgate.Data);
}

// Parms = {gate id, ...}.
// Retail: 0x06ec2d60
bool CCndJumpgateAct::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    return *static_cast<unsigned int const*>(eventParms) == m_GateID;
}

// ---------------------------------------------------------------------------------------
// Cnd_JumpInComplete
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndJumpInComplete::CCndJumpInComplete(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
{
}

// Retail: 0x06ec2d80
void CCndJumpInComplete::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "ANY") != 0)
        pub::GetSystemID(m_SystemID, reader.GetValueString(0));
}

// Retail: 0x06ec2dd0
bool CCndJumpInComplete::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::JumpInCompleteMessage const* jumpIn =
        static_cast<pub::Controller::JumpInCompleteMessage const*>(eventParms);
    if (jumpIn->SystemID != m_SystemID && (m_SystemID & ID_VALUE_MASK) != 0)
        return false;
    CContentPlayerState* player = GetMissionPlayerState(m_Mission);
    if (player == nullptr)
        return false;
    return jumpIn->ShipID == player->GetShipID();
}

// ---------------------------------------------------------------------------------------
// Cnd_LaunchComplete
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndLaunchComplete::CCndLaunchComplete(CMissionScript* inMission)
    : CCnd(inMission)
    , m_BaseID(0)
    , m_ShipID(0)
{
    m_BaseNickname.Clear();
    m_ShipLabel.Clear();
}

// Retail: 0x06ec2e20
void CCndLaunchComplete::Parse(INIReader& reader)
{
    m_ShipLabel = reader.GetValueString(0);
    if (reader.IsValueEmpty(1))
        return;
    m_BaseNickname = reader.GetValueString(1);
    m_BaseID = pub::GetNicknameID(m_BaseNickname.Data);
}

// An unset base id matches any base.
// Retail: 0x06ec2f10
bool CCndLaunchComplete::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if ((m_ShipID & ID_VALUE_MASK) == 0)
        m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
    if ((m_ShipID & ID_VALUE_MASK) == 0)
        return false;
    pub::Controller::LaunchCompleteMessage const* launch =
        static_cast<pub::Controller::LaunchCompleteMessage const*>(eventParms);
    if (launch->ShipID != m_ShipID)
        return false;
    if ((m_BaseID & ID_VALUE_MASK) != 0 && launch->BaseObjID != m_BaseID)
        return false;
    return true;
}

// Retail: 0x06ec2ef0
void CCndLaunchComplete::OnActivate()
{
    m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_LocEnter / Cnd_LocExit
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndLocEnter::CCndLocEnter(CMissionScript* inMission)
    : CCnd(inMission)
    , m_LocationID(0)
    , m_BaseID(0)
{
}

// Retail: 0x06ec2f70
void CCndLocEnter::Parse(INIReader& reader)
{
    ParseLocationCondition(reader, m_LocationID, m_BaseID);
}

// FUN_06ec2fc0 (shared with Cnd_LocExit; base record FUN_06f47980 = player +0x1c).
bool CCndLocEnter::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesPlayerLocation(m_Mission, m_LocationID, m_BaseID, eventParms);
}

// Inlined in FUN_06ebb850.
CCndLocExit::CCndLocExit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_LocationID(0)
    , m_BaseID(0)
{
}

// Retail: 0x06ec2f70
void CCndLocExit::Parse(INIReader& reader)
{
    ParseLocationCondition(reader, m_LocationID, m_BaseID);
}

// FUN_06ec2fc0 (shared with Cnd_LocEnter).
bool CCndLocExit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesPlayerLocation(m_Mission, m_LocationID, m_BaseID, eventParms);
}

// ---------------------------------------------------------------------------------------
// Cnd_LootAcquired
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndLootAcquired::CCndLootAcquired(CMissionScript* inMission)
    : CCnd(inMission)
    , m_LootLabel(NULL_ID)
    , m_Count(0)
    , m_Needed(-1)
{
    m_ShipLabel.Clear();
}

// Retail: 0x06ec3010
void CCndLootAcquired::Parse(INIReader& reader)
{
    m_LootLabel = CreateID(reader.GetValueString(0));
    m_ShipLabel = reader.GetValueString(1);
    if (!reader.IsValueEmpty(2))
        m_Needed = reader.GetValueInt(2);
}

// The event is a LootAcquiredMessage.
// Retail: 0x06ec30c0
bool CCndLootAcquired::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    LootAcquiredMessage const* acquired = static_cast<LootAcquiredMessage const*>(eventParms);
    unsigned int const shipID = m_Mission->GetLabelShipID(&m_ShipLabel);
    if (m_Mission->HasObjectLabel(acquired->LootID, &m_LootLabel) && shipID == acquired->ShipID)
        ++m_Count;
    // With no explicit count, done once every entry of the label in the mission +0xec
    // multimap is picked up.
    if (shipID == acquired->ShipID && m_Needed == -1 &&
        m_Count == (int)m_Mission->LabelObjects.count(m_LootLabel))
        return true;
    return m_Needed == m_Count;
}

// Retail: 0x06ec30b0
void CCndLootAcquired::OnActivate()
{
    m_Count = 0;
}

// Retail: 0x06ec31e0
void CCndLootAcquired::Save(FILE* file)
{
    fprintf(file, "Cnd_LootAcquired = %d\n", m_Count);
}

// Retail: 0x06ec3200
void CCndLootAcquired::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_LootAcquired"))
            m_Count = reader->GetValueInt(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_MsnResponse
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850 (+0x0c not set).
CCndMsnResponse::CCndMsnResponse(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Response(CND_MSN_RESPONSE_ACCEPT)
{
}

// Retail: 0x06ec3250
void CCndMsnResponse::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "accept") == 0)
    {
        m_Response = CND_MSN_RESPONSE_ACCEPT;
        return;
    }
    if (_stricmp(reader.GetValueString(0), "reject") == 0)
        m_Response = CND_MSN_RESPONSE_REJECT;
}

// The event is a MissionResponseMessage.
// Retail: 0x06ec32b0
bool CCndMsnResponse::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    unsigned char const accepted =
        static_cast<pub::Controller::MissionResponseMessage const*>(eventParms)->Accepted;
    if (accepted != 0)
        return m_Response == CND_MSN_RESPONSE_ACCEPT;
    return m_Response == CND_MSN_RESPONSE_REJECT;
}

// ---------------------------------------------------------------------------------------
// Cnd_NPCSystemEnter / Cnd_NPCSystemExit
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec32e0
CCndNpcSystemEnter::CCndNpcSystemEnter(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
    , m_AnySystem(0)
    , m_DelayRunning(0)
    , m_DelayStart(0.0f)
    , m_DelayElapsed(0.0f)
    , m_Delay(0.0f)
    , m_LoadedSameSystem(0)
{
}

// Retail: 0x06ec33b0
void CCndNpcSystemEnter::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "ANY") == 0)
        m_AnySystem = 1;
    else
        pub::GetSystemID(m_SystemID, reader.GetValueString(0));

    // Slots 1..0x31; "Player" is skipped here and appended below.
    int slot = 1;
    while (!reader.IsValueEmpty((unsigned int)slot) && slot < 0x32)
    {
        if (_stricmp(reader.GetValueString((unsigned int)slot), "Player") != 0)
        {
            NpcSystemEntry entry;
            entry.Label.Data[0] = '\0';
            entry.Label = reader.GetValueString((unsigned int)slot);
            entry.SystemID = 0;
            m_Ships.push_back(entry);
        }
        ++slot;
    }

    NpcSystemEntry playerEntry;
    playerEntry.Label.Data[0] = '\0';
    playerEntry.Label = "Player";
    playerEntry.SystemID = 0;
    m_Ships.push_back(playerEntry);

    std::list<NpcSystemEntry>::iterator it = m_Ships.begin();
    for (; it != m_Ships.end(); ++it)
        it->SystemID = 0;
}

// Events: 0x100f (parms: ship id, system id, +8 object entered), 0x1010 (NPC
// created, parms: object*), 0x20 (tick).
// Retail: 0x06ec3640
bool CCndNpcSystemEnter::Matches(pub::Controller::Message eventID, void const* eventParms)
{
    if (eventID == pub::Controller::Message::NPC_SYSTEM_ENTER)
    {
        pub::Controller::NpcSystemEnterMessage const* const msg =
            static_cast<pub::Controller::NpcSystemEnterMessage const*>(eventParms);
        bool result = true;
        std::list<NpcSystemEntry>::iterator it = m_Pending.begin();
        while (it != m_Pending.end())
        {
            unsigned int const shipID = m_Mission->GetLabelShipID(&it->Label);
            if ((shipID & ID_VALUE_MASK) == 0)
            {
                // No ship: forget the label unless loaded NPCs are awaited.
                if (!m_Awaited.empty())
                {
                    result = false;
                    ++it;
                    continue;
                }
                it = m_Pending.erase(it);
                continue;
            }
            unsigned int const enteredSystem = msg->SystemID;
            if (shipID == msg->ShipID)
            {
                if ((enteredSystem & ID_VALUE_MASK) != 0 &&
                    (enteredSystem == m_SystemID || m_AnySystem != 0))
                    it->SystemID = enteredSystem;
                else
                    result = false;
            }
            else if (it->SystemID != enteredSystem)
            {
                result = false;
            }
            ++it;
        }
        if (!result)
            return false;
        // The player's own ship entering through a gate or hole (object type bit 0x800 or
        // 0x40) starts a 10 s delay instead.
        if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
            return true;
        CContentPlayerShip* const ship = m_Mission->PlayerState->GetShipObject();
        if (ship == nullptr)
            return true;
        if (ship->SpaceObjID != msg->ShipID)
            return true;
        if ((msg->ArrivalObjID & ID_VALUE_MASK) == 0)
            return true;
        unsigned int type;
        pub::SpaceObj::GetType(msg->ArrivalObjID, type);
        if ((type & OBJ_JUMP_HOLE) == 0 && (type & OBJ_JUMP_GATE) == 0)
            return true;
        m_DelayRunning = 1;
        m_DelayStart = m_Mission->GetElapsedTime();
        m_DelayElapsed = 0.0f;
        m_Delay = 10.0f;
        return false;
    }
    if (eventID == pub::Controller::Message::NPC_SHIP_CREATED)
    {
        if (m_Awaited.empty())
            return false;
        if (m_Mission->PlayerState->GetSystemID() != m_SystemID && m_AnySystem == 0)
            return false;
        CContentNpcShip const* const npc =
            *static_cast<CContentNpcShip* const*>(eventParms);
        std::list<NpcSystemEntry>::iterator it = m_Awaited.begin();
        for (; it != m_Awaited.end(); ++it)
        {
            if (strcmp(it->Label.Data, npc->Nickname.Data) == 0)
            {
                m_Awaited.erase(it);
                break;
            }
        }
        if (m_Awaited.empty())
        {
            m_DelayRunning = 1;
            m_DelayStart = m_Mission->GetElapsedTime();
            m_DelayElapsed = 0.0f;
            m_Delay = 2.0f;
            return false;
        }
        // Once only "Player" is left (case-sensitive): drop it and start.
        if (m_Awaited.size() != 1 || memcmp(m_Awaited.front().Label.Data, "Player", sizeof("Player")) != 0)
            return false;

        m_Awaited.clear();
        m_DelayRunning = 1;
        m_DelayStart = m_Mission->GetElapsedTime();
        m_DelayElapsed = 0.0f;
        m_Delay = 2.0f;
        return false;
    }
    if (eventID != pub::Controller::Message::HEARTBEAT || m_DelayRunning == 0)
        return false;

    // Retail compares the unrounded difference, not the stored float.
    double const elapsed =
        (double)m_Mission->GetElapsedTime() - (double)m_DelayStart;
    m_DelayElapsed = (float)elapsed;
    return !(elapsed < m_Delay);
}

// Retail: 0x06ec3530
void CCndNpcSystemEnter::OnActivate()
{
    m_Pending = m_Ships;
}

// No trailing newline in retail.
// Retail: 0x06ec3920
void CCndNpcSystemEnter::Save(FILE* file)
{
    fprintf(file, "Cnd_NPCSystemEnter = ");
    std::list<NpcSystemEntry>::iterator it = m_Pending.begin();
    for (; it != m_Pending.end(); ++it)
        fprintf(file, "%s,%u, ", it->Label.Data, it->SystemID);
}

// At most 0x32 slots.
// Retail: 0x06ec3970
void CCndNpcSystemEnter::Load(INIReader* reader)
{
    unsigned int firstSystem = 0;
    m_LoadedSameSystem = 1;
    while (reader->ReadValue())
    {
        if (!reader->IsValue("Cnd_NPCSystemEnter"))
            continue;
        m_Pending.clear();
        int slot = 0;
        if (!reader->IsValueEmpty(0))
        {
            while (slot < 0x32)
            {
                NpcSystemEntry entry;
                entry.Label.Clear();
                entry.Label = reader->GetValueString((unsigned int)slot);
                entry.SystemID =
                    (unsigned int)reader->GetValueInt((unsigned int)(slot + 1));
                m_Pending.push_back(entry);
                if ((firstSystem & ID_VALUE_MASK) == 0)
                    firstSystem = (unsigned int)(
                        reader->GetValueInt((unsigned int)(slot + 1)));
                if (firstSystem !=
                    (unsigned int)reader->GetValueInt((unsigned int)(slot + 1)))
                    m_LoadedSameSystem = 0;
                slot += 2;
                if (reader->IsValueEmpty((unsigned int)slot))
                    break;
            }
        }
        m_Awaited = m_Pending;
    }
}

// Inlined in FUN_06ebb850 (list ctors FUN_06ecffc0).
CCndNpcSystemExit::CCndNpcSystemExit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
    , m_AnySystem(0)
{
}

// Like Cnd_NPCSystemEnter's but every label (including "Player") is kept and
// nothing is appended.
// Retail: 0x06ec3cf0
void CCndNpcSystemExit::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "ANY") == 0)
        m_AnySystem = 1;
    else
        pub::GetSystemID(m_SystemID, reader.GetValueString(0));

    int slot = 1;
    while (!reader.IsValueEmpty((unsigned int)slot) && slot < 0x32)
    {
        NpcSystemEntry entry;
        entry.Label.Data[0] = '\0';
        entry.Label = reader.GetValueString((unsigned int)slot);
        entry.SystemID = 0;
        m_Ships.push_back(entry);
        ++slot;
    }

    std::list<NpcSystemEntry>::iterator it = m_Ships.begin();
    for (; it != m_Ships.end(); ++it)
        it->SystemID = 0;
}

// Parms: +0 ship id, +4 system id.
// Retail: 0x06ec3e20
bool CCndNpcSystemExit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::NpcShipSystemMessage const* const msg =
        static_cast<pub::Controller::NpcShipSystemMessage const*>(eventParms);
    bool result = true;
    std::list<NpcSystemEntry>::iterator it = m_Pending.begin();
    while (it != m_Pending.end())
    {
        unsigned int const shipID = m_Mission->GetLabelShipID(&it->Label);
        if ((shipID & ID_VALUE_MASK) == 0)
        {
            // No ship: forget the label unless loaded NPCs are awaited.
            if (!m_Awaited.empty())
            {
                result = false;
                ++it;
                continue;
            }
            it = m_Pending.erase(it);
            continue;
        }
        // Strike the first awaited entry with the same label.
        std::list<NpcSystemEntry>::iterator awaitedIt = m_Awaited.begin();
        for (; awaitedIt != m_Awaited.end(); ++awaitedIt)
        {
            if (strcmp(it->Label.Data, awaitedIt->Label.Data) == 0)
            {
                m_Awaited.erase(awaitedIt);
                break;
            }
        }
        unsigned int const leftSystem = msg->SystemID;
        if (shipID == msg->ShipID)
        {
            if ((leftSystem & ID_VALUE_MASK) != 0 && (leftSystem == m_SystemID || m_AnySystem != 0))
                it->SystemID = leftSystem;
        }
        else if (it->SystemID != leftSystem)
        {
            result = false;
        }
        ++it;
    }
    return result;
}

// LAB_06ec3530 (Cnd_NPCSystemEnter's body).
void CCndNpcSystemExit::OnActivate()
{
    m_Pending = m_Ships;
}

// Retail: 0x06ec3f80
void CCndNpcSystemExit::Save(FILE* file)
{
    fprintf(file, "Cnd_NPCSystemExit = ");
    std::list<NpcSystemEntry>::iterator it = m_Pending.begin();
    for (; it != m_Pending.end(); ++it)
        fprintf(file, "%s,%u, ", it->Label.Data, it->SystemID);
}

// Unlike Cnd_NPCSystemEnter's, it stops at an empty label and reads the system
// ids as floats.
// Retail: 0x06ec3fd0
void CCndNpcSystemExit::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!reader->IsValue("Cnd_NPCSystemExit"))
            continue;
        m_Pending.clear();
        FixedString<0x40> next;
        next.Clear();
        next = reader->GetValueString(0);
        int slot = 0;
        while (next.Length != 0 && slot < 0x32)
        {
            NpcSystemEntry entry;
            entry.Label.Clear();
            entry.Label = reader->GetValueString((unsigned int)slot);
            // ftol: 64-bit truncation, low dword kept.
            entry.SystemID = (unsigned int)(long long)(
                reader->GetValueFloat((unsigned int)(slot + 1)));
            m_Pending.push_back(entry);
            slot += 2;
            next = reader->GetValueString((unsigned int)slot);
        }
        m_Awaited = m_Pending;
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_PlayerLaunch
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndPlayerLaunch::CCndPlayerLaunch(CMissionScript* inMission)
    : CCnd(inMission)
{
}

// Retail: 0x06ebf6f0
void CCndPlayerLaunch::Parse(INIReader& /*Reader*/)
{
}

// The launching player is the mission's (+0x0c).
// Retail: 0x06ec1f30
bool CCndPlayerLaunch::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    return static_cast<pub::Controller::PlayerLaunchMessage const*>(eventParms)->PlayerID ==
        m_Mission->PlayerID;
}

// ---------------------------------------------------------------------------------------
// Cnd_PlayerManeuver
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndPlayerManeuver::CCndPlayerManeuver(CMissionScript* inMission)
    : CCnd(inMission)
    , m_BehaviorID(0)
    , m_Inverse(0)
    , m_TargetID(0)
{
    m_TargetLabel.Clear();
}

// Retail: 0x06ec1f50
void CCndPlayerManeuver::Parse(INIReader& reader)
{
    m_BehaviorID = BehaviorTypes::GetBehaviorID(reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    m_TargetLabel = reader.GetValueString(1);
    if (strstr(m_TargetLabel.Data, "inverse") != nullptr)
        m_Inverse = 1;
}

// The player ship runs behaviour +0x0c against the wanted target; "inverse"
// negates the result, including every early out.
// Retail: 0x06ec2010
bool CCndPlayerManeuver::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    bool result = false;
    if (FindContentPlayerState(m_Mission->PlayerID) != nullptr)
    {
        unsigned int const shipID = m_Mission->PlayerState->GetShipID();
        int const behavior = pub::AI::GetBehaviorID(shipID);
        unsigned int target = 0;
        pub::SpaceObj::GetTarget(shipID, target);
        if (behavior == m_BehaviorID)
        {
            if (behavior == BEHAVIOR_FORMATION)
            {
                // Formation behaviour: the targeted NPC and the player ship must share the
                // formation (+0x154).
                CContentPlayerShip* const ship = m_Mission->PlayerState->GetShipObject();
                CContentNpcShip* const npc = m_Mission->FindNpcByID(&target);
                if (npc != nullptr && ship != nullptr)
                    result = npc->GetFormationID() == ship->GetFormationID();
            }
            else if (m_TargetID == 0 || target == m_TargetID)
            {
                result = true;
            }
        }
    }
    if (m_Inverse != 0)
        return !result;
    return result;
}

// Retail: 0x06ec1ff0
void CCndPlayerManeuver::OnActivate()
{
    if (m_TargetLabel.Length != 0)
        m_TargetID = m_Mission->GetLabelShipID(&m_TargetLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_PopUpDialog
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndPopUpDialog::CCndPopUpDialog(CMissionScript* inMission)
    : CCnd(inMission)
    , m_ButtonMask(0)
{
}

// Retail: 0x06ec20d0
void CCndPopUpDialog::Parse(INIReader& reader)
{
    FixedString<0x40> button;
    button.Data[0] = '\0';
    button = reader.GetValueString(0);
    if (_stricmp(button.Data, "YES") == 0)
    {
        m_ButtonMask = POP_UP_BUTTON_YES;
        return;
    }
    if (_stricmp(button.Data, "NO") == 0)
    {
        m_ButtonMask = POP_UP_BUTTON_NO;
        return;
    }
    if (_stricmp(button.Data, "LATER") == 0)
    {
        m_ButtonMask = POP_UP_BUTTON_LATER;
        return;
    }
    if (_stricmp(button.Data, "CLOSE") == 0)
        m_ButtonMask = POP_UP_BUTTON_CLOSE;
}

// The pressed button's bit.
// Retail: 0x06ec21d0
bool CCndPopUpDialog::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    return (static_cast<pub::Controller::PopUpDialogMessage const*>(eventParms)->Buttons &
            m_ButtonMask) != 0;
}

// ---------------------------------------------------------------------------------------
// Cnd_ProjHit
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndProjHit::CCndProjHit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Needed(1)
    , m_TargetID(0)
    , m_ShooterID(0)
    , m_Count(0)
{
    m_TargetLabel.Clear();
    m_ShooterLabel.Clear();
}

// Retail: 0x06ec21f0
void CCndProjHit::Parse(INIReader& reader)
{
    m_TargetLabel = reader.GetValueString(0);
    m_Needed = reader.GetValueInt(1);
    if (!reader.IsValueEmpty(2))
        m_ShooterLabel = reader.GetValueString(2);
}

// The event is an ObjectDamagedMessage; an unset shooter matches any.
// Retail: 0x06ec22c0
bool CCndProjHit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    if ((m_TargetID & ID_VALUE_MASK) == 0)
        m_TargetID = m_Mission->GetLabelObjectID(&m_TargetLabel);
    if (m_ShooterLabel.Length != 0 && (m_ShooterID & ID_VALUE_MASK) == 0)
        m_ShooterID = m_Mission->GetLabelObjectID(&m_ShooterLabel);
    if ((m_TargetID & ID_VALUE_MASK) == 0)
        return false;
    ObjectDamagedMessage const* damaged = static_cast<ObjectDamagedMessage const*>(eventParms);
    if (damaged->ObjID != m_TargetID)
        return false;
    if ((m_ShooterID & ID_VALUE_MASK) != 0 && damaged->InflictorID != m_ShooterID)
        return false;
    ++m_Count;
    return m_Count >= m_Needed;
}

// Retail: 0x06ec2350
void CCndProjHit::OnActivate()
{
    m_TargetID = m_Mission->GetLabelObjectID(&m_TargetLabel);
    if (m_ShooterLabel.Length != 0)
        m_ShooterID = m_Mission->GetLabelObjectID(&m_ShooterLabel);
    m_Count = 0;
}

// Retail: 0x06ec2390
void CCndProjHit::Save(FILE* file)
{
    fprintf(file, "Cnd_ProjHit = %d\n", m_Count);
}

// Retail: 0x06ec23b0
void CCndProjHit::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_ProjHit"))
            m_Count = reader->GetValueInt(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_ProjHitShipToLbl
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndProjHitShipToLbl::CCndProjHitShipToLbl(CMissionScript* inMission)
    : CCnd(inMission)
    , m_TargetLabel(0)
    , m_Needed(1)
    , m_ShooterID(0)
    , m_Count(0)
{
    m_ShooterLabel.Clear();
}

// Retail: 0x06ec2400
void CCndProjHitShipToLbl::Parse(INIReader& reader)
{
    m_TargetLabel = CreateID(reader.GetValueString(0));
    m_Needed = reader.GetValueInt(1);
    if (!reader.IsValueEmpty(2))
        m_ShooterLabel = reader.GetValueString(2);
}

// The event is an ObjectDamagedMessage.
// Retail: 0x06ec24a0
bool CCndProjHitShipToLbl::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    ObjectDamagedMessage const* damaged = static_cast<ObjectDamagedMessage const*>(eventParms);
    if (m_ShooterLabel.Length != 0)
        m_ShooterID = m_Mission->GetLabelObjectID(&m_ShooterLabel);
    if (!m_Mission->HasObjectLabel(damaged->ObjID, &m_TargetLabel))
        return false;
    if (m_ShooterLabel.Length != 0 && (m_ShooterID & ID_VALUE_MASK) == 0)
        m_ShooterID = m_Mission->GetLabelObjectID(&m_ShooterLabel);
    if ((m_ShooterID & ID_VALUE_MASK) != 0 && damaged->InflictorID != m_ShooterID)
        return false;
    ++m_Count;
    return m_Count >= m_Needed;
}

// Retail: 0x06ec2530
void CCndProjHitShipToLbl::OnActivate()
{
    if (m_ShooterLabel.Length != 0)
        m_ShooterID = m_Mission->GetLabelObjectID(&m_ShooterLabel);
    m_Count = 0;
}

// Retail: 0x06ec2560
void CCndProjHitShipToLbl::Save(FILE* file)
{
    fprintf(file, "Cnd_ProjHitShipToLbl = %d\n", m_Count);
}

// Retail: 0x06ec2580
void CCndProjHitShipToLbl::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_ProjHitShipToLbl"))
            m_Count = reader->GetValueInt(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_RTCDone
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850 (no "" assignment).
CCndRTCDone::CCndRTCDone(CMissionScript* inMission)
    : CCnd(inMission)
{
    m_RTCFile.Clear();
}

// Retail: 0x06ec1be0
void CCndRTCDone::Parse(INIReader& reader)
{
    m_RTCFile = reader.GetValueString(0);
}

// The mission's m_RTCScripts (script at node +0x90, its sequence id
// +0x40).
// Retail: 0x06ec1c50
bool CCndRTCDone::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::RTCDoneMessage const* rtcDone =
        static_cast<pub::Controller::RTCDoneMessage const*>(eventParms);
    std::list<MissionRTC>::const_iterator it = m_Mission->GetRTCScripts().begin();
    while (it != m_Mission->GetRTCScripts().end())
    {
        CharacterEncounter* script = it->Encounter;
        if (script != nullptr && rtcDone->RtcID == script->SequenceID &&
            _stricmp(it->Path.Data, m_RTCFile.Data) == 0)
        {
            return true;
        }
        ++it;
    }
    return false;
}

// ---------------------------------------------------------------------------------------
// Cnd_RumorHeard
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndRumorHeard::CCndRumorHeard(CMissionScript* inMission)
    : CCnd(inMission)
    , m_LocationID(0)
    , m_BaseID(0)
{
    m_Rumor.Clear();
}

// FUN_06ebfa20 (Cnd_CharSelect's parser).
void CCndRumorHeard::Parse(INIReader& reader)
{
    ParseCharacterCondition(reader, m_Rumor, m_BaseID, m_LocationID);
}

// LAB_06ec1cc0: the location must be the mission's current one (+0x308, written by
// FUN_06eb8f50 case 0x29).
bool CCndRumorHeard::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::RumorHeardMessage const* const msg =
        static_cast<pub::Controller::RumorHeardMessage const*>(eventParms);
    if (m_Mission->PlayerID != msg->PlayerID)
        return false;
    if (m_LocationID != m_Mission->GetCurrentLocationID())
        return false;
    return _stricmp(m_Rumor.Data, msg->Role.Data) == 0;
}

// ---------------------------------------------------------------------------------------
// Cnd_SpaceEnter / Cnd_SpaceExit
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndSpaceEnter::CCndSpaceEnter(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
{
}

// Retail: 0x06ec1d00
void CCndSpaceEnter::Parse(INIReader& reader)
{
    ParseSpaceCondition(reader, m_SystemID);
}

// Retail: 0x06ebf750
bool CCndSpaceEnter::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesIDOrAny(m_SystemID, eventParms);
}

// Inlined in FUN_06ebb850.
CCndSpaceExit::CCndSpaceExit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
{
}

// Retail: 0x06ec1d00
void CCndSpaceExit::Parse(INIReader& reader)
{
    ParseSpaceCondition(reader, m_SystemID);
}

// Retail: 0x06ebf750
bool CCndSpaceExit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    return MatchesIDOrAny(m_SystemID, eventParms);
}

// ---------------------------------------------------------------------------------------
// Cnd_SystemEnter / Cnd_SystemExit
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndSystemEnter::CCndSystemEnter(CMissionScript* inMission)
    : CCnd(inMission)
    , m_FromSystemID(0)
    , m_SystemID(0)
{
}

// Retail: 0x06ec1db0
void CCndSystemEnter::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "ANY") != 0)
        pub::GetSystemID(m_SystemID, reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "ANY") == 0)
        return;
    pub::GetSystemID(m_FromSystemID, reader.GetValueString(1));
}

// Parms = {system id, from system id}, each unset or equal.
// Retail: 0x06ec1e30
bool CCndSystemEnter::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    // Activation (null parms): FUN_06f478b0 on the cached player state directly, without the
    // FUN_06f49b00 lookup gate (as retail).
    if (eventParms == nullptr)
        return m_Mission->PlayerState->GetSystemID() == m_SystemID;
    pub::Controller::SystemEnterMessage const* systemEnter =
        static_cast<pub::Controller::SystemEnterMessage const*>(eventParms);
    if (systemEnter->SystemID != m_SystemID && (m_SystemID & ID_VALUE_MASK) != 0)
        return false;
    if (systemEnter->OtherSystemID != m_FromSystemID && (m_FromSystemID & ID_VALUE_MASK) != 0)
        return false;
    return true;
}

// Inlined in FUN_06ebb850.
CCndSystemExit::CCndSystemExit(CMissionScript* inMission)
    : CCnd(inMission)
    , m_SystemID(0)
    , m_ToSystemID(0)
{
}

// Retail: 0x06ec1e80
void CCndSystemExit::Parse(INIReader& reader)
{
    if (_stricmp(reader.GetValueString(0), "ANY") != 0)
        pub::GetSystemID(m_SystemID, reader.GetValueString(0));
    if (reader.IsValueEmpty(1))
        return;
    if (_stricmp(reader.GetValueString(1), "ANY") == 0)
        return;
    pub::GetSystemID(m_ToSystemID, reader.GetValueString(1));
}

// Retail: 0x06ec1f00
bool CCndSystemExit::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    pub::Controller::SystemExitMessage const* systemExit =
        static_cast<pub::Controller::SystemExitMessage const*>(eventParms);
    if (systemExit->SystemID != m_SystemID && (m_SystemID & ID_VALUE_MASK) != 0)
        return false;
    if ((m_ToSystemID & ID_VALUE_MASK) == 0)
        return true;
    return systemExit->ToSystemID == m_ToSystemID;
}

// ---------------------------------------------------------------------------------------
// Cnd_TetherBroke
// ---------------------------------------------------------------------------------------

// Inlined in FUN_06ebb850.
CCndTetherBroke::CCndTetherBroke(CMissionScript* inMission)
    : CCnd(inMission)
    , m_ShipAID(0)
    , m_ShipBID(0)
    , m_Tethered(0)
    , m_DistanceSq(0.0f)
    , m_InnerDistanceSq(0.0f)
    , m_LastDistanceSq(0.0f)
    , m_BreakDuration(0.0f)
    , m_ElapsedBeyond(0.0f)
    , m_LastCheckTime(0.0f)
{
    m_ShipA.Clear();
    m_ShipB.Clear();
}

// Retail: 0x06ec11c0
void CCndTetherBroke::Parse(INIReader& reader)
{
    m_ShipA = reader.GetValueString(0);
    m_ShipB = reader.GetValueString(1);
    m_DistanceSq = SquareIfGreater(reader.GetValueFloat(2));
    m_BreakDuration = reader.GetValueFloat(3);
    if (!reader.IsValueEmpty(4))
        m_InnerDistanceSq = SquareUnlessLess(reader.GetValueFloat(4));
}

// Parms (optional): +0 ship A, +4 ship B, +0xc byte "tether released".
// Retail: 0x06ec1330
bool CCndTetherBroke::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (FindContentPlayerState(m_Mission->PlayerID) == nullptr)
        return false;
    if (m_Mission->PlayerState->GetShipObject() == nullptr)
        return false;
    if (m_Mission->PlayerState->GetSystemRecord() == nullptr)
        return false;
    m_ShipAID = m_Mission->GetLabelShipID(&m_ShipA);
    m_ShipBID = m_Mission->GetLabelShipID(&m_ShipB);
    if ((m_ShipAID & ID_VALUE_MASK) == 0 || (m_ShipBID & ID_VALUE_MASK) == 0)
        return false;
    float const distance = (float)GetObjectDistanceSq(&m_ShipAID, &m_ShipBID);
    if (eventParms != nullptr)
    {
        pub::Controller::TetherObjectMessage const* const msg =
            static_cast<pub::Controller::TetherObjectMessage const*>(eventParms);
        if (msg->ShipID == m_ShipAID && msg->WatchedID == m_ShipBID)
            m_Tethered = (msg->TetherReleased == 0) ? 1 : 0;
    }
    if (m_Tethered == 0)
    {
        m_ElapsedBeyond = 0.0f;
        return false;
    }
    // Only while the limit is <= the distance (unordered fails).
    if (!(m_DistanceSq <= distance))
        return false;
    double const now = m_Mission->GetElapsedTime();
    // No step on the first check (+0x94 == 0).
    float timeStep = 0.0f;
    if (!(m_LastCheckTime == 0.0f))
        timeStep = (float)(now - m_LastCheckTime);
    m_LastCheckTime = (float)now;
    double distanceStep = 0.0;
    if (!(m_LastDistanceSq == 0.0f))
        distanceStep = (double)distance - m_LastDistanceSq;
    m_LastDistanceSq = distance;
    // Within the inner radius only a non-shrinking distance counts; unordered compares fail.
    if (!(m_InnerDistanceSq <= distance))
    {
        if (!(m_InnerDistanceSq > distance))
            return false;
        if (!(distanceStep >= 0.0))
            return false;
    }
    // Retail compares the unrounded sum.
    double const accumulated = (double)timeStep + m_ElapsedBeyond;
    m_ElapsedBeyond = (float)accumulated;
    return !(accumulated < m_BreakDuration);
}

// Retail: 0x06f242e0
double __cdecl GetObjectDistanceSq(unsigned int const* idA, unsigned int const* idB)
{
    Vector positionA;
    Vector positionB;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(*idA, positionA, orientation) != 0)
        return -1.0f;
    if (pub::SpaceObj::GetLocation(*idB, positionB, orientation) != 0)
        return -1.0f;
    // (dz*dz + dy*dy) + dx*dx on the x87 stack.
    double const dx = (double)positionA.x - positionB.x;
    double const dy = (double)positionA.y - positionB.y;
    double const dz = (double)positionA.z - positionB.z;
    return dz * dz + dy * dy + dx * dx;
}

// Retail: 0x06ec12f0
void CCndTetherBroke::OnActivate()
{
    m_ElapsedBeyond = 0.0f;
    m_LastDistanceSq = 0.0f;
    m_LastCheckTime = 0.0f;
    m_ShipAID = m_Mission->GetLabelShipID(&m_ShipA);
    m_ShipBID = m_Mission->GetLabelShipID(&m_ShipB);
}

// Retail: 0x06ec14d0
void CCndTetherBroke::Save(FILE* file)
{
    fprintf(file, "Cnd_TetherBroke = %f, %f\n", (double)m_ElapsedBeyond,
            (double)m_LastDistanceSq);
}

// Retail: 0x06ec1500
void CCndTetherBroke::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_TetherBroke"))
        {
            m_ElapsedBeyond = reader->GetValueFloat(0);
            m_LastDistanceSq = reader->GetValueFloat(1);
        }
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_Timer
// ---------------------------------------------------------------------------------------

// Retail leaves +0x0c/+0x10 unset (Parse and OnActivate write them before the
// first Matches).
// Retail: 0x06ec1560
CCndTimer::CCndTimer(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Elapsed(0.0f)
    , m_Duration(0.0f)
    , m_RunOnBase(1)
{
}

// Retail: 0x06ec1590
void CCndTimer::Parse(INIReader& reader)
{
    m_Duration = reader.GetValueFloat(0);
    if (!reader.IsValueEmpty(1))
    {
        float const upper = reader.GetValueFloat(1);
        float const lower = m_Duration;
        float const randUnit = (float)rand() * RAND_UNIT_SCALE;
        m_Duration = (upper - lower) * randUnit + lower;
    }
    if (reader.IsValueEmpty(2))
        return;

    if (_stricmp(reader.GetValueString(2), "RUN_ON_BASE") == 0)
    {
        m_RunOnBase = 1;
        return;
    }
    if (_stricmp(reader.GetValueString(2), "RUN_IN_SPACE_ONLY") == 0)
        m_RunOnBase = 0;
}

// EventParms is the float* delta the tick message (0x20) carries; docked time
// counts only with RUN_ON_BASE.
// Retail: 0x06ec1660
bool CCndTimer::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    CContentPlayerState* player = GetMissionPlayerState(m_Mission);
    if (player == nullptr)
        return false;
    if (player->GetShipObject() == nullptr && m_RunOnBase == 0)
        return false;
    float const* delta = static_cast<float const*>(eventParms);
    if (delta != nullptr)
        m_Elapsed = m_Elapsed + *delta;
    return !(m_Elapsed < m_Duration);
}

// Retail: 0x06ec1650
void CCndTimer::OnActivate()
{
    m_Elapsed = 0.0f;
}

// Retail: 0x06ec16c0
void CCndTimer::Save(FILE* file)
{
    fprintf(file, "Cnd_Timer = %f\n", (double)m_Elapsed);
}

// Retail: 0x06ec16e0
void CCndTimer::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("Cnd_Timer"))
            m_Elapsed = reader->GetValueFloat(0);
    }
}

// ---------------------------------------------------------------------------------------
// Cnd_TLEntered / Cnd_TLExited
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec1730
CCndTlEntered::CCndTlEntered(CMissionScript* inMission)
    : CCnd(inMission)
    , m_ShipID(0)
    , m_RingAID(0)
    , m_RingBID(0)
{
    m_ShipLabel.Clear();
    m_RingA.Clear();
    m_RingB.Clear();
}

// Retail: 0x06ec1830
void CCndTlEntered::Parse(INIReader& reader)
{
    m_ShipLabel = reader.GetValueString(0);
    m_RingA = reader.GetValueString(1);
    m_RingB = reader.GetValueString(2);
    m_RingAID = pub::GetNicknameID(m_RingA.Data);
    m_RingBID = pub::GetNicknameID(m_RingB.Data);
}

// Ring A is the entrance ring, ring B the exit ring; the ship is re-resolved
// every call.
// Retail: 0x06ec1900
bool CCndTlEntered::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
    if ((m_ShipID & ID_VALUE_MASK) == 0)
        return false;
    pub::Controller::TradelaneMessage const* lane =
        static_cast<pub::Controller::TradelaneMessage const*>(eventParms);
    if (lane->ShipID != m_ShipID)
        return false;
    if (lane->EntranceRingID != m_RingAID)
        return false;
    return lane->ExitRingID == m_RingBID;
}

// Retail: 0x06ec1b20
void CCndTlEntered::OnActivate()
{
    m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
}

// Retail: 0x06ec1950
CCndTlExited::CCndTlExited(CMissionScript* inMission)
    : CCnd(inMission)
    , m_ShipID(0)
    , m_RingBID(0)
    , m_RingAID(0)
{
    m_ShipLabel.Clear();
    m_RingA.Clear();
    m_RingB.Clear();
}

// Retail: 0x06ec1a20
void CCndTlExited::Parse(INIReader& reader)
{
    m_ShipLabel = reader.GetValueString(0);
    m_RingA = reader.GetValueString(1);
    if (_stricmp(m_RingA.Data, "ANY") != 0)
        m_RingAID = pub::GetNicknameID(m_RingA.Data);
    if (reader.IsValueEmpty(2))
        return;
    m_RingB = reader.GetValueString(2);
    m_RingBID = pub::GetNicknameID(m_RingB.Data);
}

// The exit ring is tested against m_RingAID (+0xb0), the entrance ring against
// m_RingBID (+0xac), the reverse of Cnd_TLEntered; an unset ring id matches any ring.
// Retail: 0x06ec1b40
bool CCndTlExited::Matches(pub::Controller::Message /*EventId*/, void const* eventParms)
{
    if (eventParms == nullptr)
        return false;
    m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
    if ((m_ShipID & ID_VALUE_MASK) == 0)
        return false;
    pub::Controller::TradelaneMessage const* lane =
        static_cast<pub::Controller::TradelaneMessage const*>(eventParms);
    if (lane->ShipID != m_ShipID)
        return false;
    if ((m_RingAID & ID_VALUE_MASK) != 0 && lane->ExitRingID != m_RingAID)
        return false;
    if ((m_RingBID & ID_VALUE_MASK) != 0 && lane->EntranceRingID != m_RingBID)
        return false;
    return true;
}

// FUN_06ec1b20 (Cnd_TLEntered's).
void CCndTlExited::OnActivate()
{
    m_ShipID = m_Mission->GetLabelShipID(&m_ShipLabel);
}

// ---------------------------------------------------------------------------------------
// Cnd_True
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec1bb0
CCndTrue::CCndTrue(CMissionScript* inMission)
    : CCnd(inMission)
{
}

// Retail: 0x06ebf6f0
void CCndTrue::Parse(INIReader& /*Reader*/)
{
}

// Retail: 0x06ec1bd0
bool CCndTrue::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    return true;
}

// ---------------------------------------------------------------------------------------
// Cnd_WatchTrigger
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec42a0
CCndWatchTrigger::CCndWatchTrigger(CMissionScript* inMission)
    : CCnd(inMission)
    , m_WatchedTriggerID(0)
    , m_WantedState(0)
{
}

// Retail: 0x06ec4310
void CCndWatchTrigger::Parse(INIReader& reader)
{
    m_WatchedTriggerID = CreateID(reader.GetValueString(0));
    m_WantedState = CreateID(reader.GetValueString(1));
}

// LAB_06ec4350 (the trigger map mission+0x1b0). ON matches ACTIVE, OFF matches INACTIVE or
// COMPLETE.
bool CCndWatchTrigger::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    TriggerMap::const_iterator found = m_Mission->GetTriggerMap().find(m_WatchedTriggerID);
    if (found == m_Mission->GetTriggerMap().end())
        return false;
    int const state = found->second.State;
    if (m_WantedState == ID_STATE_ACTIVE && state == TRIGGER_STATE_ACTIVE)
        return true;
    if (m_WantedState == ID_STATE_INACTIVE && state == TRIGGER_STATE_INACTIVE)
        return true;
    if (m_WantedState == ID_STATE_COMPLETE && state == TRIGGER_STATE_COMPLETE)
        return true;
    if (m_WantedState == ID_STATE_ON && state == TRIGGER_STATE_ACTIVE)
        return true;
    if (m_WantedState == ID_STATE_OFF)
        return state == TRIGGER_STATE_INACTIVE || state == TRIGGER_STATE_COMPLETE;
    return false;
}

// ---------------------------------------------------------------------------------------
// Cnd_WatchVibe
// ---------------------------------------------------------------------------------------

// Retail: 0x06ec43e0
CCndWatchVibe::CCndWatchVibe(CMissionScript* inMission)
    : CCnd(inMission)
    , m_Compare(CND_VIBE_LESS)
    , m_ObjectAID(0)
    , m_ObjectBID(0)
    , m_Value(0.0f)
{
    m_ObjectA.Clear();
    m_ObjectB.Clear();
}

// Retail: 0x06ec44d0
void CCndWatchVibe::Parse(INIReader& reader)
{
    m_ObjectA = reader.GetValueString(0);
    m_ObjectB = reader.GetValueString(1);
    if (IsNumericToken(reader.GetValueString(2)))
    {
        m_Value = reader.GetValueFloat(2);
    }
    else
    {
        FixedString<0x40> repName;
        repName.Clear();
        repName = reader.GetIndexedValue(2);
        m_Value = GetRepValueFromName(m_Mission, repName);
    }
    if (reader.IsValueEmpty(3))
        return;
    if (_stricmp(reader.GetValueString(3), "lt") == 0)
    {
        m_Compare = CND_VIBE_LESS;
        return;
    }
    if (_stricmp(reader.GetValueString(3), "gt") == 0)
    {
        m_Compare = CND_VIBE_GREATER;
        return;
    }
    if (_stricmp(reader.GetValueString(3), "eq") == 0)
        m_Compare = CND_VIBE_EQUAL;
}

// A's attitude towards B. Retail's "lt" is less or equal and "gt" is not less
// (both false on NaN).
// Retail: 0x06ec4670
bool CCndWatchVibe::Matches(pub::Controller::Message /*EventId*/, void const* /*EventParms*/)
{
    if ((m_ObjectAID & ID_VALUE_MASK) == 0)
        m_ObjectAID = m_Mission->GetLabelObjectID(&m_ObjectA);
    if ((m_ObjectBID & ID_VALUE_MASK) == 0)
        m_ObjectBID = m_Mission->GetLabelObjectID(&m_ObjectB);
    if ((m_ObjectAID & ID_VALUE_MASK) == 0)
        return false;
    if ((m_ObjectBID & ID_VALUE_MASK) == 0)
        return false;
    int repA = 0;
    int repB = 0;
    float attitude = 0.0f;
    pub::SpaceObj::GetRep(m_ObjectAID, repA);
    pub::SpaceObj::GetRep(m_ObjectBID, repB);
    pub::Reputation::GetAttitude(repA, repB, attitude);
    if (m_Compare == CND_VIBE_LESS)
        return attitude < m_Value || attitude == m_Value;
    if (m_Compare == CND_VIBE_GREATER)
        return attitude >= m_Value;
    if (m_Compare == CND_VIBE_EQUAL)
        return attitude == m_Value;
    return false;
}

// Retail: 0x06ec4640
void CCndWatchVibe::OnActivate()
{
    m_ObjectAID = m_Mission->GetLabelObjectID(&m_ObjectA);
    m_ObjectBID = m_Mission->GetLabelObjectID(&m_ObjectB);
}
