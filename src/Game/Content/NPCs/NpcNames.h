// NPC names: the name request, the name builder over the faction name tables
// (FactionProps.h), and the reputation handle an NPC ship gets from its name.
//
// The rest of the NPC name code (npcships.ini, [NPC] blocks, name value readers) is
// NpcArchetypes.h.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentPlayerState.h"
#include "Common/Reputation.h"

struct MsnNpc;                   // NpcArchetypes.h

// The name request read by BuildNpcName.
struct NpcNameRequest
{
    NpcNameRequest();
    // Only one caller; the argument order is the original's. RankLevel and ShipArchID are
    // left unwritten, as in the original.
    NpcNameRequest(int inNameIndex, int inFormationSize, int inEscortNumber, int inDesig,
                    int inDesigNumber);

    // Unused members of the original are left out; the note below marks them.
    // Index into the faction's name ids; non-zero builds the ship-type name
    // (FactionNames::GetNameID), zero the pilot name.
    int NameIndex;
    int Desig;                  // formation designation; 0 picks one (PickFormationDesig)
    int DesigNumber;            // its number (used with a non-zero Desig)
    // The number of ships in the formation (the encounter's NameFormationBlocks passes the
    // block list's size). 1 (a lone ship) selects the lone-ship patterns in BuildNpcName.
    int FormationSize;
    // The ship's index in its formation, 0 = the leader. Non-zero selects NPC_NAME_ESCORT_FIRST /
    // NPC_NAME_ESCORT, the latter appending it as the escort number ("%s0 %d0 %s1 %s2" with
    // %s0 = NPC_NAME_ESCORT_WORD "Escort").
    int EscortNumber;
    // The original has a byte here that the default constructor zeroes; nothing reads it.
    int RankLevel;              // FactionNames::GetRankDesig; non-zero -> NPC_NAME_RANKED_PILOT
    unsigned int ShipArchID;    // pub::GetType / pub::GetShipArchSTRID
};

// The name built by BuildNpcName and turned into a reputation by CreateNpcNameReputation.
struct NpcNameParams
{
    FmtStr First;                       // the Reputation::Alloc name
    FmtStr Second;                      // the Reputation::Alloc nickname
    // 1 male / 2 female; passed to PickPilotName and PickSpaceCostume.
    int Gender = 0;
    unsigned int Affiliation = NO_AFFILIATION;   // written by BuildNpcName
};

// The reputation handle of a named NPC.
class CNpcNameReputation : public CContentPlayerStateBase
{
public:
    // Built inline by CreateNpcNameReputation and CreateMsnNpcReputation, inside the
    // new-expression.
    explicit CNpcNameReputation(NpcNameParams const* params);
    // The name's pool entries are queued for release (not immediate).
    ~CNpcNameReputation() override;

    // The three readers of a GCS conversation; each reads the reputation's name back.
    // GetFirstNameValue: 1 and false for a pattern without one.
    bool GetFormationDesig(int* out) const;
    // GetFirstNameLastValue: -1 and false for a pattern without one.
    bool GetFormationDesigNumber(int* out) const;
    // The name is fetched but not read; *out = rand() * 5 / 32768 + 1 (RollNpcNameValue);
    // false.
    bool RollNameValue(int* out) const;
};

// The number of live CNpcNameReputation objects (written only).
extern int g_NpcNameReputationCount;

// The faction record is not null-tested.
bool __cdecl PickNpcNameGender(unsigned int affiliation, NpcNameParams* params);

// GetFactionNames is not null-tested; the picked names are reserved. Always
// true.
bool __cdecl BuildNpcName(unsigned int affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader);

// True when the handle was created.
bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out);

// The same from a mission [NPC] block: an empty name and the nickname mad lib
// npc->IndividualName.
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out);
