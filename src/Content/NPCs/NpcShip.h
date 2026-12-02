// The NPC ship: every ship Content creates for a mission, an encounter or the population.
//
// It is the TU50 ship base plus a pub::AI::ContentCallback at +0x174 (the AI reports tether /
// lead / flee / combat events there), an optional TU37 guide at +0x178 and its own copy of the
// pilot personality. Also here: TU53's NPC ship event list DAT_06fd1bd8. It lives in
// SpaceSupport's range, but the NPC ship is its only element type; SpaceSupport routes its
// messages into it. Retail class sizes: parameters 0x504 (ctor FUN_06f33500), ship 0x5b0. No
// RTTI in Content; the class names are the port's.
//
// Retail: Content.dll, TU43.

#pragma once

#include "NPCs/ShipBase.h"
#include "Guides/Guides.h"             // GuideDescHandle (the +0xfc member)
#include "Common/FLIDMaker.h"          // ID_String
#include "Common/PubAI.h"         // pub::AI::ContentCallback, pub::AI::Personality
#include "Common/Reputation.h"  // Costume
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::CargoDesc

#include <list>
#include <vector>

class CContentGuide;            // Guides.h (TU37 guide, vtable base 06fb8240)
struct CGuideDesc;              // Guides.h (TU37 guide description, vtable 06fb8224)
class CGuideDescBase;           // Guides.h (head of CGuideDesc and of the [MetaBehavior] objects)
struct NpcShipArch;            // NpcArchetypes.h (TU42)
struct CContentPlayerState;     // ContentPlayerState.h
class CContentNpcShip;

// CContentNpcShipParams::CreationType / CContentNpcShip::m_CreationKind: what created the ship
// (get_creation_type maps it to the ContentCallback enum).
enum NpcCreationKind
{
    NPC_CREATION_MISSION = 0,         // a mission script ship (CMissionObject spawn)
    NPC_CREATION_RANDOM_MISSION = 1,   // a random mission ship (the vignette machine)
    NPC_CREATION_ENCOUNTER = 2        // the parameter block's default
};

// Parameter block of an NPC ship (0x504). The default ctor FUN_06f33500 builds the TU50
// block (see CContentShipParams), then the members below with their ctor values.
struct CContentNpcShipParams : public CContentShipParams
{
    unsigned char m_ExcludeFromShipCount = 0;             // +0x78 -> ship +0x5a8
    unsigned int m_Loadout = 0;                            // +0x7c ShipInfo::loadoutID; arch +8
    std::vector<pub::SpaceObj::CargoDesc> m_Cargo;         // +0x80 copied into ShipInfo::Cargo
    Matrix m_Orientation;                                  // +0x90 identity
    Vector m_Position;                                     // +0xb4 0
    int m_StateGraph = -1;                                 // +0xc0 arch +0x10; -1 -> "NOTHING"
    // +0xc4: the ctor zeroes the four parts and the count only; the accessories are copied
    // up to AccessoryCount. Filled by FUN_06f34a80 (FactionProps).
    Costume m_CommCostume;
    unsigned int m_Voice = 0;                              // +0xf8 ShipInfo::VoiceId
    // +0xfc: one reference held (AddRef FUN_06f21fd0, Release FUN_06f28e10). Any guide
    // description: an CGuideDesc from the encounter / random mission code, or a [MetaBehavior]
    // object from the mission ship spawn (TU38); the ship ctor hands it to CreateGuide.
    GuideDescHandle m_GuideDesc;
    IDString m_Pilot;                                     // +0x100 cleared
    float m_Longevity = -1.0f;                             // +0x104 DAT_06fb956c -> ship +0x1bc
    float m_InitialLifeTime = 24.0f;                       // +0x108 -> ship +0x1c8
    float Field_0x10c = 500.0f;                          // +0x10c 500 (ctor FUN_06f33500), copied; ship ctor
                                                         // FUN_06f336a0 moves it to ship +0x1c0, never read
    int m_DockIndex = -1;                                // +0x110 TODO: no reader in TU43
    // +0x114: an object id; when set, the guide starts only if the object's type has a bit
    // of 0xc40.
    unsigned int m_GuideTargetID = 0;
    std::list<unsigned int> m_LabelIDs;                 // +0x118 -> ship +0x17c
    pub::AI::Personality m_Personality;                    // +0x124
    unsigned int m_CreationType = NPC_CREATION_ENCOUNTER;                       // +0x4fc -> ship +0x1b4
    int m_Level = 0;                                       // +0x500 arch +0x24; ShipInfo +0xbc

    // FUN_06f33500.
    CContentNpcShipParams();
    // Copy, inlined in TU58 FUN_06f732e0: the TU50 block (FUN_06f73680), then every member.
    CContentNpcShipParams(CContentNpcShipParams const& other);
    CContentNpcShipParams& operator=(CContentNpcShipParams const&) = delete;
    // FUN_06ef4bb0; the TU50 block dtor (FUN_06ef4ab0 body) is inlined.
    ~CContentNpcShipParams();
};

// FUN_06f348f0 (cdecl): fill Params from an npcships.ini arch (null: nothing). Pilot
// overrides the arch pilot and Job selects a JobBlock (both optional).
void __cdecl ApplyNpcShipArch(CContentNpcShipParams* params, NpcShipArch const* arch,
                              IDString* pilot, IDString const* job);
// FUN_06f34a40 (cdecl): the arch *ArchId of g_NpcShipArchs through ApplyNpcShipArch; true
// when the arch exists.
bool __cdecl ApplyNpcShipArchByID(CContentNpcShipParams* params, unsigned int const* archID,
                                  IDString* pilot, IDString const* job);
// FUN_06f34a80 (cdecl): costume and voice of FactionId's faction properties (TU48).
// Gender goes to the costume pick as is and to the voice pick as (Gender != 1) + 1.
// Gender is a costume skeleton gender: FUN_06f4f430 matches it against
// pub::GF::GetCostumeSkeletonGender, and 1 is male (FUN_06f51520 takes the male first names).
bool __cdecl ApplyNpcShipFaction(unsigned int factionID, int gender, CContentNpcShipParams* params);

// Retail vtables: primary 06fb95a0 {sdd 06f33d00, 06ea1460, 06f33cf0, 06f57c30, 06f57c40,
// 06f33e70, 06f341f0}; DirectiveCallback at +0x118 06fb959c {06f33f90}; ContentCallback at
// +0x174 06fb9574 {06f34240, 06f34250, 06f34400, 06f34000, 06f34ce0, 06fa8f2a (Common's
// information_request), 06f34ad0, 06f34090, 06f34050, 06f34cb0}.
class CContentNpcShip : public CContentShipBase, public pub::AI::CContentCallback
{
public:
    // FUN_06f336a0.
    explicit CContentNpcShip(CContentNpcShipParams const* params);
    // FUN_06f34680 (called by the deleting dtor 06f33d00).
    ~CContentNpcShip() override;

    // Slot 1, 06ea1460.
    bool IsNpcShip() override;
    // Slot 5, 06f33e70.
    virtual pub::AI::Personality* GetPersonality();
    // Slot 6, 06f341f0: up to MaxCount scan_for_cargo archetypes of the faction properties
    // into Out; returns the count.
    virtual int GetScanForCargo(unsigned int* out, int maxCount);

    // DirectiveCallback slot 0, 06f33f90.
    void OnDirectiveComplete(int completedBehavior, int directiveResult) override;

    // ContentCallback. follow_event (06f34240) and information_request (the Common import
    // 06fa8f2a) keep the inline bodies of common_pubai.h.
    void TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status,
                             Vector const& position) override;                 // 06f34250
    void LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress,
                           float value, Vector const& position) override;      // 06f34400
    void ShipInSightsEvent(Uint objectID) override;                         // 06f34000
    bool RequestFleeDestination(Uint objectID, FleeReason reason, FleeDestinationType& outType,
                                  Vector& outPosition, Uint& outParam,
                                  float& outFloat) override;                   // 06f34ce0
    void ScanStateChange(bool scanning) override;                           // 06f34ad0
    void CombatStateNotification(CSNType type, Uint param1, Uint param2) override; // 06f34090
    void CombatDriftEvent() override;                                        // 06f34050
    CreationType GetCreationType() override;                                 // 06f34cb0

    // FUN_06f33e80: owned by the SpacePop controller (ControllerId == DAT_06fd0e64).
    bool IsSpacePopShip() const;
    // FUN_06f33ea0: flee to a position.
    void SetFleePosition(Vector const* position, float const* distance);
    // FUN_06f33ee0: flee from / to an object.
    void SetFleeObject(unsigned int const* objectID, float const* distance, bool dock);
    // FUN_06f33f20; only caller the GCS player hail conversation.
    void SetLastHailPlayer(CContentPlayerState* player);
    // FUN_06f33f40: no flee destination.
    void ClearFlee();
    // FUN_06f33fd0: when set, the event list stops this ship's timer (FUN_06f68600). While
    // set the tether / lead callbacks do nothing.
    void SetCommMuted(bool value);
    // FUN_06f33ff0.
    bool IsCommMuted() const;
    // FUN_06f34100: a comm line of this ship ended (SpaceSupport msg 0xb via the event list).
    void OnCommLineDone();
    // FUN_06f34800: move the ship to System (null: out of every system) at Position /
    // Orientation (either may be null).
    void Relocate(CSystemInfo* newSystem, Vector const* position, Matrix const* orientation);
    // FUN_06f34af0: replace the guide by one built from Desc.
    void SetGuideFromDesc(CGuideDescBase* desc, bool start);
    // FUN_06f34b70: replace the guide (null: cancel and drop it).
    void SetGuide(CContentGuide* newGuide, bool start, bool reset);
    // FUN_06f34c30: forward an event to the guide's HandleEvent (slot 7); drop the guide when
    // it is done.
    void ForwardToGuide(pub::Controller::Message msgID, void const* parms);
    // FUN_06f34c80: the guide's type, 0 without a guide.
    int GetGuideType() const;
    // FUN_06f34ca0.
    CContentGuide* GetGuide() const;

    // +0x178: ref-holding; the dtor's unwind map (FuncInfo 06fc3b8c) releases it after
    // LabelIds and before the TU50 base.
    ContentGuideHandle m_Guide;
    std::list<unsigned int> m_LabelIDs;           // +0x17c params +0x118. TODO: meaning
    // +0x188 flee destination kind read by request_flee_destination: 0 ask the guide,
    // 1 position (+0x190), 2 / 3 object (+0x19c).
    enum FleeState
    {
        FLEE_STATE_GUIDE = 0,
        FLEE_STATE_POSITION = 1,
        FLEE_STATE_OBJECT = 2,        // SetFleeObject without bDock: answers FLEE_DEST_OBJECT
        FLEE_STATE_DOCK = 3           // SetFleeObject with bDock: answers FLEE_DEST_DOCK
    };
    int m_FleeState = FLEE_STATE_GUIDE;
    float m_FleeDistance = 0.0f;                     // +0x18c returned as OutFloat
    Vector m_FleePosition;                           // +0x190
    unsigned int m_FleeObjectID = 0;                 // +0x19c
    // +0x1a0: the player that hailed this ship last (GCS type 5 compares it with the hailing
    // player state); +0x1a8 the game time of that hail.
    CContentPlayerState* m_LastHailPlayer = nullptr;
    double m_LastHailTime = -1.0;
    bool m_CommMuted = false;                      // +0x1b1 see SetCommMuted
    // +0x1b4 params +0x4fc, mapped by get_creation_type (the name CreationType is taken by
    // ContentCallback's enum).
    unsigned int m_CreationKind;
    // +0x1b8: 5 from the ctor and from the event list's timer; each finished comm line
    // counts it down, at 0 the owning controller gets message 0x1006.
    int m_CommLinesLeft = 5;
    // +0x1bc params +0x104: the life m_LifeTime is refilled to while a player is near or the
    // ship flies in a formation; -1 = never expires (CSystemInfo::UpdateNpcShipLives).
    float m_Longevity;
    // +0x1c0: params +0x10c (ctor FUN_06f336a0); no reader in the Ghidra C export.
    float Field_0x1c0;
    unsigned int m_Loadout;                          // +0x1c4 params +0x7c
    // +0x1c8 params +0x108: the remaining life; run down by UpdateNpcShipLives at
    // GetNpcShipLifeRate, the ship is destroyed when it drops below 0.
    float m_LifeTime;
    IDString m_PilotID;                             // +0x1cc cleared. TODO: writer
    pub::AI::Personality m_Personality;              // +0x1d0
    // +0x5a8 params +0x78: when set, CountNpcShipsNear (FUN_06f67440, the encounter density
    // count) skips the ship. Only the params ctor writes it in the port (0).
    unsigned char m_ExcludeFromShipCount;
    // +0x5ac cleared by the ctor; the only writer is EncounterParameters::Spawn: the
    // [EncounterParameters] nickname id of the encounter that spawned the ship. Content has
    // no reader.
    IDString m_EncounterParamsID;
};

// ---------------------------------------------------------------------------------------
// TU53 NPC ship event list (DAT_06fd1bd8; ctor FUN_06f5ca60 from the _initterm thunk
// LAB_06f5ca20, dtor FUN_06f15350 from the atexit thunk FUN_06f5ca40). One record per NPC
// ship with a pending timer / lead / tether report; the timers are SpaceSupport's
// (DAT_06fd1c74), so SpaceSupport hands its timer and comm messages to HandleMessage.
// ---------------------------------------------------------------------------------------

// NpcShipEvent::Kind: what the timer reports.
enum NpcShipEventKind
{
    NPC_SHIP_EVENT_UNMUTE_COMM = 0,
    NPC_SHIP_EVENT_LEAD = 1,
    NPC_SHIP_EVENT_FOLLOW = 2,
    NPC_SHIP_EVENT_TETHER = 3
};

// List value (0x30; node 0x38).
struct NpcShipEvent
{
    CContentNpcShip* ship;        // +0x00 matched by space object id (+4)
    unsigned int commLineID;      // +0x04 SetCommLine; matched by msg 0xb
    unsigned int timerID;         // +0x08 0 = no timer pending
    unsigned int objectID;        // +0x0c lead / tether object
    unsigned int leadProgress;    // +0x10
    unsigned int followStatus;    // +0x14 kind 2 only; no writer in Content
    unsigned int tetherStatus;    // +0x18
    float value;                  // +0x1c lead value (kind 2: follow distance)
    Vector position;              // +0x20
    // +0x2c what the timer reports: 0 clear the ship's m_CommMuted, 1 lead_object_event,
    // 2 follow_event, 3 tether_object_event.
    int kind;
};

class NpcShipEventList
{
public:
    // FUN_06f683e0: SpaceSupport messages 0x3e (timer), 0x39 (object destroyed), 0xb (comm
    // line finished).
    void HandleMessage(pub::Controller::Message msgID, unsigned int const* words);
    // FUN_06f68570.
    void SetCommLine(CContentNpcShip* ship, unsigned int commLineID);
    // FUN_06f68600.
    void ClearTimer(CContentNpcShip* ship);
    // FUN_06f68630: mute the ship (SetCommMuted(true)) for Delay seconds.
    void StartTimer(CContentNpcShip* ship, float delay);
    // FUN_06f68710: report the lead event again in 30 s.
    void QueueLeadEvent(CContentNpcShip* ship, unsigned int objectID, unsigned int progress,
                        float value, Vector const* position);
    // FUN_06f68840: report the tether event again in 30 s.
    void QueueTetherEvent(CContentNpcShip* ship, unsigned int objectID, unsigned int status,
                          Vector const* position);

    std::list<NpcShipEvent> m_Events;       // +0x00
    unsigned int m_LastLeadProgress = 0;     // +0x0c DAT_06fd1be4
    unsigned int m_LastFollowStatus = 0;     // +0x10 DAT_06fd1be8
    unsigned int m_LastTetherStatus = 0;     // +0x14 DAT_06fd1bec
};

extern NpcShipEventList g_NpcShipEvents;   // DAT_06fd1bd8
