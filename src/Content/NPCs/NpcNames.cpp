// Implementation of the NPC name builder declared in NpcNames.h.
//
// The mad-lib ids 0x3f17..0x3f24 are the name patterns the client formats; the name value
// readers in NpcArchetypes.h read the appended values back out of the two FmtStr.
//
// Retail: Content.dll, TU42 name part (06f31650-06f32000).

#include "NPCs/NpcNames.h"

#include "NPCs/FactionProps.h"
#include "Core/ContentInternal.h"     // ObjectType
#include "NPCs/NpcArchetypes.h"            // MsnNpc, the name value readers
#include "Server/Pub.h"       // pub::Reputation, pub::GetType, pub::GetShipArchSTRID

#include <cstdint>

int g_NpcNameReputationCount = 0;

// FUN_06f31650.
NpcNameRequest::NpcNameRequest()
    : nameIndex(0)
    , desig(0)
    , desigNumber(0)
    , formationSize(1)
    , escortNumber(0)
    , Field_0x14(0)
    , rankLevel(0)
    , shipArchID(0)
{
}

// FUN_06f31670. +0x14..+0x1c are left unwritten, as in retail (the only caller writes +0x18
// and +0x1c before every BuildNpcName; +0x14 has no reader).
NpcNameRequest::NpcNameRequest(int inNameIndex, int inFormationSize, int inEscortNumber,
                                 int inDesig, int inDesigNumber)
    : nameIndex(inNameIndex)
    , desig(inDesig)
    , desigNumber(inDesigNumber)
    , formationSize(inFormationSize)
    , escortNumber(inEscortNumber)
{
}

// Inlined in FUN_06f31910 and FUN_06f31d40 (base ctor FUN_06eb6be0, Params not read by it).
CNpcNameReputation::CNpcNameReputation(NpcNameParams const* params)
{
    pub::Reputation::Alloc(m_Reputation, params->first, params->second);
    pub::Reputation::SetAffiliation(m_Reputation, params->affiliation);
    ++g_NpcNameReputationCount;
}

// FUN_06f316c0.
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
        // FUN_06f322a0.
        GetSecondNameValues(&first, &second, &pilotFirst, &pilotLast);
        // The FUN_06f32320 body inlined.
        if (second.m_MadLibID == 0x3f1a || second.m_MadLibID == 0x3f1c)
            largeShipName = (int)second.m_Head->m_Next->m_Next->value;
        // The FUN_06f32350 body inlined.
        GetFirstNameValue(&first, &second, &desig);
        // FUN_06f323c0; FUN_06f32420 rolls a value the destructor never reads (the rand()
        // call stays).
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

// FUN_06f31ec0 (the FUN_06f32350 body inlined).
bool CNpcNameReputation::GetFormationDesig(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameValue(&first, &second, out);
}

// FUN_06f32020 (the FUN_06f323c0 body inlined).
bool CNpcNameReputation::GetFormationDesigNumber(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameLastValue(&first, &second, out);
}

// FUN_06f32190.
bool CNpcNameReputation::RollNameValue(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return RollNpcNameValue(&first, &second, out);
}

// FUN_06f319b0.
bool __cdecl PickNpcNameGender(unsigned int affiliation, NpcNameParams* params)
{
    return GetFactionProps(&affiliation)->PickGender(&params->gender);
}

// FUN_06f319d0.
bool __cdecl BuildNpcName(unsigned int affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader)
{
    out->affiliation = affiliation;
    FactionNames* names = GetFactionNames(&affiliation);

    if (request->nameIndex != 0)
    {
        // 0x30000 = FIGHTER 0x10000 | FREIGHTER 0x20000.
        unsigned int shipType;
        pub::GetType(request->shipArchID, shipType);
        bool const fighterOrFreighter = (shipType & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

        // The first name's pattern.
        unsigned int firstID;
        if (request->formationSize == 1)
            firstID = fighterOrFreighter ? 0x3f17 : 0x3f19;
        else if (fighterOrFreighter)
            firstID = request->escortNumber == 0 ? 0x3f20 : 0x3f1d;
        else
            firstID = 0x3f1b;
        out->first.BeginMadLib(firstID);
        out->first.AppendString(names->GetShortGroupName());
        out->first.AppendString(names->GetNameID(request->nameIndex));
        // The request's own designation (counted as used) or a new reserved one.
        int desig = request->desig;
        int desigNumber = request->desigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->first.AppendString((unsigned int)desig);
        out->first.AppendInt((unsigned int)desigNumber);
        out->first.EndMadLib();

        if (fighterOrFreighter)
        {
            // The second name's pattern.
            unsigned int secondID;
            if (request->formationSize == 1)
                secondID = 0x3f18;
            else if (request->escortNumber == 0)
                secondID = 0x3f21;
            else
                secondID = 0x3f1e;
            out->second.BeginMadLib(secondID);
            int pilotFirst = 0;
            int pilotLast = 0;
            if (out->second.m_MadLibID != 0x3f1e)
            {
                out->second.AppendString(names->GetRankDesig(&request->rankLevel));
                names->PickPilotName(&pilotFirst, &pilotLast, out->gender, true);
                out->second.AppendString((unsigned int)pilotFirst);
                out->second.AppendString((unsigned int)pilotLast);
                out->second.EndMadLib();
                return true;
            }
            // "Escort" (0x3f1f), the escort number, rank designation, a reserved last name
            // only.
            out->second.AppendString(0x3f1f);
            out->second.AppendInt((unsigned int)request->escortNumber);
            out->second.AppendString(names->GetRankDesig(&request->rankLevel));
            names->PickPilotName(nullptr, &pilotLast, out->gender, true);
            out->second.AppendString((unsigned int)pilotLast);
            out->second.EndMadLib();
            return true;
        }

        // Any other ship type: the ship arch's name, the faction's large ship designation, a
        // reserved large ship name.
        out->second.BeginMadLib(request->formationSize == 1 ? 0x3f1a : 0x3f1c);
        unsigned int shipName;
        pub::GetShipArchSTRID(request->shipArchID, shipName);
        out->second.AppendString(shipName);
        out->second.AppendString((unsigned int)names->GetLargeShipDesig());
        int largeShipName;
        names->PickLargeShipName(&largeShipName, true);
        out->second.AppendString((unsigned int)largeShipName);
        out->second.EndMadLib();
        return true;
    }

    // A formation leader also gets 0x3f24 with the short group name and a designation.
    if (namedLeader)
    {
        out->first.BeginMadLib(0x3f24);
        out->first.AppendString(names->GetShortGroupName());
        int desig = request->desig;
        int desigNumber = request->desigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->first.AppendString((unsigned int)desig);
        out->first.AppendInt((unsigned int)desigNumber);
        out->first.EndMadLib();
    }

    if (request->rankLevel != 0)
    {
        out->second.BeginMadLib(0x3f22);
        out->second.AppendString(names->GetRankDesig(&request->rankLevel));
    }
    else
    {
        out->second.BeginMadLib(0x3f23);
    }
    int pilotFirst = 0;
    int pilotLast = 0;
    names->PickPilotName(&pilotFirst, &pilotLast, out->gender, true);
    out->second.AppendString((unsigned int)pilotFirst);
    out->second.AppendString((unsigned int)pilotLast);
    out->second.EndMadLib();
    return true;
}

// FUN_06f31910.
bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out)
{
    CNpcNameReputation* object = new CNpcNameReputation(params);
    *out = object;
    return object != nullptr;
}

// FUN_06f31d40 (the name block's dtor is FUN_06ef4e60).
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out)
{
    NpcNameParams name;
    name.second.BeginMadLib((unsigned int)npc->individualName);
    name.second.EndMadLib();
    name.affiliation = npc->affiliation;

    CNpcNameReputation* object = new CNpcNameReputation(&name);
    *out = object;
    return object != nullptr;
}
