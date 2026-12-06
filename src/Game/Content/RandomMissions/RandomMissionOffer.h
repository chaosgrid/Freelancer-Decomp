// The random-mission offer: the TU61 objects that the offer tree of TU63 produces and the
// random mission keeps (CRandomMissionData::Offers).
//
// Two classes: the base offer CRmOffer (retail 0xb8, ctor FUN_06f89400) and the vignette
// offer CRmVignetteOffer (retail 0x218, ctor FUN_06f88240) that both mission-type filters
// (destroy solars FUN_06f9a700, assassinate FUN_06f9b790) create. The vignette offer holds
// four offer components -- MessageHandlers registered with the content message router
// (DAT_06fcf254) as soon as the offer is built -- whose ship groups, solars and objectives
// the runtime machine (RandomMissionMachine.h) spawns.
//
// Retail: Content.dll, TU61.

#pragma once

#include "Core/ContentRef.h"       // CContentRefObject: the ref-counted base, vtable 06fb43f8
#include "Comms/Gcs.h"                    // CGcsConversation, CGcsPlayerListLine (TU25)
#include "Missions/MissionObject.h"         // CMissionShip, MissionLoot, MissionSolar
#include "NPCs/NpcNames.h"               // NpcNameParams
#include "NPCs/NpcArchetypes.h"               // MsnNpc
#include "RandomMissionRuntime.h"   // CRmParamText
#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

struct RmCriticalLoot;             // RandomEncounters.h (TU62)
struct RmKillableSolar;            // RandomEncounters.h (TU62)
struct CSystemInfo;
class CRandomMissionObject;         // RandomMissionObject.h
class CRmRuntimeMachine;            // RandomMissionMachine.h

// ---------------------------------------------------------------------------------------
// Source of the values of a parametrised text: CRmParamText slot 2 (LAB_06f84740) and
// CRmOfferText slot 2 (FUN_06f993c0) call slot 0 once per parameter id (g_RmTextParamNames
// values). The offers' primary vtables have this one slot and no destructor (06fbc908 = base
// offer FUN_06f89550, 06fbc898 = vignette offer LAB_06f896f0).
// ---------------------------------------------------------------------------------------
class IRmTextParamSource
{
public:
    // Appends the value of Param to Out; false when this source has no such value.
    virtual bool GetTextParam(int param, FmtStr* out) = 0;

protected:
    ~IRmTextParamSource() = default;
};

// CRmSpawnRecord::Flags (the Mask argument of the machines' Query and of SetTargetRecords);
// a solar record takes RmSolarSpawn::modeFlag.
enum RmRecordFlags
{
    RM_RECORD_FLAG_INVINCIBLE = 0x1,   // solars: created invincible (FUN_06f926b0)
    RM_RECORD_FLAG_TARGET = 0x2,   // the record is a mission target: CRmShipSpawn::m_TargetFlags (kill all
                                // ships / the target ship), the critical loot, the vignette's flagged ships,
                                // the solars the "pk_" flags name
};

// CRmOffer::m_MachineType: the runtime machine CreateRmRuntimeMachine (FUN_06f890f0) builds
// for the offer (all three are the vignette machine); it also picks the objective texts.
enum RmMachineType
{
    RM_MACHINE_DESTROY_SOLARS = 1,       // CRmDestroySolarsFilter
    RM_MACHINE_ASSASSINATE_SHIP = 2,     // CRmAssassinateFilter with assassinate_ship
    RM_MACHINE_ASSASSINATE_SOLAR = 3,    // CRmAssassinateFilter without it
};

// CRmOffer::m_Type, the mission type shown to the player (text 0x32fa + type) and counted in
// the rm_* statistics; named after the filter and node flags that pick it.
enum RmMissionType : unsigned char
{
    RM_MISSION_TYPE_ASSASSINATE_SOLAR = 0,
    RM_MISSION_TYPE_DESTROY_SOLARS = 1,
    RM_MISSION_TYPE_ASSASSINATE_SHIP = 2,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_DESTROY_LOOT = 3,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_BRING_BACK_LOOT = 4,
    RM_MISSION_TYPE_ASSASSINATE_SHIP_TRACTOR_IN_LOOT = 5,
};

// ---------------------------------------------------------------------------------------
// TU61 -- base offer (retail 0xb8 bytes). Primary vtable 06fbc908 ([0] GetTextParam
// FUN_06f89550); the ref-counted CContentRefObject at +0x04 (vtable 06fbc8fc: AddRef
// FUN_06eacd40, Release FUN_06eacd50, deleting dtor FUN_06f884b0 = FUN_06f883e0 + free of
// this - 4), count 1 at +0x08. The dtor FUN_06f883e0 resets the +0x04 vptr to 06fb43f8.
// ---------------------------------------------------------------------------------------
class CRmOffer : public IRmTextParamSource, public CContentRefObject
{
public:
    // FUN_06f89400.
    explicit CRmOffer(RmMachineType inMachineType);
    CRmOffer(CRmOffer const&) = delete;
    CRmOffer& operator=(CRmOffer const&) = delete;
    // FUN_06f883e0.
    ~CRmOffer() override;

    // FUN_06f89550.
    bool GetTextParam(int param, FmtStr* out) override;

    // +0x0c: the mission running the offer; CDestroyMission::CreateRuntimeMachines
    // (FUN_06ef0100) writes it right before the factory, the runtime machine copies it to its
    // +0x88.
    CRandomMissionObject* m_Mission = nullptr;
    // +0x10: anything outside RmMachineType builds no runtime machine.
    RmMachineType m_MachineType;
    CSystemInfo* m_System = nullptr;              // +0x14 the mission system (FUN_06f9e9b0)
    // +0x18: the offer group's CFactionProps::m_McCostume (FUN_06f9e9b0).
    int m_McCostume = 0;
    unsigned int m_VoiceID = 0;                   // +0x1c pub::GetVoiceID("mc_leg_m01")
    unsigned int m_OfferBase = 0;                 // +0x20 OFFER_BASE
    int m_OfferGroup = -1;                        // +0x24 OFFER_GROUP
    unsigned int m_HostileGroup = 0xffffffff;    // +0x28 HOSTILE_GROUP
    // +0x2c..+0x38 are not written by the ctor (heap garbage in retail); BuildOfferFromPath
    // writes all four before the offer is handed out. The port starts them at 0.
    float m_Difficulty = 0.0f;                    // +0x2c MISSION_DIFFICULTY (remapped rank)
    int m_Reward = 0;                             // +0x30 REWARD_MONEY
    float m_RepHit = 0.0f;                        // +0x34 FACTION_HIT (x 100)
    float m_RepReward = 0.0f;                     // +0x38 FACTION_REWARD (x 100)
    FmtStr m_Text;                                // +0x3c the offer text (FUN_06f9e1f0)
    // +0x54.
    RmMissionType m_Type = RM_MISSION_TYPE_ASSASSINATE_SOLAR;
    CRmParamText m_RewardText;                    // +0x58 node reward_text (FUN_06f9e1f0)
    CRmParamText m_FailureText;                   // +0x88 node failure_text (FUN_06f9e1f0)
};

// RmRef (RandomMissionDB.h) interface of the offer: its ref-counted interface at +4.
inline void RmRefAddRef(CRmOffer* object)
{
    object->AddRef();
}

inline void RmRefRelease(CRmOffer* object)
{
    object->Release();
}

// ---------------------------------------------------------------------------------------
// Objectives of an offer component, keyed by objective id (retail 0x18 bytes, vtable
// 06fbc6cc: [0] scalar deleting dtor FUN_06f89210; ctor FUN_06f891a0, dtor FUN_06f89230).
// The values are owned: the dtor deletes each through its vtable slot 0 before the tree is
// freed. Filled by FUN_06f9dee0 (CRandomMissionGenerator, insert
// FUN_06f21210, signed keys) with the TU61 objectives CRmObjectiveType2 (0x5c, ctor
// FUN_06f855f0) and CRmObjectiveType3 (0x70, ctor FUN_06f858c0), RandomMissionRuntime.h.
// ---------------------------------------------------------------------------------------
class CRmObjectiveMap
{
public:
    CRmObjectiveMap() = default;                // FUN_06f891a0
    CRmObjectiveMap(CRmObjectiveMap const&) = delete;
    CRmObjectiveMap& operator=(CRmObjectiveMap const&) = delete;
    virtual ~CRmObjectiveMap();                 // FUN_06f89230

    std::map<int, CRmParamText*> m_Objectives;    // +0x04
};

// ---------------------------------------------------------------------------------------
// Comm sequences of an offer (VignetteParams.ini "comm_sequence", RmCommSequence): one
// conversation per sequence, one line per {speaker, text} pair. FUN_06f9e770 builds them into
// the vignette offer's General component; the component (FUN_06f84f10) sends a clone in
// message RM_MSG_CONVERSATION and the TU61 runtime machine hands it to the GCS conversation
// manager (FUN_06ee9140, which clones it once more through slot 5).
// ---------------------------------------------------------------------------------------

// The line bases are TU25 classes declared in Gcs.h: CGcsCloneableLine (vtable
// 06fb6268, CGcsLine + [5] Clone purecall) and CGcsPlayerListLine (vtable 06fb623c, 0x40
// bytes, PlayerIds at +0x34; ctor FUN_06ed6180). CGcsPlayerListLine's dtor FUN_06f847e0 and
// scalar deleting dtor FUN_06f847c0 are emitted in TU61 and ICF-shared with CRmLine (it adds
// nothing to destroy).

// TU61 -- one line of a comm sequence (retail 0x90 bytes, vtable 06fbc648: [0] scalar deleting
// dtor FUN_06f847c0, [1] CanPlay FUN_06f849c0, [2]-[4] CGcsPlayerListLine's Play LAB_06ed6200,
// IsDone FUN_06ed6560, GetDuration LAB_06ed69c0, [5] Clone FUN_06f84820). ctor FUN_06f84790
// (caller FUN_06f9e770).
class CRmLine : public CGcsPlayerListLine
{
public:
    // FUN_06f84790: CGcsPlayerListLine(null) (FUN_06ed6180 with 0).
    CRmLine();
    // FUN_06f849c0: CGcsPlayerListLine::CanPlay (FUN_06ed6710, a direct call) and +0x8c.
    bool CanPlay() override;
    // FUN_06f84820: new 0x90 copy.
    CGcsCloneableLine* Clone() override;

    int GetSpeakerKind() const { return m_SpeakerKind; }
    void SetSpeakerKind(int value) { m_SpeakerKind = value; }
    int GetTargetKind() const { return m_TargetKind; }
    void SetTargetKind(int value) { m_TargetKind = value; }
    FixedString<0x40> const& GetText() const { return m_Text; }
    void SetText(char const* value) { m_Text = value; }
    void SetPrepared(unsigned char value) { m_Prepared = value; }

private:
    int m_SpeakerKind;                           // +0x40 RmCommLine::Speaker
    int m_TargetKind;                             // +0x44 RmCommSequence::Target
    FixedString<0x40> m_Text;                         // +0x48 RmCommLine::Text
    // +0x8c: set to 1 by CRmOfferComponent::PrepareConversation; checked by CanPlay.
    unsigned char m_Prepared;
};

// TU61 -- conversation base with a copy (vtable 06fbc690: CGcsConversation's five slots with
// [2] IsValid still purecall, [5] Clone = purecall LAB_06fa9030, [6] CloneLines
// FUN_06f84a20). Stored only by the copy ctors before the derived vptr.
// The GCS conversation manager's FUN_06ee9140 takes this type (slots 2, 1 and 5).
class CRmConversationBase : public CGcsConversation
{
public:
    // Slot 5 (+0x14): a heap copy whose lines are copies too.
    virtual CRmConversationBase* Clone() = 0;
    // Slot 6 (+0x18), FUN_06f84a20: Lines is replaced by a vector of Clone() of each line
    // (FUN_06f937c0 appends); the old pointers are not deleted (a fresh copy shares them).
    virtual void CloneLines();
};

// TU61 -- a comm sequence conversation (retail 0x24 bytes, vtable 06fbc660: [0] scalar
// deleting dtor FUN_06f84be0 (CGcsConversation's dtor thunk_FUN_06ee2b70 = 06f84d20), [1]
// Start LAB_06ee1f40, [2] IsValid FUN_06f84c00, [3] OnMessage FUN_06ee1f60, [4] IsFinished
// LAB_06ed6da0, [5] Clone FUN_06f84c40, [6] CloneLines FUN_06f84a20, [7] SetTrigger
// FUN_06f71080 (ICF), [8] GetTrigger LAB_06f84d30, [9] MarkReady LAB_06f84d40, [10] GetDelay
// LAB_06f84d50, [11] SetDelay LAB_06f84d60). ctor FUN_06f849f0 (its byte argument is the
// vector's allocator byte at +0x04). Kept by value in the offer components' Conversations
// list; the copy into the list (FUN_06fa3df0) shares the line pointers, as retail.
class CRmConversation : public CRmConversationBase
{
public:
    CRmConversation() = default;                // FUN_06f849f0
    // FUN_06f84c00: MarkReady was called and every line CanPlay (slot 1).
    bool IsValid() override;
    // FUN_06f84c40: new 0x24 member copy, then its CloneLines (slot 6).
    CRmConversationBase* Clone() override;
    virtual void SetTrigger(int inTrigger);     // FUN_06f71080
    virtual int GetTrigger();                   // LAB_06f84d30
    virtual void MarkReady();                   // LAB_06f84d40
    virtual float GetDelay();                   // LAB_06f84d50
    virtual void SetDelay(float inDelay);       // LAB_06f84d60

private:
    bool m_Ready = false;                        // +0x18
    float m_Delay = 0.0f;                         // +0x1c seconds (FUN_06f84f10 sends after it)
    int m_Trigger = 0;                            // +0x20 RmCommSequence::Trigger
};

// ---------------------------------------------------------------------------------------
// TU61 -- offer component (retail 0x34 bytes, vtable 06fbc6ac: [0] scalar deleting dtor
// FUN_06f84e40 / dtor FUN_06f84e60, [1] receive_message FUN_06ebf6f0 (empty), [2]-[4]
// the MessageHandler send_* imports, [5] FUN_06f84f10, [6] LAB_06f85020, [7] LAB_06f852b0).
// ctor FUN_06f84d70: MessageHandler(DAT_06fcf254), +0x0c = 0, the list, the objective map.
// Slots 5-7 are called by the runtime machine (CRmVignetteMachine, FUN_06f8c460).
// ---------------------------------------------------------------------------------------
struct CContentPlayerState;         // ContentPlayerState.h

class CRmOfferComponent : public CMessageHandler
{
public:
    CRmOfferComponent();                        // FUN_06f84d70
    CRmOfferComponent(CRmOfferComponent const&) = delete;
    CRmOfferComponent& operator=(CRmOfferComponent const&) = delete;
    ~CRmOfferComponent() override;              // FUN_06f84e60

    void ReceiveMessage(CStateMachineMessage* msg) override;    // FUN_06ebf6f0

    // Slot 5, FUN_06f84f10: every conversation of Trigger is prepared (slot 6) and a clone of
    // it sent to Machine in CRmConversationMessage after its delay.
    virtual void SendConversations(int trigger, CRmRuntimeMachine* machine,
                                   CContentPlayerState* player);
    // Slot 6, LAB_06f85020: MarkReady; per line the texts and players cleared, the listeners
    // and the speaker resolved (slot 7), the voice line name, m_PermutationIDs = 0x4a39 and
    // m_Prepared = 1.
    virtual void PrepareConversation(CRmConversation* conversation, CRmRuntimeMachine* machine,
                                     CContentPlayerState* player);
    // Slot 7, LAB_06f852b0: Machine's ResolveLine (its slot 11).
    virtual bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                             CContentPlayerState* player);

    bool IsActive() const { return m_Active; }
    void SetActive(bool value) { m_Active = value; }
    std::list<CRmConversation>& GetMutableConversations() { return m_Conversations; }
    CRmObjectiveMap& GetMutableObjectives() { return m_Objectives; }

private:
    bool m_Active = false;                     // +0x0c set by the filter that fills it
    // +0x10: the comm sequence conversations (FUN_06f9e770 appends to the vignette offer's
    // General component).
    std::list<CRmConversation> m_Conversations;
    CRmObjectiveMap m_Objectives;                 // +0x1c
};

// One loot object of a vignette (retail 0x108 bytes: an MissionLoot and three dwords; the
// dtor FUN_06ec7820 is the MissionLoot one -- only the +0xec label list needs freeing).
// Built by FUN_06f979b0 and copied in by FUN_06f97580.
// A ship group's spawnTriggerMode (the vignette machine, FUN_06f8beb0 / LAB_06f8c460).
enum RmSpawnTriggerMode
{
    RM_SPAWN_DEFAULT = 0,       // the first group at once, a later one once the ships before
                              // it are dead
    RM_SPAWN_PHASE_DELAY = 1,    // spawnTriggerParam seconds after the phase starts
    RM_SPAWN_WAVE_DELAY = 2,     // spawnTriggerParam seconds after the group before it spawned
    RM_SPAWN_SHIPS_LEFT = 3,     // when spawnTriggerParam ships of the groups before it are left
};

// The target ships' m_EndTriggerMode: the trigger the vignette machine arms for the end.
enum RmEndTriggerMode
{
    RM_END_NONE = 0,
    RM_END_TIMER = 1,           // CRmTimerTrigger
    RM_END_SHIP_COUNT = 2,       // CRmShipCountTrigger
    RM_END_SHIP_HEALTH = 3,      // CRmShipHealthTrigger
};

// RmLootSpawn::Kind / CRmLootRecord::Kind (FUN_06f979b0 sets them).
enum RmLootKind
{
    RM_LOOT_BONUS = 1,        // a bonus loot of the group (PickRmBonusLoot)
    RM_LOOT_CRITICAL = 2,     // the block's critical loot (PickCriticalLoot)
};

// CRmShipSpawn::m_ShipKind / CRmShipRecord::Kind: the first ship of a block with a target ship is
// the big ship (objective RM_OBJ_KILL_BIG_SHIPS), every other ship a defensive one (RM_OBJ_KILL_SHIPS).
enum RmShipKind
{
    RM_SHIP_KIND_DEFENSIVE = 1,
    RM_SHIP_KIND_BIG = 2,
};

struct RmLootSpawn : public MissionLoot
{
    // +0xfc: RmLootKind, 0 until FUN_06f979b0 sets it. FUN_06f89650 and LAB_06f896f0 count
    // the critical loot's +0x94 units and take its +0x104.
    int kind = 0;
    int criticalLootMode = 0;                   // +0x100 RmCriticalLootMode
    // +0x104: the critical loot record (LAB_06f896f0 appends its +0x08 Name as a loot).
    RmCriticalLoot const* criticalLoot = nullptr;
};

// One ship of a vignette ship group (retail 0xf0 bytes, vtable 06fbc7a0: [0] scalar deleting
// dtor FUN_06f86400 / dtor FUN_06f86420). ctor FUN_06f862e0 (CMissionShip vtable 06fb60a8
// first).
class CRmShipSpawn : public CMissionShip
{
public:
    CRmShipSpawn();                             // FUN_06f862e0
    ~CRmShipSpawn() override;                   // FUN_06f86420

    MsnNpc m_Npc;                                // +0x88
    // +0xd4: the vignette offer's m_TargetName (+0x1e0) on the target ship, else null. Written by
    // FUN_06f97580 for the first ship of a block with m_ShipKind 2 (only the FUN_06f9c100 path
    // passes a name). FUN_06f88940 keeps the name reserved while one ship carries it.
    NpcNameParams* m_TargetName = nullptr;
    int m_TargetFlags = 2;                        // +0xd8 2 = required kill target, 0 = optional
    int m_ShipKind = RM_SHIP_KIND_DEFENSIVE;         // +0xdc RmShipKind
    std::vector<RmLootSpawn> m_Loot;             // +0xe0 (alloc byte) / +0xe4..+0xec
};

// One ship group of a vignette (retail 0x98 bytes, ctor FUN_06f865e0, dtor FUN_06f94b20 =
// the ship vector). Filled by FUN_06f979b0 from a ship block and FUN_06f97580.
struct RmShipGroup
{
    RmShipGroup();                             // FUN_06f865e0

    unsigned char required = 1;                // +0x00 ship block +0x00
    unsigned char spawned = 0;                 // +0x01 set to 1 by SpawnShipGroup (read by FUN_06f88940)
    unsigned char clearPriorTargets = 0;       // +0x02 ship block +0x03
    int spawnTriggerMode = RM_SPAWN_DEFAULT;      // +0x04 ship block +0x18 (RmSpawnTriggerMode)
    int spawnTriggerParam = -1;                 // +0x08 ship block +0x1c (seconds or remaining ship count)
    CSystemInfo* system = nullptr;              // +0x0c FindSystemInfo(query DestSys)
    Matrix orientation;                        // +0x10 identity
    Vector position;                            // +0x34 the objective position
    float attitude = -2.0f;                     // +0x40 DAT_06fbc2e8; 0.9 friendly / -0.9 hostile
    FixedString<0x30> name;                         // +0x44 arrival solar nickname (read by SpawnShipGroup)
    int arrivalObjID = 0;                       // +0x78 fallback arrival dock object ID
    int arrivalDockIndex = -1;                  // +0x7c arrival dock hardpoint index
    IDString formation;                        // +0x80 CreateID("transport_liberty")
    std::vector<CRmShipSpawn> ships;            // +0x84 (alloc byte) / +0x88..+0x90
    unsigned int serial;                        // +0x94 ++DAT_06fd3c08
};

// TU61 -- DAT_06fd3c08: the serial of the last ship group built (FUN_06f865e0).
extern unsigned int g_RmShipGroupSerial;

// One solar of a vignette (retail 0x500 bytes, ctor FUN_06f852e0: the MissionSolar part as
// the [MsnSolar] template, then the fields below). Built by FUN_06f9af40. +0x4f8..+0x4ff are
// never written.
struct RmSolarSpawn : public MissionSolar
{
    RmSolarSpawn() = default;                  // FUN_06f852e0

    // +0x4c8: the solar's attitude towards the players (DAT_06fbc2e8 -2.0 = none; FUN_06f9af40
    // -0.9). FUN_06f926b0 sets it with pub::Reputation::SetAttitude and keeps it in the
    // record's Attitude.
    float attitude = -2.0f;
    RmKillableSolar const* arch = nullptr;     // +0x4cc KillableSolars entry
    int solarType = -1;                         // +0x4d0 g_RmSolarTypes value
    unsigned int destSys = 0;                   // +0x4d4 the mission system
    // +0x4d8: RmRecordFlags, the record's Flags. FUN_06f9af40 writes TARGET for a solar the
    // player must kill ("pk_" flags), 0 otherwise.
    int modeFlag = RM_RECORD_FLAG_INVINCIBLE;
    // +0x4dc: SetInvincible's MaxHpLoss when modeFlag has INVINCIBLE (FUN_06f926b0).
    float maxHPLoss = 0.0f;
    // +0x4e0: SetInvincible's third argument (!fromPlayers, FUN_06f926b0).
    unsigned char playerCanDamage = 0;
    int hitpoints = -1;                         // +0x4e4
    std::vector<RmLootSpawn> loot;             // +0x4e8 (alloc byte) / +0x4ec..+0x4f4
};

// TU61 -- ship component (retail 0x50 bytes, vtable 06fbc89c: [0] FUN_06f884e0 / dtor
// FUN_06f88500, [7] LAB_06f88df0, the rest the component's). The vignette offer's +0x190:
// the hostile and friendly ship groups (FUN_06f979b0).
class CRmShipComponent : public CRmOfferComponent
{
public:
    CRmShipComponent() = default;               // inlined in FUN_06f88240
    ~CRmShipComponent() override;               // FUN_06f88500

    // Slot 7, LAB_06f88df0: listeners PLAYERS_IN_RANGE (8) / PLAYERS_OUT_OF_RANGE (9)
    // around Player's ship; everything else is the base slot's machine call.
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState* player) override;

    std::vector<RmShipGroup> m_Groups;          // +0x34 (alloc byte) / +0x38..+0x40
    // +0x44: the objective position. Neither inline ctor writes it (heap garbage in retail);
    // the port starts it at 0.
    Vector m_Position = {};
};

// TU61 -- target ship component (retail 0x58 bytes, vtable 06fbc8dc with every slot of
// 06fbc89c, the dtor FUN_06f88500 included). Derives from the ship component: the layout is
// the same up to 0x50 and TU63 FUN_06f979b0 takes an CRmShipComponent* for it (FUN_06f9c100
// passes &offer+0xec); the inline ctor elides the intermediate 06fbc89c store. The vignette
// offer's +0xec: the assassination target's group (FUN_06f9c100).
class CRmTargetShipComponent : public CRmShipComponent
{
public:
    CRmTargetShipComponent() = default;         // inlined in FUN_06f88240
    ~CRmTargetShipComponent() override;         // FUN_06f88500 (ICF)

    RmEndTriggerMode m_EndTriggerMode = RM_END_NONE; // +0x50
    int m_EndTriggerParam = -1;                   // +0x54 seconds / ship count / health percent
};

// TU61 -- solar component (retail 0x4c bytes, vtable 06fbc8bc: [0] FUN_06f88ad0 / dtor
// FUN_06f88620, [7] LAB_06f88af0). The vignette offer's +0x144 (FUN_06f9ac80).
class CRmSolarComponent : public CRmOfferComponent
{
public:
    CRmSolarComponent() = default;              // inlined in FUN_06f88240
    ~CRmSolarComponent() override;              // FUN_06f88620

    // Slot 7, LAB_06f88af0: the ship component's slot with two differences: range
    // 8 keeps squared distance <= 1e8 (not <), and without Player (range 8 or 9) the machine
    // is asked for the listeners (bSpeaker false; the ship slot passes true).
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState* player) override;

    // +0x34: the objective position. The inline ctor does not write it (heap garbage in
    // retail); the port starts it at 0.
    Vector m_Position = {};
    std::list<RmSolarSpawn> m_Solars;           // +0x40 (alloc byte) / +0x44 head, +0x48 size
};

// ---------------------------------------------------------------------------------------
// TU61 -- vignette offer (retail 0x218 bytes). Primary vtable 06fbc898 ([0] GetTextParam
// LAB_06f896f0); the ref-counted interface at +0x04 has vtable 06fbc88c (AddRef, Release,
// deleting dtor FUN_06f885f0 = FUN_06f88710 + free of this - 4).
// ---------------------------------------------------------------------------------------
class CRmVignetteOffer : public CRmOffer
{
public:
    // FUN_06f88240.
    explicit CRmVignetteOffer(RmMachineType inMachineType);
    // FUN_06f88710: ReleaseTargetName (FUN_06f88940), then the members.
    ~CRmVignetteOffer() override;

    // LAB_06f896f0: the base offer's parameters first (FUN_06f89550), then
    // BIG_SOLAR, OTHER_SOLAR, CRITICAL_LOOT, TARGET_FULL_NAME and TARGET_ZONE.
    bool GetTextParam(int param, FmtStr* out) override;

    // +0xb8: the comm sequences of the path (FUN_06f9e770 fills Conversations; FUN_06f9a700
    // activates it). TODO: any other role.
    CRmOfferComponent m_General;
    CRmTargetShipComponent m_TargetShips;         // +0xec
    CRmSolarComponent m_Solars;                   // +0x144
    CRmShipComponent m_Ships;                     // +0x190
    NpcNameParams m_TargetName;                  // +0x1e0 (FUN_06f9b790: the target's name)

private:
    // FUN_06f88940: the target's name goes back to its faction's name pools unless a ship
    // still carries it.
    void ReleaseTargetName();
    // FUN_06f89650 (this is not read): over Groups' ships, each critical
    // loot (Kind 2) sets *OutLoot and adds its units to *InOutCount; a ship's loot scan stops
    // once the count exceeds 1.
    void CountCriticalLoot(std::vector<RmShipGroup> const* groups,
                           RmCriticalLoot const** outLoot, int* inOutCount) const;
};
