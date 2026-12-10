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
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"
#include "Server/Pub.h"

#include <list>
#include <map>
#include <vector>

struct CSystemInfo;
struct CContentPlayerState;
class CContentSpaceObj;
class CContentShipBase;
class CRmConversationBase;  // RandomMissionOffer.h

// ---------------------------------------------------------------------------------------
// Voice line names.
// ---------------------------------------------------------------------------------------

// vsprintf into a 64-byte local (unbounded, as in the original), then the FixedString
// copy clamped to 63 characters.
void FormatTString64(FixedString<0x40>* out, char const* format, ...);

// Pick a voice line "<name>_NN<suffix>" of voiceID. The index is
// floor(n - cos(rand() * 2^-15 * pi/2) * (n - 1) + 0.5) for the voice's permutation count n
// of GetNicknameID(name). 0 on success; -2 (no voice) / -3 (n <= 0) empty *out.
int __cdecl PickVoiceLine(char const* name, char const* suffix, unsigned int voiceID,
                          FixedString<0x40>* out);

// The PickVoiceLine name "<name>_NN<suffix>" of voiceID, empty when the voice or the name's
// permutations are missing.
FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        unsigned int voiceID);

// The FixedString copy of str (null -> empty, clamped to 63 characters).
FixedString<0x40> MakeTString64(char const* str);

// *out = the msg_id_prefix of the base (FindContentBaseInfo, then GetMsgIDPrefix), 0; -4
// without the base (out untouched).
int __cdecl GetBaseMsgIDPrefix(unsigned int baseID, FixedString<0x40>* out);
// The same for the faction (GetFactionProps).
int __cdecl GetFactionMsgIDPrefix(unsigned int factionID, FixedString<0x40>* out);

// MakeObjectReferenceName's kind.
enum GcsObjectReference
{
    GCS_OBJECT_REFERENCE_BUSINESS = 0,         // the ship's line of business (trader / patrol)
    GCS_OBJECT_REFERENCE_FORMATION_DESIG = 1,   // its formation designation
    GCS_OBJECT_REFERENCE_NUMBER = 2,           // its number
    GCS_OBJECT_REFERENCE_ROLLED_NUMBER = 3      // its number with a dash
};

// The voice line naming object (a ship of the system) by kind: the ship's line of business
// for a dock hail ("gcs_dhail_mbid_trader(s)" / "patrol(lers)" + "_leg" / "_ill"), its
// formation designation, its number (suffix appended when given) or its number with a dash.
// Empty for anything else.
FixedString<0x40> __cdecl MakeObjectReferenceName(int kind, CContentSpaceObj* object,
                                              char const* suffix);
// The msg_id_prefix of the place spaceObjID stands for -- its docking target's base, or for
// a jump gate / hole the target system -- followed by "-"; empty when it is neither.
FixedString<0x40> __cdecl MakeObjectLocationName(unsigned int spaceObjID);
// The ship's formation group has more than one member.
bool __cdecl HasFormationWingmen(CContentSpaceObj* ship);
// One "gcs_misc_number_<digit>" name per decimal digit of number,
// most significant first (each digit is inserted at the front); the last digit gets suffix
// appended (when non-null). 0 appends "gcs_misc_number_0<suffix>"; a negative number adds
// nothing. out gets room for three first.
void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out);
// The voice line (with "-") of a flee reason: FLEE_REASON_TOUGH
// "gcs_combat_fleereason_tough", FLEE_REASON_DAMAGED "..._damaged", FLEE_REASON_NO_WEAPONS
// "..._noweapons", any other "..._other".
FixedString<0x40> __cdecl MakeFleeReasonName(int reason, unsigned int voiceID);
// object's space object id is a multiple of 5 (unsigned). The combat conversation lets
// formation leaders with such ids give orders.
bool __cdecl IsSpaceObjIDMultipleOf5(CContentSpaceObj* object);
// "gcs_dockrequest_todock%s" (TERM_BERTH), "..._tomoor%s" (TERM_MOOR_SMALL / _MEDIUM /
// _LARGE), "..._toland%s" (TERM_RING) formatted with suffix; empty for any other type.
FixedString<0x40> __cdecl MakeDockApproachName(unsigned int dockType, char const* suffix);

// ---------------------------------------------------------------------------------------
// Conversation lines and conversations.
// ---------------------------------------------------------------------------------------

// The voice roles a line needs (CGcsLine::HasVoiceRoles), the supports_roles bits of
// voice_properties.ini (VoiceProperties::Flags, LoadVoiceProperties).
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

// CGcsLine::PermutationIDs values: resources.dll 19000 reads "Comm STRIDS begin here.  These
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

// One line of a conversation: speaker, listener and the texts it speaks. Every line class
// derives from it with its own ctor; the base is never created on its own.
class CGcsLine
{
public:
    // The text ids are freed.
    virtual ~CGcsLine();
    // PermutationIDs set, a system, the speaker found in it (FindShipOrSolar)
    // and at least one text. CGcsConversation::OnMessage and the conversation ctors read it.
    virtual bool CanPlay();
    // Sends the comm (SendSpaceComm); outside single player the
    // conversation manager also gets the delayed "line done" message (COMM_COMPLETE).
    virtual void Play();
    // Whether the finished line of the COMM_COMPLETE message is
    // this line (listener, system, speaker and last text).
    virtual bool IsDone(pub::Controller::CommCompleteMessage const* done);
    // The summed voice durations of the texts, 5.0 when one is unknown.
    // QueueConversation returns it for event type 7.
    virtual float GetDuration();

    // push_back GetNicknameID(name.Data).
    void AddText(FixedString<0x40> name);

    // pub::SpaceObj::GetVoiceID of the speaker into VoiceID.
    void FetchSpeakerVoiceID() { pub::SpaceObj::GetVoiceID(Speaker, VoiceID); }


    unsigned int Speaker;
    unsigned int Listener;
    unsigned int VoiceID;               // 0 = the speaker's (GetVoiceID)
    int CostumeID;                      // 0 = no costume (GetCostumeByID)
    std::vector<unsigned int> TextIDs;
    CSystemInfo* System;                // null makes the line unplayable
    // The IDS of the order the client plays the texts in (GcsPermutationIDs; the
    // client's HUDComm.cpp reads it as an order string). Passed as SendSpaceComm's PermutationIDs.
    // CanPlay needs it non-zero.
    unsigned int PermutationIDs;
    // The IDS of the comm's caption (the client's CaptionIDs; 0 here, the random
    // mission sets 0x32d7 "Mission Commission"). Passed as SendSpaceComm's CaptionIDs.
    unsigned int CaptionIDs;

protected:
    // The voice test of the combat line ctors: VOICE_ROLE_COMBAT_LEV_1 for a ship,
    // VOICE_ROLE_COMBAT_DOCK for anything else; without them System = null and false.
    bool HasCombatVoiceRoles();

    // The base part of every line ctor: VoiceID, CostumeID, PermutationIDs and CaptionIDs
    // zero, no texts.
    CGcsLine(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);

    // The voice test of the line ctors: GetVoiceID(speaker) into VoiceID; without voice
    // properties or without every bit of roles, System = null and false.
    bool HasVoiceRoles(unsigned int roles);
    // Appends the text id of name.
    void PushText(char const* name);
    // Opens a line of count texts: PermutationIDs = IDS_COMM_ORDER_<count>, then room for
    // count texts.
    void BeginText(unsigned int count)
    {
        PermutationIDs = IDS_COMM_ORDER_1 - 1 + count;
        TextIDs.reserve(count);
    }
    // The one-name ctor body shared by the lines that differ only in the role mask and the
    // name: HasVoiceRoles(roles); rand() / 32768 == 0; BeginText(1); the voice line of name
    // (copied to a FixedString first, as in the original) with "-". The single-text ctors
    // that pass the literal straight to the name builder (e.g. CGcsLineAck) are written out.
    void BuildSingleVoiceLine(unsigned int roles, char const* name);
};

// A line that can make a heap copy of itself; the base of CGcsPlayerListLine and of the
// random mission lines.
class CGcsCloneableLine : public CGcsLine
{
public:
    // A heap copy of the line.
    virtual CGcsCloneableLine* Clone() = 0;

protected:
    using CGcsLine::CGcsLine;
};

// A line spoken to a list of players: every player with a ship gets the comm in its own
// system. The random mission conversations build it (their line class derives from it).
class CGcsPlayerListLine : public CGcsCloneableLine
{
public:
    // No speaker / listener, the system, no players.
    explicit CGcsPlayerListLine(CSystemInfo* inSystem);

    // The first player with a ship decides; a speaker that is set but not alive refuses,
    // otherwise playable when there are texts.
    bool CanPlay() override;
    // The comm to every player's ship in the player's system; outside
    // single player the delayed "line done" message 0xb for the last such player.
    void Play() override;
    // The message's listener is the ship of one of the players,
    // and the speaker and last text match (the system is not compared).
    bool IsDone(pub::Controller::CommCompleteMessage const* done) override;
    // A heap copy.
    CGcsCloneableLine* Clone() override;

    void ClearPlayerIDs() { m_PlayerIDs.clear(); }
    void ReservePlayerIDs(size_t count) { m_PlayerIDs.reserve(count); }
    void AddPlayerID(unsigned int playerID) { m_PlayerIDs.push_back(playerID); }

private:
    std::vector<unsigned int> m_PlayerIDs;
};

// Base conversation: the lines it plays in order and its finished flag. The random mission
// conversations derive from it too.
class CGcsConversation
{
public:
    CGcsConversation() = default;
    // Every line is deleted, front first.
    virtual ~CGcsConversation();
    // Plays the first line, nothing without lines.
    virtual void Start();
    // Whether the conversation can take place (e.g. its system is set).
    virtual bool IsValid() = 0;
    // The first line that takes the COMM_COMPLETE message is deleted and
    // removed; the next one plays when it CanPlay, otherwise the conversation is finished.
    // False when no line took the message.
    virtual bool OnMessage(pub::Controller::CommCompleteMessage const* done);
    virtual bool IsFinished();

    // Appends the line at the end of m_Lines.
    void AppendLine(CGcsLine* line) { m_Lines.insert(m_Lines.end(), 1, line); }

    std::vector<CGcsLine*> const& GetLines() const { return m_Lines; }

protected:
    std::vector<CGcsLine*> m_Lines;

private:
    bool m_Finished = false;

protected:
    // The conversation ctors' common step: a line that CanPlay is appended,
    // otherwise it is deleted and false is returned (the caller then
    // clears its system, which makes IsValid false).
    bool AddLine(CGcsLine* line);
};

// ---------------------------------------------------------------------------------------
// Events handed to the conversation manager. Every event class returns its type from
// GetType.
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
// build. QueueConversation builds nothing for GCS_EVENT_UNUSED_4.
enum GcsEventType
{
    GCS_EVENT_DOCK_HAIL = 1,            // dock hail handler: a touched phantom's solar hails
    GCS_EVENT_DOCK_GRANTED = 2,         // CGcsDockConversation
    GCS_EVENT_LAUNCH = 3,               // CGcsLaunchConversation
    GCS_EVENT_UNUSED_4 = 4,
    GCS_EVENT_PLAYER_HAIL = 5,          // HAIL, CGcsPlayerHailConversation
    GCS_EVENT_DAMAGED = 6,              // OBJECT_DAMAGED: inflicting / taking damage
    GCS_EVENT_KILLED = 7,               // DEATH_FUSE_LIT / OBJECT_DESTROYED: brag, scream
    GCS_EVENT_IN_SIGHTS = 8,            // SHIP_IN_SIGHTS
    GCS_EVENT_ENGAGE = 9,               // COMBAT_STATE CSN_ENGAGE
    GCS_EVENT_COMBAT_OVER = 0xa,        // COMBAT_STATE 3 / CSN_COMBAT_OVER: all clear
    GCS_EVENT_NO_ENGAGE = 0xb,          // COMBAT_STATE 1 / CSN_NO_ENGAGE
    GCS_EVENT_HELP = 0xc,               // NPC_TURNED_HOSTILE: offer / ask for help
    GCS_EVENT_DRIFT = 0xd,              // COMBAT_DRIFT
    GCS_EVENT_FLEE = 0xe,               // FLEE_REQUEST
    GCS_EVENT_FRIENDLY_FIRE = 0xf,      // DAMAGE_REPUTATION
    GCS_EVENT_LEADER_CHANGED = 0x10,    // FORMATION_LEADER_CHANGED: taking the lead
    GCS_EVENT_SCAN_ANNOUNCE = 0x11,     // the patrol_path guide's scan worker steps below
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

    CSystemInfo* System = nullptr;
};

// GCS_EVENT_DOCK_HAIL..GCS_EVENT_LAUNCH: two space objects, the speaker and the listener
// (IsGcsCommAllowed and RecordGcsComm take them in this order).
class CGcsObjectEvent : public CGcsEvent
{
public:
    unsigned int Speaker = 0;
    unsigned int Listener = 0;
};

// GCS_EVENT_DOCK_HAIL, built by the dock hail handler: the solar of the touched phantom
// speaks to the ship.
class CGcsDockHailEvent : public CGcsObjectEvent
{
public:
    int GetType() const override;
};

// GCS_EVENT_DOCK_GRANTED: a waiting ship was granted a terminal (sent by FinishDocking; the
// defaults are its stores before the fields are set).
class CGcsDockGrantedEvent : public CGcsObjectEvent
{
public:
    int GetType() const override;

    int DockIndex = -1;
    // The terminal's TerminalInfo::Value, or with index -1 GetDockTypeForClasses.
    unsigned int DockType = 0;
    // DockHostResponse; DOCK_HOST_RESPONSE_PROCEED when sent.
    int Response = DOCK_HOST_RESPONSE_NO_TERMINAL;
    // True when the grant comes out of the wait queue; the conversation then only says
    // "gcs_dockrequest_nowcleared" / CGcsLineJumpGateOpenAfterDelay.
    bool WaitedInQueue = false;
};

// GCS_EVENT_LAUNCH: a ship leaves a terminal (sent by LaunchQueuedShips). The sender sets
// every field.
class CGcsLaunchEvent : public CGcsObjectEvent
{
public:
    int GetType() const override;

    int DockIndex = 0;
    unsigned int TerminalType = 0;       // TerminalInfo::Value
};

// GCS_EVENT_PLAYER_HAIL, built by CGcsHandlerSet for the HAIL message.
class CGcsPlayerObjectEvent : public CGcsEvent
{
public:
    int GetType() const override;

    CContentPlayerState* Player = nullptr;  // the state of the hailing ship's player
    CContentSpaceObj* Object = nullptr;     // the hailed object
};

// GCS_EVENT_DAMAGED..GCS_EVENT_LEADER_CHANGED, built on the stack by CGcsCombatHandler for
// the combat messages; GetType returns Type. The four derived classes add one value.
class CGcsCombatEvent : public CGcsEvent
{
public:
    int GetType() const override;

    unsigned int ObjectA = 0;           // e.g. the attacker / the ship
    unsigned int ObjectB = 0;           // e.g. the victim / the target
    int Type = 0;
};

// GCS_EVENT_DAMAGED: the victim's relative health.
class CGcsCombatDamageEvent : public CGcsCombatEvent
{
public:
    float Health = 0.0f;
};

// GCS_EVENT_COMBAT_OVER: the COMBAT_STATE message's state (3 or CSN_COMBAT_OVER).
class CGcsCombatOverEvent : public CGcsCombatEvent
{
public:
    int Reason = 0;
};

// GCS_EVENT_NO_ENGAGE: the COMBAT_STATE message's state (1, or CSN_NO_ENGAGE = too tough).
class CGcsCombatNoEngageEvent : public CGcsCombatEvent
{
public:
    int Reason = 0;
};

// GCS_EVENT_FLEE: the FLEE_REQUEST message's flee reason.
class CGcsCombatFleeEvent : public CGcsCombatEvent
{
public:
    int Reason = 0;
};

// GCS_EVENT_SCAN_ANNOUNCE..GCS_EVENT_SCAN_LOOT_TAKEN, built by the patrol_path guide's scan
// worker for its steps; GetType returns Type.
class CGcsScanEvent : public CGcsEvent
{
public:
    int GetType() const override;

    int Type = 0;
    unsigned int Speaker = 0;           // the patrol ship
    unsigned int Listener = 0;          // the scanned ship
    unsigned int LootTakerID = 0;       // GCS_EVENT_SCAN_LOOT_TAKEN: the ship that took the loot
    unsigned int CargoGoodID = 0;       // GCS_EVENT_SCAN_CONTRABAND: the scanned good
    unsigned int ScanResponse = 0;      // 1; GCS_EVENT_SCAN_RESPONSE: GetScanResponse (1 / 2)
};

// GCS_EVENT_FIDGET, built on the stack by CGcsFidgetHandler.
class CGcsFidgetEvent : public CGcsEvent
{
public:
    int GetType() const override;

    CContentSpaceObj* Ship = nullptr;   // the chattering NPC (a formation leader)
    int Kind = 0;                       // GcsFidgetKind
};

// ---------------------------------------------------------------------------------------
// Conversation manager.
// ---------------------------------------------------------------------------------------

// A delayed COMM_COMPLETE message ("line done"): the line, the time waited and the delay.
// Update sends it as a CommCompleteMessage.
struct GcsDelayedMessage
{
    unsigned int SystemID;
    unsigned int Speaker;
    unsigned int Listener;
    unsigned int LastTextID;
    float Elapsed;                      // 0 when queued
    float Delay;
};

// The empty base of CGcsConversationManager. Its ctor sets g_GcsConversationManager to the
// derived object before any member is built; its dtor clears it after the members are gone.
class CGcsConversationManagerInstance
{
public:
    CGcsConversationManagerInstance();
    ~CGcsConversationManagerInstance();
};

class CGcsConversationManager : public CGcsConversationManagerInstance
{
public:
    // The base (g_GcsConversationManager = this), then enabled and empty.
    CGcsConversationManager();
    // Every conversation deleted, then the members, then the base (g_GcsConversationManager
    // cleared). Not virtual: the object is only destroyed directly.
    ~CGcsConversationManager();

    // {*a, *b, *c, *d, 0, *delay} appended to the delayed
    // messages. Callers in other modules reach it through the vtable.
    virtual void QueueMessage(unsigned int const* a, unsigned int const* b,
                              unsigned int const* c, unsigned int const* d,
                              float const* delay);

    // While enabled, the first conversation whose OnMessage takes the COMM_COMPLETE message
    // is deleted once it is finished. SpaceSupport calls it.
    void OnMessage(pub::Controller::CommCompleteMessage const* done);
    // Outside single player, every delayed message whose time is up is sent (COMM_COMPLETE
    // to the SpaceSupport controller). Called from the SpaceSupport heartbeat.
    void Update(float deltaTime);
    // Starts the conversation of event; 1.0 when one was queued (for GCS_EVENT_KILLED the
    // first line's GetDuration), 0.0 otherwise.
    float QueueConversation(CGcsEvent const* event);
    // While enabled, a clone of conversation is started and queued when valid, deleted
    // otherwise; true when queued.
    bool Add(CRmConversationBase* conversation);

    void AppendDelayedMessage(GcsDelayedMessage const& entry) { m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry); }

private:
    bool m_Enabled = true;
    std::list<CGcsConversation*> m_Conversations;
    std::vector<GcsDelayedMessage> m_DelayedMessages;
};

extern CGcsConversationManager g_GcsConversations;
// The live manager (set by its ctor, cleared by its dtor).
extern CGcsConversationManager* g_GcsConversationManager;

// ---------------------------------------------------------------------------------------
// Handlers.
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
    virtual ~CGcsHandler() = default;
    // A SpaceSupport message.
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms) = 0;
    virtual int GetType() const = 0;
};

// GCS_HANDLER_DOCK_HAIL: a 2500 m phantom around every dockable solar with voice data; a ship
// touching one is hailed by the solar (GCS_EVENT_DOCK_HAIL) unless the pair is in the
// recent-hail list.
class CGcsDockHailHandler : public CGcsHandler
{
public:
    CGcsDockHailHandler() = default;
    // OnSystemUnloaded for every system, then the members.
    ~CGcsDockHailHandler() override;
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    int GetType() const override;

    // {*phantom, *ship} appended to the recent hails; a SpaceSupport timer removes the oldest
    // after delay seconds. Phantom 0 matches every phantom.
    void SuppressHail(unsigned int const* ship, void* const* phantom, int delay);

    // SYSTEM_LOADED, *systemID loaded.
    void OnSystemLoaded(unsigned int const* systemID);
    // SYSTEM_UNLOADED and the dtor; *systemID 0 = every system.
    void OnSystemUnloaded(unsigned int const* systemID);

private:
    // System -> phantom -> solar.
    std::map<unsigned int, std::map<void*, unsigned int>> m_Phantoms;
    // Recent hails {phantom (0 = any), ship}.
    std::list<std::pair<void*, unsigned int>> m_RecentHails;
};

// GCS_HANDLER_COMBAT: the combat chatter.
class CGcsCombatHandler : public CGcsHandler
{
public:
    // The combat messages (OBJECT_DAMAGED, DEATH_FUSE_LIT / OBJECT_DESTROYED, COMBAT_STATE,
    // COMBAT_DRIFT, NPC_TURNED_HOSTILE, FLEE_REQUEST, DAMAGE_REPUTATION,
    // FORMATION_LEADER_CHANGED, SHIP_IN_SIGHTS) become combat events once IsGcsCommAllowed
    // passes; each is recorded and queued. DEATH_FUSE_LIT gets the queued conversation's
    // result as its Lifetime.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    int GetType() const override;
};

// 2500^2, the squared range of the fidget chatter.
extern float g_GcsFidgetRangeSquared;

// GCS_HANDLER_FIDGET: the fidget chatter of NPCs near players.
class CGcsFidgetHandler : public CGcsHandler
{
public:
    // On HEARTBEAT every player not yet handled this
    // tick may (rand) get a chattering formation leader within 2500 m (GCS_EVENT_FIDGET);
    // the players near that leader count as handled.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    int GetType() const override;
};

// The handler of *type, created on first use (GcsHandlerType); null for any other type.
// The map does not own the handlers.
CGcsHandler* __cdecl GetGcsHandler(int const* type);

// The handler set SpaceSupport forwards its messages to.
class CGcsHandlerSet
{
public:
    CGcsHandlerSet() = default;
    // Every handler deleted, front first. Not virtual: the object is only destroyed
    // directly.
    ~CGcsHandlerSet();
    // HAIL starts a GCS_EVENT_PLAYER_HAIL conversation; every other message goes to each
    // handler in order.
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms);

    // GetGcsHandler(type) appended (no null test). SpaceSupport adds the three handler
    // types.
    void AddHandler(int const* type);

private:
    std::vector<CGcsHandler*> m_Handlers;
};

extern CGcsHandlerSet g_GcsHandlers;

// ---------------------------------------------------------------------------------------
// Admission (the gcs_clamp flag lives in Content.cpp).
// ---------------------------------------------------------------------------------------

// A spoken comm as RecordGcsComm remembers it.
struct GcsRecentComm
{
    CSystemInfo* System;
    float Time;                         // the game time
    Vector Position;                    // GetLocation of the speaker (else listener)
    unsigned int Speaker;
    unsigned int Listener;
    // The original has an int here that RecordGcsComm sets to -1; nothing reads it.
};

// Sets the interval of a category without its own.
void __cdecl SetGcsDefaultInterval(double interval);
// The minimum interval of category (an existing entry wins).
void __cdecl SetGcsCategoryInterval(int category, float interval);
// The chance of category (an existing entry wins).
void __cdecl SetGcsCategoryChance(int category, float chance);
// Opens category to speakers that are not SpacePop ships.
void __cdecl EnableGcsSpeakerCategory(int category);
// The same for listeners.
void __cdecl EnableGcsListenerCategory(int category);

// Whether a comm of category between speaker and listener may be
// spoken now.
bool __cdecl IsGcsCommAllowed(int category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener);
// Remembers a spoken comm (at most 10 per category, newest first).
void __cdecl RecordGcsComm(int category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener);
