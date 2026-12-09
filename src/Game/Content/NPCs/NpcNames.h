// NPC names: the name request, the name builder over the faction name tables
// (FactionProps.h), and the reputation handle an NPC ship gets from its name.
//
// The rest of the NPC name translation unit (npcships.ini, [NPC] blocks, name value readers)
// is NpcArchetypes.h. Reputation handle vtable 06fb940c.
//
// Retail: Content.dll, TU42 name part (06f31650-06f32000).

#pragma once

#include "Core/ContentPlayerState.h"   // CContentPlayerStateBase
#include "Common/Reputation.h"     // NO_AFFILIATION

struct MsnNpc;                   // NpcArchetypes.h

// The name request read by BuildNpcName (0x20 bytes).
struct NpcNameRequest
{
    // FUN_06f31650.
    NpcNameRequest();
    // FUN_06f31670 (only caller TU29; the argument order of the retail call). +0x18 and +0x1c
    // are left unwritten, as in retail.
    NpcNameRequest(int inNameIndex, int inFormationSize, int inEscortNumber, int inDesig,
                    int inDesigNumber);

    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // +0x00: index into FactionNames::NameIds; non-zero builds the ship-type name
    // (FactionNames::GetNameID), zero the pilot name.
    int NameIndex;
    int Desig;                  // +0x04 formation designation; 0 picks one (PickFormationDesig)
    int DesigNumber;            // +0x08 its number (used with a non-zero Desig)
    // +0x0c: the number of ships in the formation (TU29 NameFormationBlocks passes the block
    // list's size). 1 (a lone ship) selects the lone-ship patterns in BuildNpcName.
    int FormationSize;
    // +0x10: the ship's index in its formation, 0 = the leader. Non-zero selects 0x3f1d /
    // 0x3f1e, the latter appending it as the escort number (resources.dll 0x3f1e =
    // "%s0 %d0 %s1 %s2" with %s0 = 0x3f1f "Escort").
    int EscortNumber;
    // The original has a byte here (+0x14) that the default constructor zeroes; nothing reads it.
    int RankLevel;              // +0x18 FactionNames::GetRankDesig; non-zero -> 0x3f22
    unsigned int ShipArchID;    // +0x1c pub::GetType / pub::GetShipArchSTRID
};

// The name built by BuildNpcName and turned into a reputation by CreateNpcNameReputation
// (0x38 bytes on the callers' stacks).
struct NpcNameParams
{
    FmtStr First;                       // +0x00 the Reputation::Alloc name
    FmtStr Second;                      // +0x18 the Reputation::Alloc nickname
    // +0x30: 1 male / 2 female; passed to PickPilotName and PickSpaceCostume.
    int Gender = 0;
    unsigned int Affiliation = NO_AFFILIATION;   // +0x34 written by BuildNpcName
};

// The reputation handle of a named NPC (0xc bytes, vtable 06fb940c).
class CNpcNameReputation : public CContentPlayerStateBase
{
public:
    // Inlined in FUN_06f31910 and FUN_06f31d40, inside the new-expression's EH states.
    explicit CNpcNameReputation(NpcNameParams const* params);
    // FUN_06f316c0 (called by the sdd 06f316a0): the name's pool entries are queued for
    // release (not immediate).
    ~CNpcNameReputation() override;

    // The three readers of GCS FUN_06eeb210; each reads the reputation's name back.
    // FUN_06f31ec0 (the FUN_06f32350 body: 1 and false for a pattern without one).
    bool GetFormationDesig(int* out) const;
    // FUN_06f32020 (the FUN_06f323c0 body: -1 and false for a pattern without one).
    bool GetFormationDesigNumber(int* out) const;
    // FUN_06f32190: the name is fetched but not read; *Out = rand() * 5 / 32768 + 1
    // (FUN_06f32420); false.
    bool RollNameValue(int* out) const;
};

// DAT_06fd0884: the number of live CNpcNameReputation objects (written only).
extern int g_NpcNameReputationCount;

// FUN_06f319b0: the faction record is not null-tested.
bool __cdecl PickNpcNameGender(unsigned int affiliation, NpcNameParams* params);

// FUN_06f319d0: GetFactionNames is not null-tested; the picked names are reserved. Always
// true.
bool __cdecl BuildNpcName(unsigned int affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader);

// FUN_06f31910: true when the handle was created.
bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out);

// FUN_06f31d40: the same from a mission [NPC] block: an empty name and the nickname mad lib
// Npc->IndividualName.
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out);
