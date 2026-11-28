// The mission objectives: FMissionObjective, the [NNObjective] types (FNNObjectiveBase and the
// nav marker, ids and rep_inst types), the objective factory with its load and save, and
// FMissionObjectiveList.
//
// Declared in MissionObject.h; the mission object that owns them is in MissionObject.cpp.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#include "Missions/MissionObject.h"

#include "Core/ContentInternal.h"    // GContentNextUniqueId (DAT_06fce76c)
#include "Core/ContentPlayerState.h"
#include "Guides/Guides.h"             // FContentGuide (mission ship slot +0x68)
#include "Missions/MissionDialogs.h"     // TU28 GMissionDialogs / FMissionDialog ([Dialog])
#include "Missions/MissionObjList.h"     // LoadObjList (TU40 FUN_06f25260), FObjListDirective
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "SpaceSupport/SpacePaths.h"         // BuildNnPath (TU53 FUN_06f5ea40)
#include "SpaceSupport/DockQueues.h"         // PlaceFormationBlocks (TU53 FUN_06f66c80)
#include "Encounters/Formations.h"         // FindFormation (TU31 FUN_06efd1a0)
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650)
#include "NPCs/NpcNames.h"           // TU42 NPC names (FUN_06f319b0 / 06f319d0 / 06f31910 / 06f31d40)
#include "RandomMissions/RandomMissionGen.h"   // FindVoiceProperties (FUN_06fa6e50)
#include "Encounters/RandomEncounters.h"   // TU31 FRandEncParams / FRandEncPopulator and their factories
#include "Universe/SystemConnections.h"  // TU41 FUN_06f2a240 / FUN_06f2a190 / FUN_06f29c10
#include "Universe/SystemInfo.h"         // FSystemInfo::SystemId (+0x48)
#include "common_id.h"
#include "common_ini.h"
#include "common_misc.h"        // SUBOBJ_ID_NONE
#include "common_newchar.h"     // pub::StateGraph::get_state_graph
#include "server_pub.h"
#include "server_controller.h"
#include "msvcrt_compat.h"
#include "server_cobject.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string.h>


// ---------------------------------------------------------------------------------------
// FMissionObjective (base, vtable 06fb8ccc)
// ---------------------------------------------------------------------------------------

// FUN_06f19f90 (base part).
FMissionObjective::FMissionObjective(FMissionObject* InMission)
    : bHidden(0)
    , Ids(0)
    , Index(-1)
    , Mission(InMission)
    , PlayerState(nullptr)
{
    Nickname.clear();
    // The inline MissionObjective ctor sets Type 1; after the vtable store Type = 4.
    Objective.Type = 4;
    if (Mission != nullptr)
        PlayerState = Mission->PlayerState;
}

// Base part of the slot 5 clones (inlined in all eight).
FMissionObjective::FMissionObjective(FMissionObjective const& Other)
    : bHidden(Other.bHidden)
    , Nickname(Other.Nickname)
    , Ids(Other.Ids)
    , Index(Other.Index)
    , Mission(Other.Mission)
    , PlayerState(Other.PlayerState)
    , Objective(Other.Objective)
{
}

// FUN_06f1a5c0.
FMissionObjective::~FMissionObjective()
{
}

// FUN_06f1a980.
bool FMissionObjective::IsSame(FMissionObjective* Other)
{
    int OtherType = Other->GetType();
    if (GetType() != OtherType)
        return false;
    return Objective.Description == Other->Objective.Description;
}

// FUN_06f1d430. Every objective parser inlines the same test on its TString copy.
bool __cdecl IsNumberText(char const* Text)
{
    if (Text == nullptr)
        return false;
    char const Lead = Text[0];
    if (Lead == '\0')
        return false;
    if (Lead >= '0' && Lead <= '9')
        return true;
    return Lead == '-';
}

namespace
{

    // FUN_06ea9f40 copy of value Index into a TString<0x40> (null -> empty), as the parsers do
    // before the number test.
    void CopyValue(TString<0x40>& Out, INI_Reader* Reader, unsigned int ValueIndex)
    {
        Out.Length = 0;
        Out.Data[0] = '\0';
        Out = Reader->get_value_string(ValueIndex);
    }

    // FmtStr::destroy followed by zeroing its six dwords.
    void DestroyAndZero(FmtStr& Text)
    {
        Text.destroy();
        std::memset(&Text, 0, sizeof(Text));
    }

    // Slot 1 of types 5 and 6 (LAB_06f1b030). Retail quirk: the position is stored +0x48 =
    // value 8, +0x4c = value 7, +0x50 = value 6, the reverse of the x, y, z order slot 2
    // writes, so retail reloads such a save swapped.
    void ParseType56(FMissionObjective& Objective, INI_Reader* Reader, int& RepInstance,
                     unsigned int& SystemId, FmtStr::NavMarker& Marker)
    {
        Objective.Ids = Reader->get_value_int(1);
        SystemId = static_cast<unsigned int>(Reader->get_value_int(2));
        RepInstance = Reader->get_value_int(3);
        Marker.Field04 = Reader->get_value_int(4);
        Marker.SystemId = static_cast<unsigned int>(Reader->get_value_int(5));
        float const Value7 = Reader->get_value_float(7);
        float const Value8 = Reader->get_value_float(8);
        float const Value6 = Reader->get_value_float(6);
        std::memcpy(&Marker.Position.x, &Value8, sizeof(float));
        std::memcpy(&Marker.Position.y, &Value7, sizeof(float));
        std::memcpy(&Marker.Position.z, &Value6, sizeof(float));
    }

    // Slot 2 of types 5 and 6 (LAB_06f1b0d0).
    void SaveType56(FMissionObjective const& Objective, FILE* File, int RepInstance,
                    unsigned int SystemId, FmtStr::NavMarker const& Marker)
    {
        fprintf(File, "%d, ", Objective.Ids);
        fprintf(File, "%u, ", SystemId);
        fprintf(File, "%u, ", static_cast<unsigned int>(RepInstance));
        fprintf(File, "%d, ", Marker.Field04);
        fprintf(File, "%u, ", Marker.SystemId);
        float X;
        float Y;
        float Z;
        std::memcpy(&X, &Marker.Position.x, sizeof(float));
        std::memcpy(&Y, &Marker.Position.y, sizeof(float));
        std::memcpy(&Z, &Marker.Position.z, sizeof(float));
        fprintf(File, "%f, %f, %f ", static_cast<double>(X), static_cast<double>(Y),
                static_cast<double>(Z));
        fprintf(File, "END");
    }

    // Slot 3 of types 5 and 6 (LAB_06f1b150). The objective's cached player state is not
    // null-tested.
    void BuildType56(FMissionObjective& Objective, int const& RepInstance,
                     unsigned int const& SystemId, FmtStr::NavMarker const& Marker)
    {
        FmtStr& Text = Objective.Objective.Description;
        Text.destroy();
        DestroyAndZero(Text);
        Text.begin_mad_lib(static_cast<unsigned int>(Objective.Ids));
        Text.append_system(SystemId);
        if (FindContentPlayerState(Objective.Mission->PlayerId) != nullptr &&
            Objective.PlayerState->ShipObject != nullptr && RepInstance != -1)
            Text.append_rep_instance(RepInstance);
        Text.append_nav_marker(Marker);
        Text.end_mad_lib();
    }

    // Slots 1 of navmarker / rep_inst: value 1 is a system id number or a system nickname.
    void ParseSystemValue(unsigned int& SystemId, INI_Reader* Reader)
    {
        TString<0x40> Text;
        CopyValue(Text, Reader, 1);
        if (IsNumberText(Text.Data))
            SystemId = static_cast<unsigned int>(Reader->get_value_int(1));
        else
            pub::GetSystemID(SystemId, Text.Data);
    }

    // Values 4, 5, 6 are read in the order 5, 4, 6.
    void ParsePosition(Vector* Out, INI_Reader* Reader)
    {
        float const Value5 = Reader->get_value_float(5);
        float const Value4 = Reader->get_value_float(4);
        float const Value6 = Reader->get_value_float(6);
        std::memcpy(&Out->x, &Value4, sizeof(float));
        std::memcpy(&Out->y, &Value5, sizeof(float));
        std::memcpy(&Out->z, &Value6, sizeof(float));
    }

    void SavePosition(FILE* File, Vector const* In, char const* Format)
    {
        float X;
        float Y;
        float Z;
        std::memcpy(&X, &In->x, sizeof(float));
        std::memcpy(&Y, &In->y, sizeof(float));
        std::memcpy(&Z, &In->z, sizeof(float));
        fprintf(File, Format, static_cast<double>(X), static_cast<double>(Y),
                static_cast<double>(Z));
    }
}

// ---------------------------------------------------------------------------------------
// Type 1 "base" (vtable 06fb8d20)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 1.
FNNObjectiveBase::FNNObjectiveBase(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
}

// LAB_06f1a9c0: value 1 is a base id number or a base nickname.
void FNNObjectiveBase::Parse(INI_Reader* Reader)
{
    TString<0x40> Text;
    CopyValue(Text, Reader, 1);
    if (IsNumberText(Text.Data))
        BaseId = static_cast<unsigned int>(Reader->get_value_int(1));
    else
        pub::GetBaseID(BaseId, Text.Data);
    Ids = Reader->get_value_int(2);
}

// LAB_06f1aa80.
void FNNObjectiveBase::Save(FILE* File)
{
    fprintf(File, "%u, ", BaseId);
    fprintf(File, "%d", Ids);
}

// FUN_06f1aab0. Retail destroys the FmtStr twice.
bool FNNObjectiveBase::BuildDescription()
{
    FmtStr& Text = Objective.Description;
    Text.destroy();
    DestroyAndZero(Text);
    Text.begin_mad_lib(static_cast<unsigned int>(Ids));
    Text.append_base(BaseId);
    Text.end_mad_lib();
    return true;
}

// LAB_06ee9e10.
int FNNObjectiveBase::GetType() { return NNOBJ_BASE; }

// FUN_06f1a010: new(0x3c).
FMissionObjective* FNNObjectiveBase::Clone() { return new FNNObjectiveBase(*this); }

// ---------------------------------------------------------------------------------------
// Type 2 "navmarker" (vtable 06fb8d04)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 2.
FNNObjectiveNavMarker::FNNObjectiveNavMarker(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
}

// LAB_06f1ab00.
void FNNObjectiveNavMarker::Parse(INI_Reader* Reader)
{
    ParseSystemValue(Marker.SystemId, Reader);
    Ids = Reader->get_value_int(2);
    Marker.Field04 = Reader->get_value_int(3);
    ParsePosition(&Marker.Position, Reader);
}

// LAB_06f1abf0.
void FNNObjectiveNavMarker::Save(FILE* File)
{
    fprintf(File, "%u, ", Marker.SystemId);
    fprintf(File, "%d, ", Ids);
    fprintf(File, "%d, ", Marker.Field04);
    SavePosition(File, &Marker.Position, "%f, %f, %f");
}

// LAB_06f1ac50.
bool FNNObjectiveNavMarker::BuildDescription()
{
    FmtStr& Text = Objective.Description;
    Text.destroy();
    DestroyAndZero(Text);
    Text.begin_mad_lib(static_cast<unsigned int>(Ids));
    Text.append_nav_marker(Marker);
    Text.end_mad_lib();
    return true;
}

// LAB_06ee9660.
int FNNObjectiveNavMarker::GetType() { return NNOBJ_NAVMARKER; }

// FUN_06f1a0a0: new(0x4c).
FMissionObjective* FNNObjectiveNavMarker::Clone() { return new FNNObjectiveNavMarker(*this); }

// ---------------------------------------------------------------------------------------
// Type 3 "ids" (vtable 06fb8ce8)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 3.
FNNObjectiveIds::FNNObjectiveIds(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
}

// FUN_06f1aca0.
void FNNObjectiveIds::Parse(INI_Reader* Reader)
{
    Ids = Reader->get_value_int(1);
}

// LAB_06f1acc0.
void FNNObjectiveIds::Save(FILE* File)
{
    fprintf(File, "%d", Ids);
}

// LAB_06f1ace0.
bool FNNObjectiveIds::BuildDescription()
{
    FmtStr& Text = Objective.Description;
    Text.destroy();
    DestroyAndZero(Text);
    Text.begin_mad_lib(static_cast<unsigned int>(Ids));
    Text.append_string(static_cast<unsigned int>(Ids));
    Text.end_mad_lib();
    return true;
}

// LAB_06f5e540.
int FNNObjectiveIds::GetType() { return NNOBJ_IDS; }

// FUN_06f1a140: new(0x38).
FMissionObjective* FNNObjectiveIds::Clone() { return new FNNObjectiveIds(*this); }

// ---------------------------------------------------------------------------------------
// Type 4 "rep_inst" (vtable 06fb8cb0)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 4 (base ctor inlined).
FNNObjectiveRepInst::FNNObjectiveRepInst(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
    Label.Length = 0;
    Label.Data[0] = '\0';
}

// LAB_06f1ad30.
void FNNObjectiveRepInst::Parse(INI_Reader* Reader)
{
    ParseSystemValue(Marker.SystemId, Reader);
    Ids = Reader->get_value_int(2);
    Marker.Field04 = Reader->get_value_int(3);
    ParsePosition(&Marker.Position, Reader);
    Label = Reader->get_value_string(7);
}

// LAB_06f1ae70.
void FNNObjectiveRepInst::Save(FILE* File)
{
    fprintf(File, "%u, ", Marker.SystemId);
    fprintf(File, "%d, ", Ids);
    fprintf(File, "%d, ", Marker.Field04);
    SavePosition(File, &Marker.Position, "%f, %f, %f, ");
    fprintf(File, "%s", Label.Data);
}

// LAB_06f1aee0 (GetLabelObjectId inlined). The reputation is -1 when there is no object or
// GetRep fails.
bool FNNObjectiveRepInst::BuildDescription()
{
    unsigned int ObjId = Mission->GetLabelObjectId(&Label);
    int Rep = -1;
    if ((ObjId & GIdValueMask) != 0 && pub::SpaceObj::GetRep(ObjId, Rep) != 0)
        Rep = -1;
    FmtStr& Text = Objective.Description;
    Text.destroy();
    DestroyAndZero(Text);
    Text.begin_mad_lib(static_cast<unsigned int>(Ids));
    Text.append_rep_instance(Rep);
    Text.append_nav_marker(Marker);
    Text.end_mad_lib();
    return true;
}

// LAB_06f25080.
int FNNObjectiveRepInst::GetType() { return NNOBJ_REP_INST; }

// FUN_06f1a1d0: new(0x80).
FMissionObjective* FNNObjectiveRepInst::Clone() { return new FNNObjectiveRepInst(*this); }

// ---------------------------------------------------------------------------------------
// Types 5 and 6 (vtables 06fb8c94 / 06fb8c78)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 5.
FNNObjectiveType5::FNNObjectiveType5(FMissionObject* InMission)
    : FMissionObjective(InMission)
    , RepInstance(-1)
    , SystemId(0)
{
}

void FNNObjectiveType5::Parse(INI_Reader* Reader) { ParseType56(*this, Reader, RepInstance, SystemId, Marker); }
void FNNObjectiveType5::Save(FILE* File) { SaveType56(*this, File, RepInstance, SystemId, Marker); }
bool FNNObjectiveType5::BuildDescription() { BuildType56(*this, RepInstance, SystemId, Marker); return true; }
// LAB_06ee99a0.
int FNNObjectiveType5::GetType() { return NNOBJ_TYPE5; }
// FUN_06f1a280: new(0x54).
FMissionObjective* FNNObjectiveType5::Clone() { return new FNNObjectiveType5(*this); }

// FUN_06f19cd0 case 6.
FNNObjectiveType6::FNNObjectiveType6(FMissionObject* InMission)
    : FMissionObjective(InMission)
    , RepInstance(-1)
    , SystemId(0)
{
}

void FNNObjectiveType6::Parse(INI_Reader* Reader) { ParseType56(*this, Reader, RepInstance, SystemId, Marker); }
void FNNObjectiveType6::Save(FILE* File) { SaveType56(*this, File, RepInstance, SystemId, Marker); }
bool FNNObjectiveType6::BuildDescription() { BuildType56(*this, RepInstance, SystemId, Marker); return true; }
// LAB_06f250c0.
int FNNObjectiveType6::GetType() { return NNOBJ_TYPE6; }
// FUN_06f1a330: new(0x54).
FMissionObjective* FNNObjectiveType6::Clone() { return new FNNObjectiveType6(*this); }

// ---------------------------------------------------------------------------------------
// Type 7 (vtable 06fb8c5c)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 7 (base ctor inlined).
FNNObjectiveType7::FNNObjectiveType7(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
}

// FUN_06f1a560 (deleting form 06f1a540).
FNNObjectiveType7::~FNNObjectiveType7()
{
}

// FUN_06ebf6f0.
void FNNObjectiveType7::Parse(INI_Reader* Reader) { (void)Reader; }
void FNNObjectiveType7::Save(FILE* File) { (void)File; }

// LAB_06f1b1e0.
bool FNNObjectiveType7::BuildDescription()
{
    DestroyAndZero(Objective.Description);
    Objective.Description = Text;
    return true;
}

// LAB_06f250d0.
int FNNObjectiveType7::GetType() { return NNOBJ_TYPE7; }

// FUN_06f1a3e0: new(0x50).
FMissionObjective* FNNObjectiveType7::Clone() { return new FNNObjectiveType7(*this); }

// ---------------------------------------------------------------------------------------
// Type 8 (vtable 06fb8c40)
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0 case 8.
FNNObjectiveType8::FNNObjectiveType8(FMissionObject* InMission)
    : FMissionObjective(InMission)
{
}

// FUN_06ebf6f0.
void FNNObjectiveType8::Parse(INI_Reader* Reader) { (void)Reader; }
void FNNObjectiveType8::Save(FILE* File) { (void)File; }

// LAB_06f1b210.
bool FNNObjectiveType8::BuildDescription()
{
    FmtStr& Description = Objective.Description;
    DestroyAndZero(Description);
    Description.begin_mad_lib(static_cast<unsigned int>(Ids));
    Description.append_int(Value);
    Description.end_mad_lib();
    return true;
}

// LAB_06f1a480.
int FNNObjectiveType8::GetType() { return NNOBJ_TYPE8; }

// FUN_06f1a490: new(0x3c).
FMissionObjective* FNNObjectiveType8::Clone() { return new FNNObjectiveType8(*this); }

// ---------------------------------------------------------------------------------------
// Factory, [NNObjective] load/save
// ---------------------------------------------------------------------------------------

// FUN_06f19cd0. Any other type skips the store and returns whether *Out is already set.
bool __cdecl CreateMissionObjective(int Type, FMissionObject* Mission, FMissionObjective** Out)
{
    switch (Type)
    {
    case NNOBJ_BASE:
        *Out = new FNNObjectiveBase(Mission);
        break;
    case NNOBJ_NAVMARKER:
        *Out = new FNNObjectiveNavMarker(Mission);
        break;
    case NNOBJ_IDS:
        *Out = new FNNObjectiveIds(Mission);
        break;
    case NNOBJ_REP_INST:
        *Out = new FNNObjectiveRepInst(Mission);
        break;
    case NNOBJ_TYPE5:
        *Out = new FNNObjectiveType5(Mission);
        break;
    case NNOBJ_TYPE6:
        *Out = new FNNObjectiveType6(Mission);
        break;
    case NNOBJ_TYPE7:
        *Out = new FNNObjectiveType7(Mission);
        break;
    case NNOBJ_TYPE8:
        *Out = new FNNObjectiveType8(Mission);
        break;
    default:
        break;
    }
    return *Out != nullptr;
}

// FUN_06f1a610.
bool __cdecl DeleteMissionObjective(FMissionObjective** Objective)
{
    if (*Objective != nullptr)
    {
        delete *Objective;
        *Objective = nullptr;
    }
    return true;
}

// FUN_06f1a630. The factory result of "type" is not tested: a type outside 1..8 before any
// valid one calls Parse through null, as retail does.
void __cdecl LoadNNObjective(INI_Reader* Reader, FMissionObject* Mission, FMissionObjectiveList* List)
{
    ID_String NicknameId;
    NicknameId.clear();
    unsigned char bHiddenValue = 0;
    FMissionObjective* Objective = nullptr;
    // Retail never initialises this local; every [NNObjective] in the shipped DATA has a state
    // key, so the port's 0 is never observed.
    int State = 0;

    while (Reader->read_value())
    {
        if (Reader->is_value("nickname"))
        {
            // Retail uses MSVCRT atoi, which keeps all 32 bits of a saved hash id; UCRT atoi
            // saturates above INT_MAX and would break the later Act_SetNNObj lookup.
            NicknameId.Id = static_cast<unsigned int>(MsvcrtAtoi(Reader->get_value_string(0)));
            if (NicknameId.Id == 0)
                NicknameId.Id = CreateID(Reader->get_value_string(0));
        }
        else if (Reader->is_value("type"))
        {
            TString<0x40> Text;
            CopyValue(Text, Reader, 0);
            int Type = 0;
            if (IsNumberText(Text.Data))
            {
                Type = Reader->get_value_int(0);
                if (Type == 0)
                    continue;
            }
            else if (_stricmp(Reader->get_value_string(0), "navmarker") == 0)
                Type = NNOBJ_NAVMARKER;
            else if (_stricmp(Reader->get_value_string(0), "base") == 0)
                Type = NNOBJ_BASE;
            else if (_stricmp(Reader->get_value_string(0), "ids") == 0)
                Type = NNOBJ_IDS;
            else if (_stricmp(Reader->get_value_string(0), "rep_inst") == 0)
                Type = NNOBJ_REP_INST;
            else
                continue;
            CreateMissionObjective(Type, Mission, &Objective);
            Objective->Parse(Reader);
        }
        else if (Reader->is_value("state"))
        {
            TString<0x40> Text;
            CopyValue(Text, Reader, 0);
            if (IsNumberText(Text.Data))
            {
                State = Reader->get_value_int(0);
            }
            else
            {
                State = 10;
                if (_stricmp("ACTIVE", Reader->get_value_string(0)) == 0)
                    bHiddenValue = 0;
                else if (_stricmp("HIDDEN", Reader->get_value_string(0)) == 0)
                    bHiddenValue = 1;
            }
        }
        else if (Reader->is_value("hidden"))
        {
            bHiddenValue = Reader->get_value_bool(0) ? 1 : 0;
        }
    }

    if (Objective == nullptr)
        return;
    Objective->Nickname = NicknameId;
    Objective->Objective.Type = static_cast<unsigned int>(State);
    Objective->bHidden = bHiddenValue;
    List->Objectives.push_back(Objective);
}

// FUN_06f1a8e0.
void __cdecl SaveNNObjectives(FILE* File, FMissionObjectiveList* List)
{
    std::list<FMissionObjective*>::iterator It = List->Objectives.begin();
    for (; It != List->Objectives.end(); ++It)
    {
        FMissionObjective* Objective = *It;
        fprintf(File, "[NNObjective]\n");
        fprintf(File, "nickname = %u\n", Objective->Nickname.Id);
        fprintf(File, "type = %d, ", Objective->GetType());
        Objective->Save(File);
        fprintf(File, "\n");
        fprintf(File, "state = %d\n", static_cast<int>(Objective->Objective.Type));
        fprintf(File, "hidden = %d\n", Objective->bHidden != 0 ? 1 : 0);
        fprintf(File, "\n");
    }
}

// ---------------------------------------------------------------------------------------
// FMissionObjectiveList (vtables 06fb479c / 06fb478c)
// ---------------------------------------------------------------------------------------

// FUN_06f1ca70.
FMissionObjectiveList::FMissionObjectiveList()
{
}

// Inlined in FUN_06f1cee0.
FMissionObjectiveList::FMissionObjectiveList(FMissionObjectiveList const& Other)
{
    *this = Other;
}

// 06eb7900.
FMissionObjectiveList::~FMissionObjectiveList()
{
    Clear();
}

// FUN_06f1cb40 (the erase is vslot 3 = 06eb7850).
void FMissionObjectiveList::Clear()
{
    std::list<FMissionObjective*>::iterator It = Objectives.begin();
    while (It != Objectives.end())
    {
        if (*It != nullptr)
            delete *It;
        It = Objectives.erase(It);
    }
}

// FUN_06f1caa0 (Clear inlined).
FMissionObjectiveList& FMissionObjectiveList::operator=(FMissionObjectiveList const& Other)
{
    Clear();
    std::list<FMissionObjective*>::const_iterator It = Other.Objectives.begin();
    for (; It != Other.Objectives.end(); ++It)
        Objectives.push_back((*It)->Clone());
    return *this;
}

// FUN_06f1cb80.
void FMissionObjectiveList::EraseRange(std::list<FMissionObjective*>::iterator First,
                                       std::list<FMissionObjective*>::iterator Last)
{
    while (First != Last)
    {
        if (*First != nullptr)
            delete *First;
        First = Objectives.erase(First);
    }
}

// FUN_06f1cbc0.
void FMissionObjectiveList::InsertClones(std::list<FMissionObjective*>::iterator Where,
                                         FMissionObjectiveList const* Source,
                                         FMissionObject* InMission)
{
    std::list<FMissionObjective*>::const_iterator It = Source->Objectives.begin();
    for (; It != Source->Objectives.end(); ++It)
    {
        FMissionObjective* Copy = (*It)->Clone();
        Copy->Mission = InMission;
        Objectives.insert(Where, Copy);
    }
}

// FUN_06f1cc40.
FMissionObjective* FMissionObjectiveList::Add(int Type, FMissionObject* InMission)
{
    FMissionObjective* Created = nullptr;
    CreateMissionObjective(Type, InMission, &Created);
    if (Created != nullptr)
        Objectives.push_back(Created);
    return Created;
}

// FUN_06f1ccb0.
void FMissionObjectiveList::PopFront()
{
    if (Objectives.empty())
        return;
    if (Objectives.front() != nullptr)
    {
        delete Objectives.front();
        Objectives.front() = nullptr;
    }
    Objectives.pop_front();
}

// FUN_06f1cd00.
int FMissionObjectiveList::GetFrontType()
{
    if (Objectives.empty())
        return 0;
    return Objectives.front()->GetType();
}

// FUN_06f1cd20.
FMissionObjective* FMissionObjectiveList::GetFront()
{
    if (Objectives.empty())
        return nullptr;
    return Objectives.front();
}
