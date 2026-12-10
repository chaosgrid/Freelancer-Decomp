// Implementation of the NPC name builder declared in NpcNames.h.
//
// The mad-lib ids (NpcNamePattern) are the name patterns the client formats; the name value
// readers in NpcArchetypes.h read the appended values back out of the two FmtStr.
//
// Retail: Content.dll.

#include "NpcNames.h"

#include "FactionProps.h"
#include "Core/ContentInternal.h"     // ObjectType
#include "NpcArchetypes.h"
#include "Server/Pub.h"

#include <cstdint>

int g_NpcNameReputationCount = 0;

// Retail: 0x06f31650
NpcNameRequest::NpcNameRequest()
    : NameIndex(0)
    , Desig(0)
    , DesigNumber(0)
    , FormationSize(1)
    , EscortNumber(0)
    , RankLevel(0)
    , ShipArchID(0)
{
}

// RankLevel and ShipArchID are left unwritten, as in the original (the only caller writes
// them before every BuildNpcName).
// Retail: 0x06f31670
NpcNameRequest::NpcNameRequest(int inNameIndex, int inFormationSize, int inEscortNumber,
                                 int inDesig, int inDesigNumber)
    : NameIndex(inNameIndex)
    , Desig(inDesig)
    , DesigNumber(inDesigNumber)
    , FormationSize(inFormationSize)
    , EscortNumber(inEscortNumber)
{
}

// Built inline by CreateNpcNameReputation and CreateMsnNpcReputation.
CNpcNameReputation::CNpcNameReputation(NpcNameParams const* params)
{
    pub::Reputation::Alloc(m_Reputation, params->First, params->Second);
    pub::Reputation::SetAffiliation(m_Reputation, params->Affiliation);
    ++g_NpcNameReputationCount;
}

// Retail: 0x06f316c0
CNpcNameReputation::~CNpcNameReputation()
{
    int pilotFirst;
    int pilotLast;
    int largeShipName = 1;
    int desig = 1;
    int desigNumber;
    {
        FmtStr first;
        FmtStr second;
        pub::Reputation::GetName(m_Reputation, first, second);
        GetSecondNameValues(&first, &second, &pilotFirst, &pilotLast);
        // The GetSecondNameThirdValue body.
        if (second.GetMadLibID() == NPC_NAME_LONE_LARGE_SHIP || second.GetMadLibID() == NPC_NAME_LARGE_SHIP)
            largeShipName = (int)second.GetHead()->Next->Next->Value;
        GetFirstNameValue(&first, &second, &desig);
        // RollNpcNameValue rolls a value the destructor never reads (the rand() call stays).
        GetFirstNameLastValue(&first, &second, &desigNumber);
        int unused;
        RollNpcNameValue(&first, &second, &unused);
    }

    // The name tables are not null-tested.
    unsigned int affiliation = GetAffiliation();
    FactionNames* names = GetFactionNames(&affiliation);
    if (pilotFirst != 1 || pilotLast != 1)
        names->ReleasePilotName(pilotFirst, pilotLast, false);
    if (largeShipName != 1)
        names->ReleaseLargeShipName(largeShipName, false);
    if (desig != 1)
        names->ReleaseFormationDesig(desig, desigNumber, false);

    if (m_Reputation != -1)
        pub::Reputation::Free(m_Reputation);
    --g_NpcNameReputationCount;
}

// Retail: 0x06f31ec0
bool CNpcNameReputation::GetFormationDesig(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameValue(&first, &second, out);
}

// Retail: 0x06f32020
bool CNpcNameReputation::GetFormationDesigNumber(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameLastValue(&first, &second, out);
}

// Retail: 0x06f32190
bool CNpcNameReputation::RollNameValue(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return RollNpcNameValue(&first, &second, out);
}

// Retail: 0x06f319b0
bool __cdecl PickNpcNameGender(unsigned int affiliation, NpcNameParams* params)
{
    return GetFactionProps(&affiliation)->PickGender(&params->Gender);
}

// Retail: 0x06f319d0
bool __cdecl BuildNpcName(unsigned int affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader)
{
    out->Affiliation = affiliation;
    FactionNames* names = GetFactionNames(&affiliation);

    if (request->NameIndex != 0)
    {
        unsigned int shipType;
        pub::GetType(request->ShipArchID, shipType);
        bool const fighterOrFreighter = (shipType & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

        // The first name's pattern.
        unsigned int firstID;
        if (request->FormationSize == 1)
            firstID = fighterOrFreighter ? NPC_NAME_LONE_FIGHTER_FIRST : NPC_NAME_LONE_LARGE_SHIP_FIRST;
        else if (fighterOrFreighter)
            firstID = request->EscortNumber == 0 ? NPC_NAME_LEADER_FIRST : NPC_NAME_ESCORT_FIRST;
        else
            firstID = NPC_NAME_LARGE_SHIP_FIRST;
        out->First.BeginMadLib(firstID);
        out->First.AppendString(names->GetShortGroupName());
        out->First.AppendString(names->GetNameID(request->NameIndex));
        // The request's own designation (counted as used) or a new reserved one.
        int desig = request->Desig;
        int desigNumber = request->DesigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->First.AppendString((unsigned int)desig);
        out->First.AppendInt((unsigned int)desigNumber);
        out->First.EndMadLib();

        if (fighterOrFreighter)
        {
            // The second name's pattern.
            unsigned int secondID;
            if (request->FormationSize == 1)
                secondID = NPC_NAME_LONE_FIGHTER;
            else if (request->EscortNumber == 0)
                secondID = NPC_NAME_LEADER;
            else
                secondID = NPC_NAME_ESCORT;
            out->Second.BeginMadLib(secondID);
            int pilotFirst = 0;
            int pilotLast = 0;
            if (out->Second.GetMadLibID() != NPC_NAME_ESCORT)
            {
                out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
                names->PickPilotName(&pilotFirst, &pilotLast, out->Gender, true);
                out->Second.AppendString((unsigned int)pilotFirst);
                out->Second.AppendString((unsigned int)pilotLast);
                out->Second.EndMadLib();
                return true;
            }
            // "Escort", the escort number, rank designation, a reserved last name only.
            out->Second.AppendString(NPC_NAME_ESCORT_WORD);
            out->Second.AppendInt((unsigned int)request->EscortNumber);
            out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
            names->PickPilotName(nullptr, &pilotLast, out->Gender, true);
            out->Second.AppendString((unsigned int)pilotLast);
            out->Second.EndMadLib();
            return true;
        }

        // Any other ship type: the ship arch's name, the faction's large ship designation, a
        // reserved large ship name.
        out->Second.BeginMadLib(request->FormationSize == 1 ? NPC_NAME_LONE_LARGE_SHIP : NPC_NAME_LARGE_SHIP);
        unsigned int shipName;
        pub::GetShipArchSTRID(request->ShipArchID, shipName);
        out->Second.AppendString(shipName);
        out->Second.AppendString((unsigned int)names->GetLargeShipDesig());
        int largeShipName;
        names->PickLargeShipName(&largeShipName, true);
        out->Second.AppendString((unsigned int)largeShipName);
        out->Second.EndMadLib();
        return true;
    }

    // A formation leader also gets NPC_NAME_NAMED_LEADER_FIRST with the short group name and a
    // designation.
    if (namedLeader)
    {
        out->First.BeginMadLib(NPC_NAME_NAMED_LEADER_FIRST);
        out->First.AppendString(names->GetShortGroupName());
        int desig = request->Desig;
        int desigNumber = request->DesigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->First.AppendString((unsigned int)desig);
        out->First.AppendInt((unsigned int)desigNumber);
        out->First.EndMadLib();
    }

    if (request->RankLevel != 0)
    {
        out->Second.BeginMadLib(NPC_NAME_RANKED_PILOT);
        out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
    }
    else
    {
        out->Second.BeginMadLib(NPC_NAME_PILOT);
    }
    int pilotFirst = 0;
    int pilotLast = 0;
    names->PickPilotName(&pilotFirst, &pilotLast, out->Gender, true);
    out->Second.AppendString((unsigned int)pilotFirst);
    out->Second.AppendString((unsigned int)pilotLast);
    out->Second.EndMadLib();
    return true;
}

// Retail: 0x06f31910
bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out)
{
    CNpcNameReputation* object = new CNpcNameReputation(params);
    *out = object;
    return object != nullptr;
}

// Retail: 0x06f31d40
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out)
{
    NpcNameParams name;
    name.Second.BeginMadLib((unsigned int)npc->IndividualName);
    name.Second.EndMadLib();
    name.Affiliation = npc->Affiliation;

    CNpcNameReputation* object = new CNpcNameReputation(&name);
    *out = object;
    return object != nullptr;
}
