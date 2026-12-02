// The mission objectives: CMissionObjective, the [NNObjective] types (CNNObjectiveBase and the
// nav marker, ids and rep_inst types), the objective factory with its load and save, and
// MissionObjectiveList.
//
// Declared in MissionObject.h; the mission object that owns them is in MissionObject.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "Missions/MissionObject.h"

#include "Core/ContentInternal.h"    // g_ContentNextUniqueID (DAT_06fce76c)
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"             // CContentGuide (mission ship slot +0x68)
#include "Missions/MissionDialogs.h"     // TU28 g_MissionDialogs / MissionDialog ([Dialog])
#include "Missions/MissionObjList.h"     // LoadObjList (TU40 FUN_06f25260), CObjListDirective
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "SpaceSupport/SpacePaths.h"         // BuildNNPath (TU53 FUN_06f5ea40)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53 FUN_06f66c80)
#include "Encounters/Formations.h"         // FindFormation (TU31 FUN_06efd1a0)
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650)
#include "NPCs/NpcNames.h"           // TU42 NPC names (FUN_06f319b0 / 06f319d0 / 06f31910 / 06f31d40)
#include "RandomMissions/RandomMissionGen.h"   // FindVoiceProperties (FUN_06fa6e50)
#include "Encounters/RandomEncounters.h"   // TU31 CRandEncParams / CRandEncPopulator and their factories
#include "Universe/SystemConnections.h"  // TU41 FUN_06f2a240 / FUN_06f2a190 / FUN_06f29c10
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (+0x48)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE
#include "Common/NewCharDB.h"     // pub::m_StateGraph::get_state_graph
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Port/MsvcrtCompat.h"
#include "Server/SpaceObjInfo.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string.h>


// ---------------------------------------------------------------------------------------
// CMissionObjective (base, vtable 06fb8ccc)
// ---------------------------------------------------------------------------------------

// FUN_06f19f90 (base part).
CMissionObjective::CMissionObjective(CMissionObject* inMission)
    : m_Hidden(0)
    , m_IDs(0)
    , m_Index(-1)
    , m_Mission(inMission)
    , m_PlayerState(nullptr)
{
    m_Nickname.Clear();
    // The inline MissionObjective ctor sets Type 1; after the vtable store Type = 4.
    m_Objective.type = 4;
    if (m_Mission != nullptr)
        m_PlayerState = m_Mission->m_PlayerState;
}

// Base part of the slot 5 clones (inlined in all eight).
CMissionObjective::CMissionObjective(CMissionObjective const& other)
    : m_Hidden(other.m_Hidden)
    , m_Nickname(other.m_Nickname)
    , m_IDs(other.m_IDs)
    , m_Index(other.m_Index)
    , m_Mission(other.m_Mission)
    , m_PlayerState(other.m_PlayerState)
    , m_Objective(other.m_Objective)
{
}

// FUN_06f1a5c0.
CMissionObjective::~CMissionObjective()
{
}

// FUN_06f1a980.
bool CMissionObjective::IsSame(CMissionObjective* other)
{
    int otherType = other->GetType();
    if (GetType() != otherType)
        return false;
    return m_Objective.description == other->m_Objective.description;
}

// FUN_06f1d430. Every objective parser inlines the same test on its TString copy.
bool __cdecl IsNumberText(char const* text)
{
    if (text == nullptr)
        return false;
    char const lead = text[0];
    if (lead == '\0')
        return false;
    if (lead >= '0' && lead <= '9')
        return true;
    return lead == '-';
}

namespace
{

    // FUN_06ea9f40 copy of value Index into a TString<0x40> (null -> empty), as the parsers do
    // before the number test.
    void CopyValue(FixedString<0x40>& out, INIReader* reader, unsigned int valueIndex)
    {
        out.length = 0;
        out.data[0] = '\0';
        out = reader->GetValueString(valueIndex);
    }

    // FmtStr::destroy followed by zeroing its six dwords.
    void DestroyAndZero(FmtStr& text)
    {
        text.Destroy();
        std::memset(&text, 0, sizeof(text));
    }

    // Slot 1 of types 5 and 6 (LAB_06f1b030). Retail quirk: the position is stored +0x48 =
    // value 8, +0x4c = value 7, +0x50 = value 6, the reverse of the x, y, z order slot 2
    // writes, so retail reloads such a save swapped.
    void ParseType56(CMissionObjective& objective, INIReader* reader, int& repInstance,
                     unsigned int& systemID, FmtStr::NavMarker& marker)
    {
        objective.m_IDs = reader->GetValueInt(1);
        systemID = (unsigned int)reader->GetValueInt(2);
        repInstance = reader->GetValueInt(3);
        marker.field04 = reader->GetValueInt(4);
        marker.systemID = (unsigned int)reader->GetValueInt(5);
        float const value7 = reader->GetValueFloat(7);
        float const value8 = reader->GetValueFloat(8);
        float const value6 = reader->GetValueFloat(6);
        std::memcpy(&marker.position.x, &value8, sizeof(float));
        std::memcpy(&marker.position.y, &value7, sizeof(float));
        std::memcpy(&marker.position.z, &value6, sizeof(float));
    }

    // Slot 2 of types 5 and 6 (LAB_06f1b0d0).
    void SaveType56(CMissionObjective const& objective, FILE* file, int repInstance,
                    unsigned int systemID, FmtStr::NavMarker const& marker)
    {
        fprintf(file, "%d, ", objective.m_IDs);
        fprintf(file, "%u, ", systemID);
        fprintf(file, "%u, ", (unsigned int)repInstance);
        fprintf(file, "%d, ", marker.field04);
        fprintf(file, "%u, ", marker.systemID);
        fprintf(file, "%f, %f, %f ", (double)marker.position.x,
                (double)marker.position.y, (double)marker.position.z);
        fprintf(file, "END");
    }

    // Slot 3 of types 5 and 6 (LAB_06f1b150). The objective's cached player state is not
    // null-tested.
    void BuildType56(CMissionObjective& objective, int const& repInstance,
                     unsigned int const& systemID, FmtStr::NavMarker const& marker)
    {
        FmtStr& text = objective.m_Objective.description;
        text.Destroy();
        DestroyAndZero(text);
        text.BeginMadLib((unsigned int)objective.m_IDs);
        text.AppendSystem(systemID);
        if (FindContentPlayerState(objective.m_Mission->m_PlayerID) != nullptr &&
            objective.m_PlayerState->m_ShipObject != nullptr && repInstance != -1)
            text.AppendRepInstance(repInstance);
        text.AppendNavMarker(marker);
        text.EndMadLib();
    }

    // Slots 1 of navmarker / rep_inst: value 1 is a system id number or a system nickname.
    void ParseSystemValue(unsigned int& systemID, INIReader* reader)
    {
        FixedString<0x40> text;
        CopyValue(text, reader, 1);
        if (IsNumberText(text.data))
            systemID = (unsigned int)reader->GetValueInt(1);
        else
            pub::GetSystemID(systemID, text.data);
    }

    // Values 4, 5, 6 are read in the order 5, 4, 6.
    void ParsePosition(Vector* out, INIReader* reader)
    {
        float const value5 = reader->GetValueFloat(5);
        float const value4 = reader->GetValueFloat(4);
        float const value6 = reader->GetValueFloat(6);
        std::memcpy(&out->x, &value4, sizeof(float));
        std::memcpy(&out->y, &value5, sizeof(float));
        std::memcpy(&out->z, &value6, sizeof(float));
    }

    void SavePosition(FILE* file, Vector const* in, char const* format)
    {
        fprintf(file, format, (double)in->x, (double)in->y,
                (double)in->z);
    }
}

// ---------------------------------------------------------------------------------------
// Type 1 "base" (vtable 06fb8d20)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 1.
CNNObjectiveBase::CNNObjectiveBase(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
}

// LAB_06f1a9c0: value 1 is a base id number or a base nickname.
void CNNObjectiveBase::Parse(INIReader* reader)
{
    FixedString<0x40> text;
    CopyValue(text, reader, 1);
    if (IsNumberText(text.data))
        m_BaseID = (unsigned int)reader->GetValueInt(1);
    else
        pub::GetBaseID(m_BaseID, text.data);
    m_IDs = reader->GetValueInt(2);
}

// LAB_06f1aa80.
void CNNObjectiveBase::Save(FILE* file)
{
    fprintf(file, "%u, ", m_BaseID);
    fprintf(file, "%d", m_IDs);
}

// FUN_06f1aab0. Retail destroys the FmtStr twice.
bool CNNObjectiveBase::BuildDescription()
{
    FmtStr& text = m_Objective.description;
    text.Destroy();
    DestroyAndZero(text);
    text.BeginMadLib((unsigned int)m_IDs);
    text.AppendBase(m_BaseID);
    text.EndMadLib();
    return true;
}

// LAB_06ee9e10.
int CNNObjectiveBase::GetType() { return NNOBJ_BASE; }

// FUN_06f1a010: new(0x3c).
CMissionObjective* CNNObjectiveBase::Clone() { return new CNNObjectiveBase(*this); }

// ---------------------------------------------------------------------------------------
// Type 2 "navmarker" (vtable 06fb8d04)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 2.
CNNObjectiveNavMarker::CNNObjectiveNavMarker(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
}

// LAB_06f1ab00.
void CNNObjectiveNavMarker::Parse(INIReader* reader)
{
    ParseSystemValue(m_Marker.systemID, reader);
    m_IDs = reader->GetValueInt(2);
    m_Marker.field04 = reader->GetValueInt(3);
    ParsePosition(&m_Marker.position, reader);
}

// LAB_06f1abf0.
void CNNObjectiveNavMarker::Save(FILE* file)
{
    fprintf(file, "%u, ", m_Marker.systemID);
    fprintf(file, "%d, ", m_IDs);
    fprintf(file, "%d, ", m_Marker.field04);
    SavePosition(file, &m_Marker.position, "%f, %f, %f");
}

// LAB_06f1ac50.
bool CNNObjectiveNavMarker::BuildDescription()
{
    FmtStr& text = m_Objective.description;
    text.Destroy();
    DestroyAndZero(text);
    text.BeginMadLib((unsigned int)m_IDs);
    text.AppendNavMarker(m_Marker);
    text.EndMadLib();
    return true;
}

// LAB_06ee9660.
int CNNObjectiveNavMarker::GetType() { return NNOBJ_NAVMARKER; }

// FUN_06f1a0a0: new(0x4c).
CMissionObjective* CNNObjectiveNavMarker::Clone() { return new CNNObjectiveNavMarker(*this); }

// ---------------------------------------------------------------------------------------
// Type 3 "ids" (vtable 06fb8ce8)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 3.
CNNObjectiveIDs::CNNObjectiveIDs(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
}

// FUN_06f1aca0.
void CNNObjectiveIDs::Parse(INIReader* reader)
{
    m_IDs = reader->GetValueInt(1);
}

// LAB_06f1acc0.
void CNNObjectiveIDs::Save(FILE* file)
{
    fprintf(file, "%d", m_IDs);
}

// LAB_06f1ace0.
bool CNNObjectiveIDs::BuildDescription()
{
    FmtStr& text = m_Objective.description;
    text.Destroy();
    DestroyAndZero(text);
    text.BeginMadLib((unsigned int)m_IDs);
    text.AppendString((unsigned int)m_IDs);
    text.EndMadLib();
    return true;
}

// LAB_06f5e540.
int CNNObjectiveIDs::GetType() { return NNOBJ_IDS; }

// FUN_06f1a140: new(0x38).
CMissionObjective* CNNObjectiveIDs::Clone() { return new CNNObjectiveIDs(*this); }

// ---------------------------------------------------------------------------------------
// Type 4 "rep_inst" (vtable 06fb8cb0)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 4 (base ctor inlined).
CNNObjectiveRepInst::CNNObjectiveRepInst(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
    m_Label.length = 0;
    m_Label.data[0] = '\0';
}

// LAB_06f1ad30.
void CNNObjectiveRepInst::Parse(INIReader* reader)
{
    ParseSystemValue(m_Marker.systemID, reader);
    m_IDs = reader->GetValueInt(2);
    m_Marker.field04 = reader->GetValueInt(3);
    ParsePosition(&m_Marker.position, reader);
    m_Label = reader->GetValueString(7);
}

// LAB_06f1ae70.
void CNNObjectiveRepInst::Save(FILE* file)
{
    fprintf(file, "%u, ", m_Marker.systemID);
    fprintf(file, "%d, ", m_IDs);
    fprintf(file, "%d, ", m_Marker.field04);
    SavePosition(file, &m_Marker.position, "%f, %f, %f, ");
    fprintf(file, "%s", m_Label.data);
}

// LAB_06f1aee0 (GetLabelObjectID inlined). The reputation is -1 when there is no object or
// GetRep fails.
bool CNNObjectiveRepInst::BuildDescription()
{
    unsigned int objID = m_Mission->GetLabelObjectID(&m_Label);
    int rep = -1;
    if ((objID & ID_VALUE_MASK) != 0 && pub::SpaceObj::GetRep(objID, rep) != 0)
        rep = -1;
    FmtStr& text = m_Objective.description;
    text.Destroy();
    DestroyAndZero(text);
    text.BeginMadLib((unsigned int)m_IDs);
    text.AppendRepInstance(rep);
    text.AppendNavMarker(m_Marker);
    text.EndMadLib();
    return true;
}

// LAB_06f25080.
int CNNObjectiveRepInst::GetType() { return NNOBJ_REP_INST; }

// FUN_06f1a1d0: new(0x80).
CMissionObjective* CNNObjectiveRepInst::Clone() { return new CNNObjectiveRepInst(*this); }

// ---------------------------------------------------------------------------------------
// Types 5 and 6 (vtables 06fb8c94 / 06fb8c78)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 5.
CNNObjectiveType5::CNNObjectiveType5(CMissionObject* inMission)
    : CMissionObjective(inMission)
    , m_RepInstance(-1)
    , m_SystemID(0)
{
}

void CNNObjectiveType5::Parse(INIReader* reader) { ParseType56(*this, reader, m_RepInstance, m_SystemID, m_Marker); }
void CNNObjectiveType5::Save(FILE* file) { SaveType56(*this, file, m_RepInstance, m_SystemID, m_Marker); }
bool CNNObjectiveType5::BuildDescription() { BuildType56(*this, m_RepInstance, m_SystemID, m_Marker); return true; }
// LAB_06ee99a0.
int CNNObjectiveType5::GetType() { return NNOBJ_TYPE5; }
// FUN_06f1a280: new(0x54).
CMissionObjective* CNNObjectiveType5::Clone() { return new CNNObjectiveType5(*this); }

// FUN_06f19cd0 case 6.
CNNObjectiveType6::CNNObjectiveType6(CMissionObject* inMission)
    : CMissionObjective(inMission)
    , m_RepInstance(-1)
    , m_SystemID(0)
{
}

void CNNObjectiveType6::Parse(INIReader* reader) { ParseType56(*this, reader, m_RepInstance, m_SystemID, m_Marker); }
void CNNObjectiveType6::Save(FILE* file) { SaveType56(*this, file, m_RepInstance, m_SystemID, m_Marker); }
bool CNNObjectiveType6::BuildDescription() { BuildType56(*this, m_RepInstance, m_SystemID, m_Marker); return true; }
// LAB_06f250c0.
int CNNObjectiveType6::GetType() { return NNOBJ_TYPE6; }
// FUN_06f1a330: new(0x54).
CMissionObjective* CNNObjectiveType6::Clone() { return new CNNObjectiveType6(*this); }

// ---------------------------------------------------------------------------------------
// Type 7 (vtable 06fb8c5c)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 7 (base ctor inlined).
CNNObjectiveType7::CNNObjectiveType7(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
}

// FUN_06f1a560 (deleting form 06f1a540).
CNNObjectiveType7::~CNNObjectiveType7()
{
}

// FUN_06ebf6f0.
void CNNObjectiveType7::Parse(INIReader* reader) { (void)reader; }
void CNNObjectiveType7::Save(FILE* file) { (void)file; }

// LAB_06f1b1e0.
bool CNNObjectiveType7::BuildDescription()
{
    DestroyAndZero(m_Objective.description);
    m_Objective.description = m_Text;
    return true;
}

// LAB_06f250d0.
int CNNObjectiveType7::GetType() { return NNOBJ_TYPE7; }

// FUN_06f1a3e0: new(0x50).
CMissionObjective* CNNObjectiveType7::Clone() { return new CNNObjectiveType7(*this); }

// ---------------------------------------------------------------------------------------
// Type 8 (vtable 06fb8c40)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 8.
CNNObjectiveType8::CNNObjectiveType8(CMissionObject* inMission)
    : CMissionObjective(inMission)
{
}

// FUN_06ebf6f0.
void CNNObjectiveType8::Parse(INIReader* reader) { (void)reader; }
void CNNObjectiveType8::Save(FILE* file) { (void)file; }

// LAB_06f1b210.
bool CNNObjectiveType8::BuildDescription()
{
    FmtStr& description = m_Objective.description;
    DestroyAndZero(description);
    description.BeginMadLib((unsigned int)m_IDs);
    description.AppendInt(m_Value);
    description.EndMadLib();
    return true;
}

// LAB_06f1a480.
int CNNObjectiveType8::GetType() { return NNOBJ_TYPE8; }

// FUN_06f1a490: new(0x3c).
CMissionObjective* CNNObjectiveType8::Clone() { return new CNNObjectiveType8(*this); }

// ---------------------------------------------------------------------------------------
// Factory, [NNObjective] load/save
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0. Any other type skips the store and returns whether *Out is already set.
bool __cdecl CreateMissionObjective(int type, CMissionObject* mission, CMissionObjective** out)
{
    switch (type)
    {
    case NNOBJ_BASE:
        *out = new CNNObjectiveBase(mission);
        break;
    case NNOBJ_NAVMARKER:
        *out = new CNNObjectiveNavMarker(mission);
        break;
    case NNOBJ_IDS:
        *out = new CNNObjectiveIDs(mission);
        break;
    case NNOBJ_REP_INST:
        *out = new CNNObjectiveRepInst(mission);
        break;
    case NNOBJ_TYPE5:
        *out = new CNNObjectiveType5(mission);
        break;
    case NNOBJ_TYPE6:
        *out = new CNNObjectiveType6(mission);
        break;
    case NNOBJ_TYPE7:
        *out = new CNNObjectiveType7(mission);
        break;
    case NNOBJ_TYPE8:
        *out = new CNNObjectiveType8(mission);
        break;
    default:
        break;
    }
    return *out != nullptr;
}

// FUN_06f1a610.
bool __cdecl DeleteMissionObjective(CMissionObjective** objective)
{
    if (*objective != nullptr)
    {
        delete *objective;
        *objective = nullptr;
    }
    return true;
}

// FUN_06f1a630. The factory result of "type" is not tested: a type outside 1..8 before any
// valid one calls Parse through null, as retail does.
void __cdecl LoadNNObjective(INIReader* reader, CMissionObject* mission, MissionObjectiveList* list)
{
    IDString nicknameID;
    nicknameID.Clear();
    unsigned char hiddenValue = 0;
    CMissionObjective* objective = nullptr;
    // Retail never initialises this local; every [NNObjective] in the shipped DATA has a state
    // key, so the port's 0 is never observed.
    int state = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            // Retail uses MSVCRT atoi, which keeps all 32 bits of a saved hash id; UCRT atoi
            // saturates above INT_MAX and would break the later Act_SetNNObj lookup.
            nicknameID.m_ID = (unsigned int)MsvcrtAtoi(reader->GetValueString(0));
            if (nicknameID.m_ID == 0)
                nicknameID.m_ID = CreateID(reader->GetValueString(0));
        }
        else if (reader->IsValue("type"))
        {
            FixedString<0x40> text;
            CopyValue(text, reader, 0);
            int type = 0;
            if (IsNumberText(text.data))
            {
                type = reader->GetValueInt(0);
                if (type == 0)
                    continue;
            }
            else if (_stricmp(reader->GetValueString(0), "navmarker") == 0)
                type = NNOBJ_NAVMARKER;
            else if (_stricmp(reader->GetValueString(0), "base") == 0)
                type = NNOBJ_BASE;
            else if (_stricmp(reader->GetValueString(0), "ids") == 0)
                type = NNOBJ_IDS;
            else if (_stricmp(reader->GetValueString(0), "rep_inst") == 0)
                type = NNOBJ_REP_INST;
            else
                continue;
            CreateMissionObjective(type, mission, &objective);
            objective->Parse(reader);
        }
        else if (reader->IsValue("state"))
        {
            FixedString<0x40> text;
            CopyValue(text, reader, 0);
            if (IsNumberText(text.data))
            {
                state = reader->GetValueInt(0);
            }
            else
            {
                state = 10;
                if (_stricmp("ACTIVE", reader->GetValueString(0)) == 0)
                    hiddenValue = 0;
                else if (_stricmp("HIDDEN", reader->GetValueString(0)) == 0)
                    hiddenValue = 1;
            }
        }
        else if (reader->IsValue("hidden"))
        {
            hiddenValue = reader->GetValueBool(0) ? 1 : 0;
        }
    }

    if (objective == nullptr)
        return;
    objective->m_Nickname = nicknameID;
    objective->m_Objective.type = (unsigned int)state;
    objective->m_Hidden = hiddenValue;
    list->m_Objectives.push_back(objective);
}

// FUN_06f1a8e0.
void __cdecl SaveNNObjectives(FILE* file, MissionObjectiveList* list)
{
    std::list<CMissionObjective*>::iterator it = list->m_Objectives.begin();
    for (; it != list->m_Objectives.end(); ++it)
    {
        CMissionObjective* objective = *it;
        fprintf(file, "[NNObjective]\n");
        fprintf(file, "nickname = %u\n", objective->m_Nickname.m_ID);
        fprintf(file, "type = %d, ", objective->GetType());
        objective->Save(file);
        fprintf(file, "\n");
        fprintf(file, "state = %d\n", (int)objective->m_Objective.type);
        fprintf(file, "hidden = %d\n", objective->m_Hidden != 0 ? 1 : 0);
        fprintf(file, "\n");
    }
}

// ---------------------------------------------------------------------------------------
// MissionObjectiveList (vtables 06fb479c / 06fb478c)
// ---------------------------------------------------------------------------------------

// FUN_06f1ca70.
MissionObjectiveList::MissionObjectiveList()
{
}

// Inlined in FUN_06f1cee0.
MissionObjectiveList::MissionObjectiveList(MissionObjectiveList const& other)
{
    *this = other;
}

// 06eb7900.
MissionObjectiveList::~MissionObjectiveList()
{
    Clear();
}

// FUN_06f1cb40 (the erase is vslot 3 = 06eb7850).
void MissionObjectiveList::Clear()
{
    std::list<CMissionObjective*>::iterator it = m_Objectives.begin();
    while (it != m_Objectives.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Objectives.erase(it);
    }
}

// FUN_06f1caa0 (Clear inlined).
MissionObjectiveList& MissionObjectiveList::operator=(MissionObjectiveList const& other)
{
    Clear();
    std::list<CMissionObjective*>::const_iterator it = other.m_Objectives.begin();
    for (; it != other.m_Objectives.end(); ++it)
        m_Objectives.push_back((*it)->Clone());
    return *this;
}

// FUN_06f1cb80.
void MissionObjectiveList::EraseRange(std::list<CMissionObjective*>::iterator first,
                                       std::list<CMissionObjective*>::iterator last)
{
    while (first != last)
    {
        if (*first != nullptr)
            delete *first;
        first = m_Objectives.erase(first);
    }
}

// FUN_06f1cbc0.
void MissionObjectiveList::InsertClones(std::list<CMissionObjective*>::iterator where,
                                         MissionObjectiveList const* source,
                                         CMissionObject* inMission)
{
    std::list<CMissionObjective*>::const_iterator it = source->m_Objectives.begin();
    for (; it != source->m_Objectives.end(); ++it)
    {
        CMissionObjective* copy = (*it)->Clone();
        copy->m_Mission = inMission;
        m_Objectives.insert(where, copy);
    }
}

// FUN_06f1cc40.
CMissionObjective* MissionObjectiveList::Add(int type, CMissionObject* inMission)
{
    CMissionObjective* created = nullptr;
    CreateMissionObjective(type, inMission, &created);
    if (created != nullptr)
        m_Objectives.push_back(created);
    return created;
}

// FUN_06f1ccb0.
void MissionObjectiveList::PopFront()
{
    if (m_Objectives.empty())
        return;
    if (m_Objectives.front() != nullptr)
    {
        delete m_Objectives.front();
        m_Objectives.front() = nullptr;
    }
    m_Objectives.pop_front();
}

// FUN_06f1cd00.
int MissionObjectiveList::GetFrontType()
{
    if (m_Objectives.empty())
        return 0;
    return m_Objectives.front()->GetType();
}

// FUN_06f1cd20.
CMissionObjective* MissionObjectiveList::GetFront()
{
    if (m_Objectives.empty())
        return nullptr;
    return m_Objectives.front();
}
