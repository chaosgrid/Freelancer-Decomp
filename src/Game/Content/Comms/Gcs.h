// GCS, the radio chatter of NPCs in space: the handler set, the conversation manager and the
// tables that decide whether a comm may be spoken.
//
// Three parts: the handler set that SpaceSupport forwards its messages to, with the handler
// registry GetGcsHandler; the conversation manager, which turns GCS events into conversations
// and sends delayed controller messages; and the admission tables, which decide whether a comm
// of a category may be spoken and remember where one was. The code is in Gcs.cpp,
// GcsLines.cpp and GcsConversations.cpp; the line and conversation classes are private
// (GcsInternal.h).
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30).

#pragma once

// Conversations 1 (06ee2000), 2 (06ee6e60), 3 (06ee8880), 5 (06ee4cd0), 6..0x10 (06ee2c20),
// 0x11..0x18 (06ee55f0) and 0x19 (06ee7b00); see QueueConversation.

#include "Common/INIReader.h"    // Vector
#include "Server/Controller.h" // pub::Controller::Message
#include "Common/FixedString.h" // TString
#include "Server/Pub.h"         // DOCK_HOST_RESPONSE_NO_TERMINAL (CGcsDockGrantedEvent)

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
    // Slot 3, LAB_06ed67c0 (RET 4): whether the finished line of the COMM_COMPLETE message is
    // this line (listener, system, speaker and last text).
    virtual bool IsDone(pub::Controller::CommCompleteMessage const* done);
    // Slot 4, LAB_06ed69c0: the summed voice durations of the texts, 5.0 when one is unknown.
    // QueueConversation returns it for event type 7.
    virtual float GetDuration();

    // FUN_06ed6800 (fastcall, the name by value on the stack): push_back
    // GetNicknameId(Name.Data).
    void AddText(FixedString<0x40> name);

    // pub::SpaceObj::GetVoiceID of the speaker into m_VoiceID.
    void FetchSpeakerVoiceID() { pub::SpaceObj::GetVoiceID(m_Speaker, m_VoiceID); }
    void ClearTextIDs() { m_TextIDs.clear(); }
    void AddTextID(unsigned int textID) { m_TextIDs.push_back(textID); }

    unsigned int GetSpeaker() const { return m_Speaker; }
    void SetSpeaker(unsigned int value) { m_Speaker = value; }
    unsigned int GetVoiceID() const { return m_VoiceID; }
    void SetVoiceID(unsigned int value) { m_VoiceID = value; }
    void SetCostumeID(int value) { m_CostumeID = value; }
    void SetPermutationIDs(unsigned int value) { m_PermutationIDs = value; }
    void SetCaptionIDs(unsigned int value) { m_CaptionIDs = value; }

protected:
    unsigned int m_Speaker;               // +0x04
    unsigned int m_Listener;              // +0x08
    unsigned int m_VoiceID;               // +0x0c 0 = the speaker's (GetVoiceID)
    int m_CostumeID;                      // +0x10 0 = no costume (GetCostumeByID)
    std::vector<unsigned int> m_TextIDs;  // +0x18 (allocator byte +0x14)
    CSystemInfo* m_System;                // +0x24 null makes the line unplayable
    // +0x28: the IDS of the order the client plays the texts in (GcsPermutationIDs; the
    // client's HUDComm.cpp reads it as an order string). Passed as SendSpaceComm's m_PermutationIDs.
    // CanPlay needs it non-zero.
    unsigned int m_PermutationIDs;
    // +0x2c: the IDS of the comm's caption (the client's m_CaptionIDs; 0 here, the random
    // mission sets 0x32d7 "Mission Commission"). Passed as SendSpaceComm's m_CaptionIDs.
    unsigned int m_CaptionIDs;

    // The voice test of the combat line ctors: role 0x4000 for a ship (type & 0x7f0000),
    // 0x800 for anything else; without them System = null and false.
    bool HasCombatVoiceRoles();

    // The inline base part of every line ctor (e.g. 06ed9363): +0x0c / +0x10 / +0x28 / +0x2c
    // zero, no texts.
    CGcsLine(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);

    // The inline voice test of the line ctors (e.g. 06ed93a2): GetVoiceID(speaker) into
    // +0x0c; without voice properties (FUN_06fa6e50) or without every bit of Roles
    // (FUN_06fa6e30) System = null and false.
    bool HasVoiceRoles(unsigned int roles);
    // The inline text appends of the line ctors (FUN_06eb5770 / FUN_06f937c0).
    void PushText(char const* name);
    // The two stores that open a line of Count texts in every line ctor (e.g. 06edf862):
    // +0x28 = IDS_COMM_ORDER_<Count> (0x4a38 + Count), then room for Count texts.
    void BeginText(unsigned int count)
    {
        m_PermutationIDs = IDS_COMM_ORDER_1 - 1 + count;
        m_TextIDs.reserve(count);
    }
    // The one-name ctor body shared by the twelve lines whose listings differ only in the
    // vtable, the role mask and the name (06ee11c0, 06edc180, ...): HasVoiceRoles(Roles);
    // rand() / 32768 == 0; BeginText(1); the voice line of Name (copied to a TString64 first,
    // as these listings do) with "-" (DAT_06fb6064). The single-text ctors that pass the
    // literal straight to the name builder (e.g. CGcsLineAck, 06edf7a0) are written out.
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
    // Slot 3, FUN_06ed6560 (RET 4): the message's listener is the ship of one of the players,
    // and the speaker and last text match (the system is not compared).
    bool IsDone(pub::Controller::CommCompleteMessage const* done) override;
    // Slot 5, FUN_06ed65c0: new 0x40 copy.
    CGcsCloneableLine* Clone() override;

    void ClearPlayerIDs() { m_PlayerIDs.clear(); }
    void ReservePlayerIDs(size_t count) { m_PlayerIDs.reserve(count); }
    void AddPlayerID(unsigned int playerID) { m_PlayerIDs.push_back(playerID); }

private:
    std::vector<unsigned int> m_PlayerIDs;   // +0x34 (allocator byte +0x30)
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
    // FUN_06ee1f60 (RET 4): the first line that takes the COMM_COMPLETE message is deleted and
    // removed; the next one plays when it CanPlay, otherwise the conversation is finished.
    // False when no line took the message.
    virtual bool OnMessage(pub::Controller::CommCompleteMessage const* done);
    // LAB_06ed6da0: +0x14.
    virtual bool IsFinished();

    // Appends the line at the end of m_Lines.
    void AppendLine(CGcsLine* line) { m_Lines.insert(m_Lines.end(), 1, line); }

    std::vector<CGcsLine*> const& GetLines() const { return m_Lines; }

protected:
    std::vector<CGcsLine*> m_Lines;       // +0x08

private:
    bool m_Finished = false;             // +0x14

protected:
    // The conversation ctors' common step: a line that CanPlay is appended (FUN_06f937c0),
    // otherwise it is deleted through its vtable and false is returned (the caller then
    // clears its system, which makes IsValid false).
    bool AddLine(CGcsLine* line);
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

// Type 2 (0x20, vtable 06fbbd70): a waiting ship was granted a terminal (sent by FinishDocking;
// the defaults are its stores before the fields are set).
class CGcsDockGrantedEvent : public CGcsObjectEvent
{
public:
    // LAB_06ee9660.
    int GetType() const override;

    int m_DockIndex = -1;                  // +0x10
    // +0x14: the terminal's TerminalInfo::Value, or with index -1 GetDockTypeForClasses.
    unsigned int m_DockType = 0;
    int m_Response = DOCK_HOST_RESPONSE_NO_TERMINAL;                    // +0x18 DOCK_HOST_RESPONSE, 4 when sent
    // +0x1c: 1 when the grant comes out of the wait queue; TU25 then only says
    // "gcs_dockrequest_nowcleared" / JumpGateOpenAfterDelay.
    bool m_WaitedInQueue = false;
};

// Type 3 (0x18, vtable 06fbbc18): a ship leaves a terminal (LaunchQueuedShips, SpaceSupport
// msg 0x36). Retail sets every field.
class CGcsLaunchEvent : public CGcsObjectEvent
{
public:
    // LAB_06f5e540.
    int GetType() const override;

    int m_DockIndex = 0;                   // +0x10
    unsigned int m_TerminalType = 0;       // +0x14 TerminalInfo::Value
};

// Type 5 (vtable 06fb74bc = {LAB_06ee99a0}), built by CGcsHandlerSet for message 0x1f.
class CGcsPlayerObjectEvent : public CGcsEvent
{
public:
    int GetType() const override;

    CContentPlayerState* m_Player = nullptr;  // +0x08 the state of the hailing ship's player
    CContentSpaceObj* m_Object = nullptr;     // +0x0c the hailed object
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

// A delayed COMM_COMPLETE message ("line done", 0x18 bytes): the line, the time waited and the
// delay. FUN_06ee8c50 sends it as a CommCompleteMessage.
struct GcsDelayedMessage
{
    unsigned int systemID;              // +0x00
    unsigned int speaker;               // +0x04
    unsigned int listener;              // +0x08
    unsigned int lastTextID;            // +0x0c
    float elapsed;                      // +0x10 0 when queued
    float delay;                        // +0x14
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

    // FUN_06ee8bd0 (RET 4): while enabled, the first conversation whose OnMessage takes the
    // COMM_COMPLETE message is deleted once it is finished. SpaceSupport 06f5dc4b.
    void OnMessage(pub::Controller::CommCompleteMessage const* done);
    // FUN_06ee8c50 (RET 4): outside single player, every delayed message whose time is up
    // is sent (message 0xb to the SpaceSupport controller). SpaceSupport heartbeat 06f5d722.
    void Update(float deltaTime);
    // FUN_06ee8d70 (RET 4): starts the conversation of Event; 1.0 when one was queued (for
    // type 7 the first line's +0x10), 0.0 otherwise.
    float QueueConversation(CGcsEvent const* event);
    // FUN_06ee9140 (RET 4, caller TU61 06f8c56a): while enabled, a clone of Conversation
    // (slot 5) is started and queued when valid, deleted otherwise; true when queued.
    bool Add(CRmConversationBase* conversation);

    void AppendDelayedMessage(GcsDelayedMessage const& entry) { m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry); }

private:
    bool m_Enabled = true;                              // +0x04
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

private:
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

private:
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
