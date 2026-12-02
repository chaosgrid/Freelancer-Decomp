// GCS, the radio chatter of NPCs in space: the handler set, the conversation manager and the
// tables that decide whether a comm may be spoken.
//
// Three parts: the handler set that SpaceSupport forwards its messages to, with the handler
// registry GetGcsHandler; the conversation manager, which turns GCS events into conversations
// and sends delayed controller messages; and the admission tables, which decide whether a comm
// of a category may be spoken and remember where one was. The code is in Gcs.cpp.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30).

#pragma once

// Conversations 1 (06ee2000), 2 (06ee6e60), 3 (06ee8880), 5 (06ee4cd0), 6..0x10 (06ee2c20),
// 0x11..0x18 (06ee55f0) and 0x19 (06ee7b00); see QueueConversation.

#include "common_ini.h"    // Vector
#include "server_controller.h" // pub::Controller::Message
#include "common_tstring.h" // TString

#include <list>
#include <map>
#include <vector>

struct CSystemInfo;
struct CContentPlayerState;
class CContentSpaceObj;
class CContentShipBase;
class CRmConversationBase;  // RandomMissionOffer.h (TU61)

// ---------------------------------------------------------------------------------------
// Voice line names.
// ---------------------------------------------------------------------------------------

// FUN_06eec2b0 (cdecl, varargs): vsprintf into a 0x40-byte local (unbounded, as retail),
// then the TString copy clamped to 0x3f.
void FormatTString64(FixedString<0x40>* out, char const* format, ...);

// FUN_06eeb010 (cdecl): pick a voice line "<Name>_NN<Suffix>" of VoiceId. The index is
// floor(n - cos(rand() * 2^-15 * pi/2) * (n - 1) + 0.5) for the voice's permutation count n
// of GetNicknameId(Name). 0 on success; -2 (no voice) / -3 (n <= 0) empty *Out.
int __cdecl PickVoiceLine(char const* name, char const* suffix, unsigned int voiceID,
                          FixedString<0x40>* out);

// FUN_06eeaf10 (cdecl, the result through a hidden pointer): the PickVoiceLine name
// "<Name>_NN<Suffix>" of VoiceId, empty when the voice or the name's permutations are
// missing (71 callers).
FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        unsigned int voiceID);

// FUN_06eec250 (thiscall on the TString, RET 4): Tail appended, clamped so the string keeps
// at most 0x3f chars; a null Tail appends nothing.
void AppendTString64(FixedString<0x40>* str, char const* tail);
// FUN_06eec1f0 (thiscall ctor, RET 4): the TString copy of Str (null -> empty, clamp 0x3f).
FixedString<0x40> MakeTString64(char const* str);

// FUN_06eeb110 (cdecl): *Out = the msg_id_prefix of the base (FindContentBaseInfo, then
// CommReferrable slot 1), 0; -4 without the base (Out untouched).
int __cdecl GetBaseMsgIDPrefix(unsigned int baseID, FixedString<0x40>* out);
// FUN_06eeb190 (cdecl): the same for the faction (GetFactionProps).
int __cdecl GetFactionMsgIDPrefix(unsigned int factionID, FixedString<0x40>* out);

// MakeObjectReferenceName's Kind.
enum GcsObjectReference
{
    GCS_OBJECT_REFERENCE_BUSINESS = 0,         // the ship's line of business (trader / patrol)
    GCS_OBJECT_REFERENCE_FORMATION_DESIG = 1,   // its formation designation
    GCS_OBJECT_REFERENCE_NUMBER = 2,           // its number
    GCS_OBJECT_REFERENCE_ROLLED_NUMBER = 3      // its number with a dash
};

// FUN_06eeb210 (cdecl, the result through a hidden pointer): the voice line naming Object
// (a ship of the system): Kind 0 the ship's line of business for a dock hail ("gcs_dhail_mbid_
// trader(s)" / "patrol(lers)" + "_leg" / "_ill"), 1 its formation designation, 2 its number
// (Suffix appended when given), 3 its number with a dash. Empty for anything else.
FixedString<0x40> __cdecl MakeObjectReferenceName(int kind, CContentSpaceObj* object,
                                              char const* suffix);
// FUN_06eeb730 (cdecl, the result through a hidden pointer): the msg_id_prefix of the place
// SpaceObjId stands for -- its docking target's base, or for a jump gate / hole (type &
// 0xc40) the target system -- followed by "-"; empty when it is neither.
FixedString<0x40> __cdecl MakeObjectLocationName(unsigned int spaceObjID);
// FUN_06eeb870 (cdecl): the ship's formation group (+0x154) has more than one member.
bool __cdecl HasFormationWingmen(CContentSpaceObj* ship);
// FUN_06eeb590 (cdecl): one "gcs_misc_number_<digit>" name per decimal digit of Number,
// most significant first (each digit is inserted at the front); the last digit gets Suffix
// appended (when non-null). 0 appends "gcs_misc_number_0<Suffix>"; a negative Number adds
// nothing. Out gets room for three first.
void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out);
// FUN_06eec030 (cdecl, the result through a hidden pointer): the voice line (with "-") of a
// flee reason: 0 "gcs_combat_fleereason_tough", 2 "..._damaged", 3 "..._noweapons", any other
// "..._other".
FixedString<0x40> __cdecl MakeFleeReasonName(int reason, unsigned int voiceID);
// FUN_06eeb900 (cdecl): Object's space object id is a multiple of 5 (unsigned). The combat
// conversation (06ee2c20) lets formation leaders with such ids give orders.
bool __cdecl IsSpaceObjIDMultipleOf5(CContentSpaceObj* object);
// FUN_06eec0c0 (cdecl, the result through a hidden pointer): "gcs_dockrequest_todock%s"
// (dock type 1), "..._tomoor%s" (3, 4, 5), "..._toland%s" (6) formatted with Suffix; empty
// for any other type.
FixedString<0x40> __cdecl MakeDockApproachName(unsigned int dockType, char const* suffix);

// ---------------------------------------------------------------------------------------
// Conversation lines and conversations.
// ---------------------------------------------------------------------------------------

// The voice roles a line needs (CGcsLine::HasVoiceRoles), the supports_roles bits of
// voice_properties.ini (VoiceProperties::Flags, LoadVoiceProperties FUN_06fa6760).
enum VoiceRole : unsigned int
{
    VOICE_ROLE_COMBAT_LEV_2 = 0x4,          // "combat_lev_2"
    VOICE_ROLE_SCAN = 0x8,                  // "scan"
    VOICE_ROLE_HAIL_HAILEE = 0x10,          // "hail_hailee"
    VOICE_ROLE_HAIL_DOCK = 0x20,            // "hail_dock"
    VOICE_ROLE_DOCKREQUEST_DOCK = 0x40,     // "dockrequest_dock"
    VOICE_ROLE_DOCKREQUEST_DOCKER = 0x80,   // "dockrequest_docker"
    VOICE_ROLE_BEHAVIOR = 0x100,            // "behavior"
    VOICE_ROLE_MISC_CHATTER = 0x200,        // "misc_chatter"
    VOICE_ROLE_FIDGET = 0x400,              // "fidget"
    VOICE_ROLE_COMBAT_DOCK = 0x800,         // "combat_dock"
    VOICE_ROLE_RANDOM_MISSION_SHIP = 0x1000, // "random_mission_ship"
    VOICE_ROLE_MISSION_COMMISSION = 0x2000, // "mission_commission"
    VOICE_ROLE_COMBAT_LEV_1 = 0x4000,       // "combat_lev_1"
    VOICE_ROLE_COMBAT_LEV_3 = 0xc004,       // "combat_lev_3" (also sets lev_1 and lev_2)
};

// CGcsLine::m_PermutationIDs values: resources.dll 19000 reads "Comm STRIDS begin here.  These
// allow localization to change the ordering of buckets at a later date"; 19001 is "0", 19002
// "0, 1", ... 19011 "0, 1, ..., 10" -- the in-order list of a line of 1..11 texts.
enum GcsPermutationIDs : unsigned int
{
    IDS_COMM_ORDER_1 = 0x4a39,
    IDS_COMM_ORDER_2 = 0x4a3a,
    IDS_COMM_ORDER_3 = 0x4a3b,
    IDS_COMM_ORDER_4 = 0x4a3c,
    IDS_COMM_ORDER_5 = 0x4a3d,
    IDS_COMM_ORDER_6 = 0x4a3e,
    IDS_COMM_ORDER_7 = 0x4a3f,
    IDS_COMM_ORDER_8 = 0x4a40,
    IDS_COMM_ORDER_9 = 0x4a41,
    IDS_COMM_ORDER_10 = 0x4a42,
    IDS_COMM_ORDER_11 = 0x4a43,
};

// One line of a conversation (0x30 bytes, base vtable 06fb6254: FUN_06ed72c0 deleting dtor,
// FUN_06ed6780, LAB_06ed6a40, LAB_06ed67c0, LAB_06ed69c0). Every line class of TU25 derives
// from it with its own ctor and a vtable holding the same five slots; the base is never
// created on its own (its vptr is only stored by the dtor FUN_06ed61d0).
class CGcsLine
{
public:
    // FUN_06ed72c0 (scalar deleting) -> FUN_06ed61d0: the text ids are freed.
    virtual ~CGcsLine();
    // Slot 1, FUN_06ed6780: +0x28 set, a system, the speaker found in it (FindShipOrSolar)
    // and at least one text. CGcsConversation::OnMessage and the conversation ctors read it.
    virtual bool CanPlay();
    // Slot 2, LAB_06ed6a40: sends the comm (SendSpaceComm); outside single player the
    // conversation manager also gets the delayed "line done" message 0xb.
    virtual void Play();
    // Slot 3, LAB_06ed67c0 (RET 4): whether Parms (message 0xb {listener, system, speaker,
    // last text}) is this line's.
    virtual bool IsDone(unsigned int const* words);
    // Slot 4, LAB_06ed69c0: the summed voice durations of the texts, 5.0 when one is unknown.
    // QueueConversation returns it for event type 7.
    virtual float GetDuration();

    // FUN_06ed6800 (fastcall, the name by value on the stack): push_back
    // GetNicknameId(Name.Data).
    void AddText(FixedString<0x40> name);

    unsigned int m_Speaker;               // +0x04
    unsigned int m_Listener;              // +0x08
    unsigned int m_VoiceID;               // +0x0c 0 = the speaker's (GetVoiceID)
    int m_CostumeID;                      // +0x10 0 = no costume (GetCostumeByID)
    std::vector<unsigned int> m_TextIDs;  // +0x18 (allocator byte +0x14)
    CSystemInfo* m_System;                // +0x24 null makes the line unplayable
    // +0x28: the IDS of the order the client plays the texts in (GcsPermutationIDs; the
    // client's hud_comm reads it as an order string). Passed as SendSpaceComm's m_PermutationIDs.
    // CanPlay needs it non-zero.
    unsigned int m_PermutationIDs;
    // +0x2c: the IDS of the comm's caption (the client's m_CaptionIDs; 0 here, the random
    // mission sets 0x32d7 "Mission Commission"). Passed as SendSpaceComm's m_CaptionIDs.
    unsigned int m_CaptionIDs;

protected:
    // The inline base part of every line ctor (e.g. 06ed9363): +0x0c / +0x10 / +0x28 / +0x2c
    // zero, no texts.
    CGcsLine(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);

    // The inline voice test of the line ctors (e.g. 06ed93a2): GetVoiceID(speaker) into
    // +0x0c; without voice properties (FUN_06fa6e50) or without every bit of Roles
    // (FUN_06fa6e30) System = null and false.
    bool HasVoiceRoles(unsigned int roles);
    // The inline text appends of the line ctors (FUN_06eb5770 / FUN_06f937c0).
    void PushText(char const* name);
    // The one-name ctor body shared by the twelve lines whose listings differ only in the
    // vtable, the role mask and the name (06ee11c0, 06edc180, ...): HasVoiceRoles(Roles);
    // rand() / 32768 == 0; +0x28 = IDS_COMM_ORDER_1; room for one text; the voice line of
    // Name with "-" (DAT_06fb6064).
    void BuildSingleVoiceLine(unsigned int roles, char const* name);
};

// Abstract line with a clone slot, vtable 06fb6268 (CGcsLine's five slots + slot 5 purecall
// 06fa9030). Only seen as the vptr the inlined copy ctors write (06ed667b, TU61 06f848f0);
// its ctor/dtor are trivial. The retail name is unknown (no RTTI).
class CGcsCloneableLine : public CGcsLine
{
public:
    // Slot 5: a heap copy of the line.
    virtual CGcsCloneableLine* Clone() = 0;

protected:
    using CGcsLine::CGcsLine;
};

// A line spoken to a list of players (0x40 bytes, vtable 06fb623c): every player with a
// ship gets the comm in its own system. Built by TU61's mission conversations (the 0x90
// class of vtable 06fbc648 derives from it, ctor 06f84790). The dtor (06f847e0, deleting
// 06f847c0) is emitted in TU61 and only frees PlayerIds.
class CGcsPlayerListLine : public CGcsCloneableLine
{
public:
    // FUN_06ed6180 (RET 4): no speaker / listener, the system, no players.
    explicit CGcsPlayerListLine(CSystemInfo* inSystem);

    // Slot 1, FUN_06ed6710 (also called directly by TU61 06f849c3): the first player with
    // a ship decides; a live speaker refuses, otherwise playable when there are texts.
    bool CanPlay() override;
    // Slot 2, LAB_06ed6200: the comm to every player's ship in the player's system; outside
    // single player the delayed "line done" message 0xb for the last such player.
    void Play() override;
    // Slot 3, FUN_06ed6560 (RET 4): Parms' listener (word 0) is the ship of one of the
    // players, and the speaker and last text match (the system is not compared).
    bool IsDone(unsigned int const* words) override;
    // Slot 5, FUN_06ed65c0: new 0x40 copy.
    CGcsCloneableLine* Clone() override;

    std::vector<unsigned int> m_PlayerIDs;    // +0x34 (allocator byte +0x30)
};

// vtable 06fb66ec, ctor FUN_06ed9330 (RET 0x10): the dock hails a launching ship (speaker:
// the dock, listener: the ship); needs voice role 0x40 (dockrequest_dock). Texts: the
// listener's faction prefix + "_short", its formation designation, number, "gcs_misc_dash",
// number-, "gcs_misc_thisis+", the dock's own prefix-, the clearance for TerminalType and
// "gcs_misc_wellwish". Caller CGcsLaunchConversation.
class CGcsLineLaunchClearance : public CGcsLine
{
public:
    CGcsLineLaunchClearance(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int terminalType);
};

// vtable 06fb6fa0, ctor FUN_06edf7a0 (RET 0xc): "gcs_misc_ack"; needs voice role 0x200
// (misc_chatter). Callers 06ee3419, 06ee3a75, 06ee3f37, 06ee471e, CGcsLaunchConversation.
class CGcsLineAck : public CGcsLine
{
public:
    CGcsLineAck(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock conversation's lines (CGcsDockConversation). Voice role 0x80 (dockrequest_docker)
// for the ship's lines, 0x40 (dockrequest_dock) for the dock's.

// vtable 06fb635c, ctor FUN_06ed6dd0 (RET 0x10): the ship (speaker) asks the dock
// (listener) to dock: "gcs_misc_thisis+", its faction prefix + "_short", designation,
// number, dash, number, "gcs_misc_to", the dock's place-, "gcs_dockrequest_request+" and
// the approach for DockType ("-").
class CGcsLineDockRequest : public CGcsLine
{
public:
    CGcsLineDockRequest(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType);
};

// vtable 06fb6390, ctor FUN_06ed72e0 (RET 0xc): the dock refuses a hostile ship
// ("gcs_dockrequest_responsehostile"). Response 0.
class CGcsLineDockHostile : public CGcsLine
{
public:
    CGcsLineDockHostile(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6454, ctor FUN_06ed74d0 (RET 0x14): the dock grants the request (response 4);
// three shapes: landing (dock type 6), a terminal up to 20 and one above 20 (its number
// spoken digit by digit).
class CGcsLineDockGranted : public CGcsLine
{
public:
    CGcsLineDockGranted(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType, int dockIndex);
};

// vtable 06fb64c0, ctor FUN_06ed7dc0 (RET 0xc): "stand by", response 3.
class CGcsLineDockStandby : public CGcsLine
{
public:
    CGcsLineDockStandby(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6504, ctor FUN_06ed80d0 (RET 0x10): "denied, no fit", response 2.
class CGcsLineDockDenied : public CGcsLine
{
public:
    CGcsLineDockDenied(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                       unsigned int dockType);
};

// vtable 06fb6534, ctor FUN_06ed8450 (RET 0x10): the dock calls a ship that waited in the
// queue ("gcs_dockrequest_nowcleared").
class CGcsLineDockNowCleared : public CGcsLine
{
public:
    CGcsLineDockNowCleared(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener, unsigned int dockType);
};

// vtable 06fb6580, ctor FUN_06ed8810 (RET 0x10): a formation leader at a jump gate / hole:
// "jumpgateopen", "goingto", the target system's prefix.
class CGcsLineJumpGateOpen : public CGcsLine
{
public:
    CGcsLineJumpGateOpen(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                         unsigned int targetSystem);
};

// vtable 06fb65b4, ctor FUN_06ed8ac0 (RET 0x10): "jumpgatedelayed", the target system.
class CGcsLineJumpGateDelayed : public CGcsLine
{
public:
    CGcsLineJumpGateDelayed(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int targetSystem);
};

// vtable 06fb65f0, ctor FUN_06ed8d20 (RET 0xc): "jumpgateopenafterdelay".
class CGcsLineJumpGateOpenAfterDelay : public CGcsLine
{
public:
    CGcsLineJumpGateOpenAfterDelay(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener);
};

// vtable 06fb6624, ctor FUN_06ed8f10 (RET 0xc): a formation leader at a trade lane ring.
class CGcsLineTradeLaneStart : public CGcsLine
{
public:
    CGcsLineTradeLaneStart(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6670, ctor FUN_06ed9100 (RET 0xc): a formation leader at its dock: "this our
// stop", "thanks for the help".
class CGcsLineThisOurStop : public CGcsLine
{
public:
    CGcsLineThisOurStop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock hail conversation's lines (CGcsDockHailConversation). The station (voice role 0x20,
// hail_dock) hails the ship; the ship answers with role 0x10 (hail_hailee).

// vtable 06fb676c, ctor FUN_06ed97e0 (RET 0x10): the hail. Attitude (the station's
// reputation towards the ship) at or below -0.6 refuses ("gcs_dhail_nopermission"); otherwise
// one of two identification requests (rand).
class CGcsLineDockHail : public CGcsLine
{
public:
    CGcsLineDockHail(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                     float attitude);
};

// vtable 06fb67c0, ctor FUN_06ed9f70 (RET 0xc): the station acknowledges the ship's data and
// asks where it is headed.
class CGcsLineDockHailReceived : public CGcsLine
{
public:
    CGcsLineDockHailReceived(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb67f4, ctor FUN_06eda290 (RET 0xc): the ship identifies itself and submits its
// data.
class CGcsLineHaileeDataSubmit : public CGcsLine
{
public:
    CGcsLineHaileeDataSubmit(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb6824, ctor FUN_06eda5a0 (RET 0xc): the refused ship's angry answer.
class CGcsLineHaileeAngry : public CGcsLine
{
public:
    CGcsLineHaileeAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb685c, ctor FUN_06eda790 (RET 0xc; callers types 1 and 5): "gcs_misc_goingto"
// (_p with formation wingmen, else _s) and the place of the guide's second target.
class CGcsLineGoingTo : public CGcsLine
{
public:
    CGcsLineGoingTo(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6884, ctor FUN_06edab00 (RET 0xc; callers types 1 and 5): "gcs_patrol_idhome"
// (_p / _s) and the place of the guide's first target.
class CGcsLinePatrolIDHome : public CGcsLine
{
public:
    CGcsLinePatrolIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// vtable 06fb6934, ctor FUN_06edae70 (RET 0xc; callers types 1 and 5): the patrol's progress
// read from slot +0x4c of the type-3 guide (CPatrolGuide::GetPathPointsToGo, LAB_06f0b2d0):
// 0 -> "gcs_patrol_finished" (_p / _s); n -> "gcs_patrol_(i|we)have(only)+", the number n,
// "gcs_patrol_morewp(s)togo-".
class CGcsLinePatrolStatus : public CGcsLine
{
public:
    CGcsLinePatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// vtable 06fb6980, ctor FUN_06edb260 (RET 0xc): a trader tells what it carries (the trade
// guide's trade good, "gcs_misc_to") or wants to get (its return good, "gcs_misc_from") and
// the place of the guide's second target.
class CGcsLineTradeStatus : public CGcsLine
{
public:
    CGcsLineTradeStatus(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb69a8, ctor FUN_06edb720 (RET 0xc): "gcs_trade_idhome" (_p / _s) and the place
// of the guide's first target.
class CGcsLineTradeIDHome : public CGcsLine
{
public:
    CGcsLineTradeIDHome(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The player hail conversation's lines (CGcsPlayerHailConversation): the hailed NPC (voice
// role 0x10, hail_hailee) answers the player's ship.

// vtable 06fb71f0, ctor FUN_06ee11c0 (RET 0xc): "gcs_phail_blowoff" -- the same player hailed
// again within 15 s.
class CGcsLinePlayerHailBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb721c, ctor FUN_06ee13b0 (RET 0xc): "gcs_phail_combatblowoff" -- the hailed ship
// is busy (CContentShipBase slot 2, byte +0x11c).
class CGcsLinePlayerHailCombatBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailCombatBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                                    unsigned int inListener);
};

// vtable 06fb7230, ctor FUN_06ee15a0 (RET 0xc): the hailed ship names itself:
// "gcs_misc_thisis+", its faction prefix + "_short", its designation and its number-.
class CGcsLinePlayerHailIdentify : public CGcsLine
{
public:
    CGcsLinePlayerHailIdentify(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// The combat conversation's lines (CGcsCombatConversation). Every ctor takes (system, speaker,
// listener) and, where noted, a fourth value; the callers pass listener 0 unless noted. Voice
// roles: 0x4000 combat_chatter, 0x4 combat_order (0xc004 with the wingman roles), 0x800 the
// station's.

// vtable 06fb69d8, ctor FUN_06edba90 (RET 0xc): "gcs_combat_deathsympathy" (the listener
// argument is ignored: +0x08 = 0).
class CGcsLineCombatDeathSympathy : public CGcsLine
{
public:
    CGcsLineCombatDeathSympathy(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int unused);
};

// vtable 06fb6a04, ctor FUN_06edbc80 (RET 0xc): role 0x4; "gcs_misc_thisis+", designation,
// number, dash, number-, "gcs_combat_takinglead" (the listener argument is ignored:
// +0x08 = 0).
class CGcsLineCombatTakingLead : public CGcsLine
{
public:
    CGcsLineCombatTakingLead(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int unused);
};

// vtable 06fb6a2c, ctor FUN_06edbf60 (RET 0xc): "gcs_combat_scream"; role 0x4000 for a ship
// (type & 0x7f0000), 0x800 otherwise.
class CGcsLineCombatScream : public CGcsLine
{
public:
    CGcsLineCombatScream(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6a50, ctor FUN_06edc180 (RET 0xc): "gcs_combat_brag".
class CGcsLineCombatBrag : public CGcsLine
{
public:
    CGcsLineCombatBrag(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6aa8, ctor FUN_06edc370 (RET 0x10): "gcs_combat_taking_damage" ("_worst" below
// 0.49 relative health); role as CGcsLineCombatScream.
class CGcsLineCombatTakingDamage : public CGcsLine
{
public:
    CGcsLineCombatTakingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, float health);
};

// vtable 06fb6b08, ctor FUN_06edc5d0 (RET 0x10): "gcs_combat_inflicting_damage" ("_worst"
// below 0.33 relative health of the victim).
class CGcsLineCombatInflictingDamage : public CGcsLine
{
public:
    CGcsLineCombatInflictingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener, float health);
};

// vtable 06fb6b30, ctor FUN_06edc800 (RET 0xc): "gcs_combat_insights".
class CGcsLineCombatInSights : public CGcsLine
{
public:
    CGcsLineCombatInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6b5c, ctor FUN_06edc9f0 (RET 0xc): "gcs_combat_hasinsights".
class CGcsLineCombatHasInSights : public CGcsLine
{
public:
    CGcsLineCombatHasInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6b8c, ctor FUN_06edcbe0 (RET 0xc): "gcs_combat_rejoiningform".
class CGcsLineCombatRejoiningForm : public CGcsLine
{
public:
    CGcsLineCombatRejoiningForm(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// vtable 06fb6bdc, ctor FUN_06edcdd0 (RET 0xc): "gcs_combat_order_disengage",
// "gcs_combat_announce_allclear".
class CGcsLineCombatOrderDisengage : public CGcsLine
{
public:
    CGcsLineCombatOrderDisengage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener);
};

// vtable 06fb6bf0, ctor FUN_06edd000 (RET 0xc): "gcs_combat_announce_allclear".
class CGcsLineCombatAllClear : public CGcsLine
{
public:
    CGcsLineCombatAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6c1c, ctor FUN_06edd1f0 (RET 0xc): role 0xc004; "gcs_combat_resume_trade+",
// "gcs_misc_to", the place of the guide's first target.
class CGcsLineCombatResumeTrade : public CGcsLine
{
public:
    CGcsLineCombatResumeTrade(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6c4c, ctor FUN_06edd500 (RET 0xc): role 0x4; "gcs_combat_resume_patrol".
class CGcsLineCombatResumePatrol : public CGcsLine
{
public:
    CGcsLineCombatResumePatrol(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6c74, ctor FUN_06edd6f0 (RET 0xc): role 0x4; "gcs_combat_engaging+" and the
// target's faction + "_short", designation and number-; a text id of 0 makes the line
// unplayable. The third argument is the TARGET only, never the listener: +0x08 = 0, so the
// comm is wing chatter addressed to nobody (the client plays it without the talking head).
class CGcsLineCombatEngaging : public CGcsLine
{
public:
    CGcsLineCombatEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inTarget);
};

// vtable 06fb6cf0, ctor FUN_06edda20 (RET 0x10): role 0x4; "gcs_combat_noengaging+" and
// "gcs_combat_noengagereason_tootough_01-" (Reason 2) / "..._toofar_01-".
class CGcsLineCombatNoEngaging : public CGcsLine
{
public:
    CGcsLineCombatNoEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, int reason);
};

// vtable 06fb6d1c, ctor FUN_06eddc10 (RET 0xc): role 0x4; "gcs_combat_askengage".
class CGcsLineCombatAskEngage : public CGcsLine
{
public:
    CGcsLineCombatAskEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb6d48, ctor FUN_06edde00 (RET 0xc): "gcs_combat_order_engage".
class CGcsLineCombatOrderEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6d78, ctor FUN_06eddff0 (RET 0x10): role 0x4; "gcs_combat_order_noengage-" and
// the reason as CGcsLineCombatNoEngaging.
class CGcsLineCombatOrderNoEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderNoEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener, int reason);
};

// vtable 06fb6db0, ctor FUN_06ede1e0 (RET 0xc): "gcs_combat_announce_enemysighted".
class CGcsLineCombatEnemySighted : public CGcsLine
{
public:
    CGcsLineCombatEnemySighted(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6ddc, ctor FUN_06ede3d0 (RET 0xc): role 0x4; the listener's faction + "_short",
// designation, number-, "gcs_combat_askforhelp".
class CGcsLineCombatAskForHelp : public CGcsLine
{
public:
    CGcsLineCombatAskForHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb6e04, ctor FUN_06ede6c0 (RET 0xc): role 0x4; "gcs_misc_ack",
// "gcs_combat_comingin" (_p / _s).
class CGcsLineCombatComingIn : public CGcsLine
{
public:
    CGcsLineCombatComingIn(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6e30, ctor FUN_06ede9b0 (RET 0xc): role 0x4; "this is" the speaker (faction,
// designation, number) "to" the listener (faction, designation, number-),
// "gcs_combat_offerhelp".
class CGcsLineCombatOfferHelp : public CGcsLine
{
public:
    CGcsLineCombatOfferHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb6e84, ctor FUN_06ededd0 (RET 0x10): role 0xc004;
// "gcs_misc_attentionallwingmen+", "gcs_combat_order_retreattowards+", the place of the
// guide's first target, the flee reason.
class CGcsLineCombatRetreatTowards : public CGcsLine
{
public:
    CGcsLineCombatRetreatTowards(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener, int reason);
};

// vtable 06fb6f2c, ctor FUN_06edf160 (RET 0x10): role 0x4; "gcs_combat_announce_flee", the
// flee reason.
class CGcsLineCombatAnnounceFlee : public CGcsLine
{
public:
    CGcsLineCombatAnnounceFlee(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, int reason);
};

// vtable 06fb6f58, ctor FUN_06edf3c0 (RET 0xc): "gcs_combat_announce_ff".
class CGcsLineCombatFriendlyFire : public CGcsLine
{
public:
    CGcsLineCombatFriendlyFire(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6f8c, ctor FUN_06edf5b0 (RET 0xc): "gcs_combat_announce_combatdrift".
class CGcsLineCombatDrift : public CGcsLine
{
public:
    CGcsLineCombatDrift(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7264, ctor FUN_06ee1830 (RET 0xc): a station (role 0x800):
// "gcs_combat_attentionallunits", "gcs_misc_thisis+", its place, "gcs_combat_announce_allclear".
class CGcsLineStationAllClear : public CGcsLine
{
public:
    CGcsLineStationAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb72ac, ctor FUN_06ee1b50 (RET 0xc): a station (role 0x800) under attack: without
// a place name nothing; else (rand) "gcs_combat_attentionallunits", "gcs_misc_thisis+", its
// place, "gcs_combat_announce_engage" -- or "gcs_combat_manturrets".
class CGcsLineStationEngage : public CGcsLine
{
public:
    CGcsLineStationEngage(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The scan conversation's lines (CGcsScanConversation), voice role 0x8. Except
// CGcsLineScanAnnounce they are the one-name template (CGcsLine::BuildSingleVoiceLine).

// vtable 06fb7324, ctor FUN_06ee5c20 (RET 0xc): "this is" the patrol (faction, designation,
// number) "to" the scanned ship (faction, designation, number, dash, number-),
// "gcs_scan_announce".
class CGcsLineScanAnnounce : public CGcsLine
{
public:
    CGcsLineScanAnnounce(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7350, ctor FUN_06ee6090 (RET 0xc): "gcs_scan_nothingfound".
class CGcsLineScanNothingFound : public CGcsLine
{
public:
    CGcsLineScanNothingFound(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb7378, ctor FUN_06ee6280 (RET 0xc): "gcs_scan_orderdrop".
class CGcsLineScanOrderDrop : public CGcsLine
{
public:
    CGcsLineScanOrderDrop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb739c, ctor FUN_06ee6470 (RET 0xc): "gcs_scan_refuse".
class CGcsLineScanRefuse : public CGcsLine
{
public:
    CGcsLineScanRefuse(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb73c0, ctor FUN_06ee6660 (RET 0xc): "gcs_scan_comply".
class CGcsLineScanComply : public CGcsLine
{
public:
    CGcsLineScanComply(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb73e4, ctor FUN_06ee6850 (RET 0xc): "gcs_scan_angry".
class CGcsLineScanAngry : public CGcsLine
{
public:
    CGcsLineScanAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7408, ctor FUN_06ee6a40 (RET 0xc): "gcs_scan_happy".
class CGcsLineScanHappy : public CGcsLine
{
public:
    CGcsLineScanHappy(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7434, ctor FUN_06ee6c30 (RET 0xc): "gcs_scan_lootdestroyed" (the third argument
// is the loot taker, not the scanned ship).
class CGcsLineScanLootDestroyed : public CGcsLine
{
public:
    CGcsLineScanLootDestroyed(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// The fidget conversation's lines (CGcsFidgetConversation), voice role 0x400 (fidget). Every
// ctor takes (system, speaker, listener); the conversation passes listener 0 unless noted.

// vtable 06fb6fcc, ctor FUN_06edf950 (RET 0xc): "gcs_fidget_traderumor" (one-name template).
class CGcsLineFidgetTradeRumor : public CGcsLine
{
public:
    CGcsLineFidgetTradeRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb7010, ctor FUN_06edfb40 (RET 0x10): a trader tells what it heard about Good:
// "gcs_fidget_trade_ihear+", the good's prefix, "gcs_fidget_talkcargo-".
class CGcsLineFidgetTradeIHear : public CGcsLine
{
public:
    CGcsLineFidgetTradeIHear(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, unsigned int good);
};

// vtable 06fb703c, ctor FUN_06edfde0 (RET 0xc): "gcs_fidget_trade_simple" (one-name template).
class CGcsLineFidgetTradeSimple : public CGcsLine
{
public:
    CGcsLineFidgetTradeSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7068, ctor FUN_06edffd0 (RET 0xc): the formation leader asks its wingmen for
// their status: "gcs_misc_attentionallwingmen+", "gcs_misc_thisis+", its faction prefix +
// "_short", designation, number, dash, number-, "gcs_fidget_whatstatus-".
class CGcsLineFidgetStatusQuery : public CGcsLine
{
public:
    CGcsLineFidgetStatusQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7128, ctor FUN_06ee0390 (RET 0xc; the listener is the leader): a wingman
// answers: "gcs_misc_thisis+", designation, number, dash, number-, and its damage by relative
// health (below 0.3 large, 0.75 medium, 1.0 small, else none).
class CGcsLineFidgetStatusReport : public CGcsLine
{
public:
    CGcsLineFidgetStatusReport(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb7154, ctor FUN_06ee06d0 (RET 0xc): "gcs_fidget_patrolrumor" (one-name template).
class CGcsLineFidgetPatrolRumor : public CGcsLine
{
public:
    CGcsLineFidgetPatrolRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7180, ctor FUN_06ee08c0 (RET 0xc): "gcs_fidget_patrolsimple" (one-name template).
class CGcsLineFidgetPatrolSimple : public CGcsLine
{
public:
    CGcsLineFidgetPatrolSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb71b4, ctor FUN_06ee0ab0 (RET 0xc; speaker a wingman, listener its leader): "gcs_
// misc_thisis+", its faction prefix + "_short", designation, number, dash, number-,
// "gcs_fidget_patrol_wpremainquery-".
class CGcsLineFidgetWaypointQuery : public CGcsLine
{
public:
    CGcsLineFidgetWaypointQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// vtable 06fb71c8, ctor FUN_06ee0e10 (RET 0xc; speaker the leader, listener the wingman): the
// patrol guide's points to go (slot +0x4c): 0 -> "gcs_patrol_finished" (_p / _s); n ->
// "gcs_patrol_wehave(only)+", the number n, "gcs_patrol_morewp(s)togo-". A twin of
// CGcsLinePatrolStatus (role 0x400, the ship looked up before the voice test, a rand() test
// in the n branch, always "we").
class CGcsLineFidgetPatrolStatus : public CGcsLine
{
public:
    CGcsLineFidgetPatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// Base conversation (vtable 06fb6284: FUN_06ed6db0 deleting dtor, LAB_06ee1f40,
// purecall, FUN_06ee1f60, LAB_06ed6da0). +0x04 allocator byte, +0x08 the lines, +0x14 the
// finished flag. TU61 (06f84be0, 06f84d20) derives from it too.
class CGcsConversation
{
public:
    CGcsConversation() = default;
    // FUN_06ee2b70: every line is deleted, front first.
    virtual ~CGcsConversation();
    // LAB_06ee1f40: plays the first line (tail call of its +0x08), nothing without lines.
    virtual void Start();
    // Slot 2: whether the conversation can take place (e.g. LAB_06ee8870: +0x18 != 0).
    virtual bool IsValid() = 0;
    // FUN_06ee1f60 (RET 4): the first line that takes Parms is deleted and removed; the
    // next one plays when it CanPlay, otherwise the conversation is finished.
    // False when no line took Parms.
    virtual bool OnMessage(unsigned int const* parms);
    // LAB_06ed6da0: +0x14.
    virtual bool IsFinished();

    std::vector<CGcsLine*> m_Lines;       // +0x08
    bool m_Finished = false;             // +0x14

protected:
    // The conversation ctors' common step: a line that CanPlay is appended (FUN_06f937c0),
    // otherwise it is deleted through its vtable and false is returned (the caller then
    // clears its system, which makes IsValid false).
    bool AddLine(CGcsLine* line);
};

class CGcsLaunchEvent;      // DockQueues.h (type 3)
class CGcsDockGrantedEvent; // DockQueues.h (type 2)
class CGcsObjectEvent;      // below (types 1..3)
class CGcsPlayerObjectEvent; // below (type 5)

// Type 1 (0x24 bytes, vtable 06fb72c0: IsValid FUN_06ee6e20), ctor FUN_06ee2000 (RET 4): the
// station hails a SpacePop ship (CGcsDockHailEvent). The hail first; a hostile attitude
// (<= -0.6) gets the ship's angry answer, otherwise the ship submits its data, the station
// acknowledges, and the ship's guide type adds what it is doing (2 trade, 3 patrol, 4 wander).
class CGcsDockHailConversation : public CGcsConversation
{
public:
    // Reads the event's +0x04..+0x0c only (any type-1 event).
    explicit CGcsDockHailConversation(CGcsObjectEvent const* event);
    // FUN_06ee6e20 (shared with type 2).
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the station)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
};

// Type 2 (0x34 bytes, vtable 06fb7448: IsValid FUN_06ee6e20), ctor FUN_06ee6e60 (RET 4): a
// ship at a dock target (the event's speaker; listener the ship). By the target's type:
// 0x400 no line; 0x40 / 0x800 (jump gate / hole) and 0x80 (trade lane ring) a line of the
// formation leader of a SpacePop formation; anything else the dock request (unless the ship
// waited in the queue) and the dock's answer by Response. A line that cannot play clears
// System.
class CGcsDockConversation : public CGcsConversation
{
public:
    explicit CGcsDockConversation(CGcsDockGrantedEvent const* event);
    // FUN_06ee6e20: System, the listener's ship (FindShip) and the speaker (FindShipOrSolar).
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the dock target)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
    int m_DockIndex;                      // +0x24 event +0x10
    unsigned int m_DockType;              // +0x28 event +0x14
    int m_Response;                       // +0x2c event +0x18 (0 hostile, 2 denied, 3 stand by,
                                        //        4 granted; 1 and others no answer)
    // +0x30 event +0x1c (byte): the ship waited in the dock queue -- only the dock's
    // "now cleared" line is spoken.
    bool m_WaitedInQueue;
};

// Type 3 (0x2c bytes, vtable 06fb7470: IsValid LAB_06ee8870), ctor FUN_06ee8880 (RET 4): a
// ship leaves a terminal. The dock clears it (CGcsLineLaunchClearance); a ship that is no
// player's answers with CGcsLineAck. Either line failing to play clears System.
class CGcsLaunchConversation : public CGcsConversation
{
public:
    explicit CGcsLaunchConversation(CGcsLaunchEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the dock)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
    int m_DockIndex;                      // +0x24 event +0x10
    unsigned int m_TerminalType;          // +0x28 event +0x14
};

// Type 5 (0x24 bytes, vtable 06fb72e8: IsValid LAB_06ee8870), ctor FUN_06ee4cd0 (RET 4): a
// player hails an NPC (CGcsHandlerSet message 0x1f). The object's formation leader (the
// object itself outside a formation) answers when its attitude towards the player is at
// least -0.6 and it is a SpacePop ship: busy -> combat blow-off; the same player within 15 s
// -> blow-off; otherwise it names itself and its guide type adds what it is doing (2 trade,
// 3 patrol, 4 wander).
class CGcsPlayerHailConversation : public CGcsConversation
{
public:
    explicit CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event);
    // LAB_06ee8870 (shared with type 3): System != null.
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    CContentPlayerState* m_Player;        // +0x1c event +0x08
    CContentSpaceObj* m_Object;           // +0x20 event +0x0c
};

class CGcsCombatEvent;      // below (types 6..0x10)
class CGcsScanEvent;        // below (types 0x11..0x18)
class CGcsFidgetEvent;      // below (type 0x19)

// Types 0x11..0x18 (0x24 bytes, vtable 06fb72fc: IsValid LAB_06ee8870), ctor FUN_06ee55f0
// (RET 4): a patrol scans a ship. One line per type (0x14: a scanned NPC complies first; 0x15
// the scanned NPC refuses); a line that cannot play is deleted and clears System. Type 0x17
// (and 0x15 with a player listener) reaches the common tail with no line: retail calls
// through a null pointer there (the scan worker never sends them).
class CGcsScanConversation : public CGcsConversation
{
public:
    explicit CGcsScanConversation(CGcsScanEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x0c (the patrol)
    unsigned int m_Listener;              // +0x20 event +0x10 (the scanned ship)
};

// Types 6..0x10 (0x1c bytes, vtable 06fb72d4: IsValid LAB_06ee8870), ctor FUN_06ee2c20 (RET
// 4): combat chatter, one case per event type (see the ctor). Only the event's system is
// kept; lines that cannot play are deleted and clear it.
class CGcsCombatConversation : public CGcsConversation
{
public:
    explicit CGcsCombatConversation(CGcsCombatEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04

private:
    // The ctor's common tail (e.g. 06ee2d40): a line that can play is appended (true);
    // otherwise it is deleted and System = null (false).
    bool AddLineOrClear(CGcsLine* line);
    // The "the formation acknowledges" loop of cases 9, 0xa, 0xb, 0xe (e.g. 06ee3370): the
    // formation of Ship is collected again (FUN_06f66220) and every member after the first
    // that is no player's (FUN_06f49bc0) acknowledges Ship with CGcsLineAck; the first line
    // that cannot play stops it (deleted, System = null).
    void AddFormationAcks(CContentShipBase* ship);
    // Cases 9 / 0xb, leader with an id divisible by 5 (e.g. 06ee3103): on the rand
    // pick the first member after the first that is no player's asks to engage, else (or
    // with none) Ship announces the enemy. False when that line could not play.
    bool AddEnemySightedLine(CContentShipBase* ship);
};

// Type 0x19 (0x24 bytes, vtable 06fb745c: the base's deleting dtor 06ed6db0, IsValid
// LAB_06ee8870), ctor FUN_06ee7b00 (RET 4): an NPC near a player chatters
// (CGcsFidgetHandler). By the ship's guide type (slot +0x28: 2 trade, 3 patrol, 4 wander) and the event's Kind (0
// simple, 1 formation status, 2 rumour) one line, or the leader's status query and the
// wingmen's answers. A line that cannot play is deleted and clears System.
class CGcsFidgetConversation : public CGcsConversation
{
public:
    explicit CGcsFidgetConversation(CGcsFidgetEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

    CSystemInfo* m_System;                // +0x18 event +0x04
    CContentSpaceObj* m_Ship;             // +0x1c event +0x08 (an NPC ship, not null-tested)
    int m_Kind;                           // +0x20 event +0x0c

private:
    // The status query of Kind 1 with more than one member (e.g. 06ee7c72): the
    // leader's CGcsLineFidgetStatusQuery, then every member after the first answers
    // (CGcsLineFidgetStatusReport, listener the leader). The first line that cannot play is
    // deleted, System = null, and false is returned.
    bool AddStatusQuery(std::vector<CContentShipBase*> const& members);
};

// ---------------------------------------------------------------------------------------
// Events handed to the conversation manager. Every event class has a one-slot vtable
// whose slot 0 returns its type (ICF-shared constant getters).
// ---------------------------------------------------------------------------------------

// CGcsFidgetEvent::Kind / CGcsFidgetConversation::Kind.
enum GcsFidgetKind
{
    GCS_FIDGET_SIMPLE = 0,            // one chatter line
    GCS_FIDGET_FORMATION_STATUS = 1,   // the leader's status query and the wingmen's answers
    GCS_FIDGET_RUMOR = 2              // a rumour line
};

// The event types (CGcsEvent::GetType; also the comm categories of IsGcsCommAllowed /
// RecordGcsComm), named after the message or scan step that queues them and the lines they
// build. QueueConversation builds nothing for 4.
enum GcsEventType
{
    GCS_EVENT_DOCK_HAIL = 1,            // dock hail handler: a touched phantom's solar hails
    GCS_EVENT_DOCK_GRANTED = 2,         // CGcsDockConversation
    GCS_EVENT_LAUNCH = 3,               // CGcsLaunchConversation
    GCS_EVENT_UNUSED_4 = 4,
    GCS_EVENT_PLAYER_HAIL = 5,          // message 0x1f, CGcsPlayerHailConversation
    GCS_EVENT_DAMAGED = 6,              // OBJECT_DAMAGED: inflicting / taking damage
    GCS_EVENT_KILLED = 7,               // DEATH_FUSE_LIT / OBJECT_DESTROYED: brag, scream
    GCS_EVENT_IN_SIGHTS = 8,            // SHIP_IN_SIGHTS
    GCS_EVENT_ENGAGE = 9,               // COMBAT_STATE 0
    GCS_EVENT_COMBAT_OVER = 0xa,        // COMBAT_STATE 3 / 4: all clear
    GCS_EVENT_NO_ENGAGE = 0xb,          // COMBAT_STATE 1 / 2
    GCS_EVENT_HELP = 0xc,               // NPC_TURNED_HOSTILE: offer / ask for help
    GCS_EVENT_DRIFT = 0xd,              // COMBAT_DRIFT
    GCS_EVENT_FLEE = 0xe,               // FLEE_REQUEST
    GCS_EVENT_FRIENDLY_FIRE = 0xf,      // DAMAGE_REPUTATION
    GCS_EVENT_LEADER_CHANGED = 0x10,    // FORMATION_LEADER_CHANGED: taking the lead
    GCS_EVENT_SCAN_ANNOUNCE = 0x11,     // the scan worker (FCargoScanRoute) steps below
    GCS_EVENT_SCAN_NOTHING_FOUND = 0x12,
    GCS_EVENT_SCAN_CONTRABAND = 0x13,   // order to drop
    GCS_EVENT_SCAN_JETTISONED = 0x14,
    GCS_EVENT_SCAN_RESPONSE = 0x15,     // an NPC answered (refuses)
    GCS_EVENT_SCAN_HOSTILE = 0x16,
    GCS_EVENT_SCAN_UNUSED_17 = 0x17,    // no line; nothing queues it
    GCS_EVENT_SCAN_LOOT_TAKEN = 0x18,
    GCS_EVENT_FIDGET = 0x19,            // CGcsFidgetHandler
};

class CGcsEvent
{
public:
    virtual int GetType() const = 0;

    CSystemInfo* m_System = nullptr;      // +0x04
};

// Types 1..3: two space objects (+0x08 the speaker, +0x0c the listener; the admission
// test FUN_06eebd10 and the record FUN_06eeb920 take them in this order).
class CGcsObjectEvent : public CGcsEvent
{
public:
    unsigned int m_Speaker = 0;           // +0x08
    unsigned int m_Listener = 0;          // +0x0c
};

// Type 1 (vtable 06fb74c0 = {LAB_06ee9e10}), built by the dock hail handler: the solar of
// the touched phantom speaks to the ship.
class CGcsDockHailEvent : public CGcsObjectEvent
{
public:
    int GetType() const override;
};

// Type 5 (vtable 06fb74bc = {LAB_06ee99a0}), built by CGcsHandlerSet for message 0x1f.
class CGcsPlayerObjectEvent : public CGcsEvent
{
public:
    int GetType() const override;

    CContentPlayerState* m_Player = nullptr;  // +0x08 FindContentPlayerStateByShip(&Parms[0])
    CContentSpaceObj* m_Object = nullptr;     // +0x0c System->FindSpaceObj(Parms[1])
};

// Types 6..0x10 (vtable 06fb74d4 = {FUN_06eea860}: the ICF getter returns +0x10), built on
// the stack by CGcsCombatHandler for the combat messages. The four derived classes (own
// vtables holding the same getter) add a value at +0x14.
class CGcsCombatEvent : public CGcsEvent
{
public:
    int GetType() const override;

    unsigned int m_ObjectA = 0;           // +0x08 (e.g. the attacker / the ship)
    unsigned int m_ObjectB = 0;           // +0x0c (e.g. the victim / the target)
    int m_Type = 0;                       // +0x10
};

// Type 6 (vtable 06fb74d0): +0x14 the victim's relative health.
class CGcsCombatDamageEvent : public CGcsCombatEvent
{
public:
    float m_Health = 0.0f;                // +0x14
};

// Type 0xa (vtable 06fb74c8): +0x14 message 0x1001's word 0 (3 or 4).
class CGcsCombatOverEvent : public CGcsCombatEvent
{
public:
    int m_Reason = 0;                     // +0x14
};

// Type 0xb (vtable 06fb74cc): +0x14 message 0x1001's word 0 (1 or 2; 2 = too tough).
class CGcsCombatNoEngageEvent : public CGcsCombatEvent
{
public:
    int m_Reason = 0;                     // +0x14
};

// Type 0xe (vtable 06fb74c4): +0x14 message 0x1004's word 1, the flee reason.
class CGcsCombatFleeEvent : public CGcsCombatEvent
{
public:
    int m_Reason = 0;                     // +0x14
};

// Types 0x11..0x18 (vtable 06fb857c = {FUN_06f33f80}: the ICF getter returns +0x08), built by
// the patrol_path guide's scan worker (TU37 06f0cbc0): 0x11 stand by for the scan, 0x12
// nothing found, 0x13 contraband found, 0x14 the player jettisoned, 0x15 an NPC answered,
// 0x16 turn hostile, 0x18 someone else took the loot.
class CGcsScanEvent : public CGcsEvent
{
public:
    int GetType() const override;

    int m_Type = 0;                       // +0x08
    unsigned int m_Speaker = 0;           // +0x0c the patrol ship
    unsigned int m_Listener = 0;          // +0x10 the scanned ship
    unsigned int m_LootTakerID = 0;       // +0x14 type 0x18: the ship that took the loot
    unsigned int m_CargoGoodID = 0;       // +0x18 type 0x13: the scanned good
    unsigned int m_ScanResponse = 0;      // +0x1c 1; type 0x15: get_scan_response (1 / 2)
};

// Type 0x19 (vtable 06fb74d8 = {LAB_06eea870}: 0x19), built on the stack by CGcsFidgetHandler.
class CGcsFidgetEvent : public CGcsEvent
{
public:
    int GetType() const override;

    CContentSpaceObj* m_Ship = nullptr;   // +0x08 the chattering NPC (a formation leader)
    int m_Kind = 0;                       // +0x0c 0 simple, 1 formation status, 2 rumour
};

// ---------------------------------------------------------------------------------------
// Conversation manager (DAT_06fd1c08, 0x24 bytes, vtable 06fb7484 = {LAB_06ee91b0}).
// Built by TU53's static initializer 06f5c980 (FUN_06ee8a70, atexit 06f5c9a0 ->
// FUN_06ee8af0).
// ---------------------------------------------------------------------------------------

// A delayed controller message (0x18 bytes): four words, the time waited and the delay.
struct GcsDelayedMessage
{
    unsigned int systemID;            // +0x00 sent as message word 1
    unsigned int speaker;            // +0x04 sent as message word 2
    unsigned int listener;            // +0x08 sent as message word 0
    unsigned int lastTextID;            // +0x0c sent as message word 3
    float elapsed;                      // +0x10 0 when queued
    float delay;                        // +0x14
};

// Message 0xb ("line done") as FUN_06ee8c50 sends it (0x14 bytes): {listener, system id,
// speaker, last text, ?}, the layout CGcsLine::IsDone reads. Retail leaves the last word
// uninitialised.
struct GcsSentMessage
{
    unsigned int words[5];
};

// The empty base of CGcsConversationManager at +0x04 (sharing the address with bEnabled).
// Its ctor sets DAT_06fcf1b0 = the derived object before any member is built; its dtor
// FUN_06eec4d0 clears it after the members are gone and is the state-0 unwind action of both
// FUN_06ee8a70 and FUN_06ee8af0. Retail name unknown (no RTTI).
class CGcsConversationManagerInstance
{
public:
    CGcsConversationManagerInstance();
    ~CGcsConversationManagerInstance();     // FUN_06eec4d0
};

class CGcsConversationManager : public CGcsConversationManagerInstance
{
public:
    // FUN_06ee8a70: the base (DAT_06fcf1b0 = this), then enabled and empty.
    CGcsConversationManager();
    // FUN_06ee8af0: every conversation deleted, then the members, then the base
    // (DAT_06fcf1b0 cleared). Not virtual: vtable 06fb7484 has the single slot below
    // (06fb7488 starts the next vtable) and the dtor is only called directly (atexit 06f5c9a0).
    ~CGcsConversationManager();

    // Slot 0, LAB_06ee91b0 (RET 0x14): {*A, *B, *C, *D, 0, *Delay} appended to the delayed
    // messages. Callers outside TU25 reach it through the vtable.
    virtual void QueueMessage(unsigned int const* a, unsigned int const* b,
                              unsigned int const* c, unsigned int const* d,
                              float const* delay);

    // FUN_06ee8bd0 (RET 4): while enabled, the first conversation whose OnMessage takes
    // Parms is deleted once it is finished. SpaceSupport 06f5dc4b.
    void OnMessage(unsigned int const* parms);
    // FUN_06ee8c50 (RET 4): outside single player, every delayed message whose time is up
    // is sent (message 0xb to the SpaceSupport controller). SpaceSupport heartbeat 06f5d722.
    void Update(float deltaTime);
    // FUN_06ee8d70 (RET 4): starts the conversation of Event; 1.0 when one was queued (for
    // type 7 the first line's +0x10), 0.0 otherwise.
    float QueueConversation(CGcsEvent const* event);
    // FUN_06ee9140 (RET 4, caller TU61 06f8c56a): while enabled, a clone of Conversation
    // (slot 5) is started and queued when valid, deleted otherwise; true when queued.
    bool Add(CRmConversationBase* conversation);

    bool m_Enabled = true;                               // +0x04
    std::list<CGcsConversation*> m_Conversations;         // +0x08 (head +0x0c, size +0x10)
    std::vector<GcsDelayedMessage> m_DelayedMessages;    // +0x18 (allocator byte +0x14)
};

// DAT_06fd1c08.
extern CGcsConversationManager g_GcsConversations;
// DAT_06fcf1b0: the live manager (set by its ctor, cleared by its dtor).
extern CGcsConversationManager* g_GcsConversationManager;

// ---------------------------------------------------------------------------------------
// Handlers (base vtable 06fb7494: LAB_06ee9640 deleting dtor, purecall, purecall).
// ---------------------------------------------------------------------------------------

// CGcsHandler::GetType, the key of the handler registry GetGcsHandler.
enum GcsHandlerType
{
    GCS_HANDLER_DOCK_HAIL = 0,   // CGcsDockHailHandler
    GCS_HANDLER_COMBAT = 1,     // CGcsCombatHandler
    GCS_HANDLER_FIDGET = 2      // CGcsFidgetHandler
};

class CGcsHandler
{
public:
    // FUN_06ee9630: vptr reset only.
    virtual ~CGcsHandler() = default;
    // Slot 1: a SpaceSupport message (RET 8).
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms) = 0;
    // Slot 2.
    virtual int GetType() const = 0;
};

// Parms of message 0x2d as the dock hail handler reads them.
struct GcsPhantomTouch
{
    unsigned int ship;                  // +0x00
    void* phantom;                      // +0x04
    unsigned int system;                // +0x08
};

// Handler 0 (0x24 bytes, vtable 06fb7488: FUN_06ee99b0, LAB_06ee9c10, LAB_06ea1450):
// a 2500 m phantom around every dockable solar with voice data; a ship touching one is
// hailed by the solar (event type 1) unless the pair is in the recent-hail list.
class CGcsDockHailHandler : public CGcsHandler
{
public:
    CGcsDockHailHandler() = default;
    // FUN_06ee9aa0: OnSystemUnloaded(&0), then the members.
    ~CGcsDockHailHandler() override;
    // LAB_06ee9c10.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    // LAB_06ea1450: 0.
    int GetType() const override;

    // FUN_06ee9b70 (thiscall, RET 0xc): {*Phantom, *Ship} appended to the recent hails; a
    // SpaceSupport timer {DAT_06fcf0f4, &entry} removes the oldest after Delay seconds.
    // Phantom 0 matches every phantom. Callers TU29 06ef58d8, TU53 06f5e1de, 06f60be0.
    void SuppressHail(unsigned int const* ship, void* const* phantom, int delay);

    // FUN_06ee9e20 (RET 4): message 0x3c, *SystemId loaded.
    void OnSystemLoaded(unsigned int const* systemID);
    // FUN_06eea080 (RET 4): message 0x3d and the dtor; *SystemId 0 = every system.
    void OnSystemUnloaded(unsigned int const* systemID);

    // +0x04: system -> phantom -> solar.
    std::map<unsigned int, std::map<void*, unsigned int>> m_Phantoms;
    // +0x18: recent hails {phantom (0 = any), ship}.
    std::list<std::pair<void*, unsigned int>> m_RecentHails;
};

// Handler 1 (4 bytes, vtable 06fb74a0: FUN_06ee9670, LAB_06eea160, LAB_06ee9e10).
class CGcsCombatHandler : public CGcsHandler
{
public:
    // LAB_06eea160: the combat messages 0xd (damage), 0x38 / 0x39 (a ship died), 0x1001
    // (engage / no engage / over), 0x1002 (drift), 0x1003 (help), 0x1004 (flight), 0x1005
    // (friendly fire), 0x1009 (taking the lead), 0x100e (in sights) become combat events (types
    // 6..0x10) once IsGcsCommAllowed passes; each is recorded and queued. Message 0x38 gets
    // the queued conversation's result in its word 3.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    // LAB_06ee9e10: 1.
    int GetType() const override;
};

// DAT_06fcf0dc: 2500^2, the squared range of the fidget chatter (static initializer
// 06eea880 stores 0x4abebc20; read by CGcsFidgetHandler 06eeab9c / 06eeaccf).
extern float g_GcsFidgetRangeSquared;

// Handler 2 (4 bytes, vtable 06fb74ac: FUN_06ee9670, LAB_06eea890, LAB_06ee9660): the fidget
// chatter of NPCs near players.
class CGcsFidgetHandler : public CGcsHandler
{
public:
    // LAB_06eea890: on message 0x20 every player not yet handled this
    // tick may (rand) get a chattering formation leader within 2500 m (event type 0x19);
    // the players near that leader count as handled.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    // LAB_06ee9660: 2.
    int GetType() const override;
};

// FUN_06ee93f0 (cdecl): the handler of *Type from DAT_06fcf0e0, created on first use
// (0, 1, 2); null for any other type. The map does not own the handlers.
CGcsHandler* __cdecl GetGcsHandler(int const* type);

// The handler set (DAT_06fd1bf0, 0x14 bytes, vtable 06fb74b8 = {FUN_06ee9900}); TU53's
// static initializer 06f5c9c0 builds it (FUN_06f5ca00, atexit 06f5c9e0 -> FUN_06ee9690).
class CGcsHandlerSet
{
public:
    CGcsHandlerSet() = default;
    // FUN_06ee9690: every handler deleted, front first. Not virtual: the vtable 06fb74b8 has
    // the single slot below (06fb74bc starts the type-5 event's vtable) and the dtor is only
    // called directly (atexit 06f5c9e0).
    ~CGcsHandlerSet();
    // FUN_06ee9900 (RET 8): message 0x1f starts a type 5 conversation; every other
    // message goes to each handler in order. SpaceSupport 06f5d5d0 / 06f5d833.
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms);

    // FUN_06ee9740 (RET 4): GetGcsHandler(Type) appended (no null test). SpaceSupport
    // FUN_06f5cda0 adds 0, 1, 2.
    void AddHandler(int const* type);

    std::vector<CGcsHandler*> m_Handlers;  // +0x08 (allocator byte +0x04)
};

// DAT_06fd1bf0.
extern CGcsHandlerSet g_GcsHandlers;

// ---------------------------------------------------------------------------------------
// Admission (the gcs_clamp flag DAT_06fce368 lives in Content.cpp).
// ---------------------------------------------------------------------------------------

// A spoken comm as FUN_06eeb920 remembers it (list node payload, 0x20 bytes).
struct GcsRecentComm
{
    CSystemInfo* system;                // +0x00
    float time;                         // +0x04 the game time
    Vector position;                    // +0x08 GetLocation of the speaker (else listener)
    unsigned int speaker;               // +0x14
    unsigned int listener;              // +0x18
    int Field_0x1c;                     // +0x1c -1 from FUN_06eeb920; not read by the other
                                        // user of DAT_06fcf158, FUN_06eebd10
};

// FUN_06eeba30 (cdecl): DAT_06fce360, the interval of a category without its own.
void __cdecl SetGcsDefaultInterval(double interval);
// FUN_06eeba50 (cdecl): DAT_06fcf140.insert({Category, Interval}) (an existing entry wins).
void __cdecl SetGcsCategoryInterval(int category, float interval);
// FUN_06eebb00 (cdecl): DAT_06fcf128.insert({Category, Chance}).
void __cdecl SetGcsCategoryChance(int category, float chance);
// FUN_06eebbb0 (cdecl): DAT_06fcf0fc.insert({Category, true}): categories a speaker that
// is not a SpacePop ship may use.
void __cdecl EnableGcsSpeakerCategory(int category);
// FUN_06eebc60 (cdecl): DAT_06fcf110.insert({Category, true}): the same for listeners.
void __cdecl EnableGcsListenerCategory(int category);

// FUN_06eebd10 (cdecl): whether a comm of Category between Speaker and Listener may be
// spoken now.
bool __cdecl IsGcsCommAllowed(int category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener);
// FUN_06eeb920 (cdecl): remembers a spoken comm (at most 10 per category, newest first).
void __cdecl RecordGcsComm(int category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener);
