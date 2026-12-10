// The random-mission offer: the objects that the offer tree of the generator produces and the
// random mission keeps (CRandomMissionData::Offers).
//
// Two classes: the base offer CRmOffer and the vignette offer CRmVignetteOffer that both
// mission-type filters (destroy solars, assassinate) create. The vignette offer holds four
// offer components -- message handlers registered with the content message router as soon as
// the offer is built -- whose ship groups, solars and objectives the runtime machine
// (RandomMissionMachine.h) spawns.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Comms/Gcs.h"
#include "Missions/MissionObject.h"
#include "NPCs/NpcNames.h"
#include "NPCs/NpcArchetypes.h"
#include "RandomMissionRuntime.h"
#include "Common/FLIDMaker.h"
#include "X86Math/X86Math.h"

#include <list>
#include <map>
#include <vector>

struct RmCriticalLoot;             // RandomEncounters.h
struct RmKillableSolar;            // RandomEncounters.h
struct CSystemInfo;
class CRandomMissionObject;         // RandomMissionObject.h
class CRmRuntimeMachine;            // RandomMissionMachine.h

// ---------------------------------------------------------------------------------------
// Source of the values of a parametrised text: CRmParamText::Build and CRmOfferText's Build
// call GetTextParam once per parameter id (g_RmTextParamNames values).
// ---------------------------------------------------------------------------------------
class IRmTextParamSource
{
public:
    // Appends the value of param to out; false when this source has no such value.
    virtual bool GetTextParam(int param, FmtStr* out) = 0;

protected:
    ~IRmTextParamSource() = default;
};

// CRmSpawnRecord::Flags (the Mask argument of the machines' Query and of SetTargetRecords);
// a solar record takes RmSolarSpawn::ModeFlag.
enum RmRecordFlags
{
    RM_RECORD_FLAG_INVINCIBLE = 0x1,   // solars: created invincible (SpawnSolar)
    // The record is a mission target: CRmShipSpawn::TargetFlags (kill all ships / the target
    // ship), the critical loot, the vignette's flagged ships, the solars the "pk_" flags name.
    RM_RECORD_FLAG_TARGET = 0x2,
};

// CRmOffer::MachineType: the runtime machine CreateRmRuntimeMachine builds for the offer (all
// three are the vignette machine); it also picks the objective texts.
enum RmMachineType
{
    RM_MACHINE_DESTROY_SOLARS = 1,       // CRmDestroySolarsFilter
    RM_MACHINE_ASSASSINATE_SHIP = 2,     // CRmAssassinateFilter with assassinate_ship
    RM_MACHINE_ASSASSINATE_SOLAR = 3,    // CRmAssassinateFilter without it
};

// CRmOffer::Type, the mission type shown to the player (text 0x32fa + type) and counted in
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
// The base offer: a ref-counted CContentRefObject and the source of its texts' parameters.
// ---------------------------------------------------------------------------------------
class CRmOffer : public IRmTextParamSource, public CContentRefObject
{
public:
    explicit CRmOffer(RmMachineType inMachineType);
    CRmOffer(CRmOffer const&) = delete;
    CRmOffer& operator=(CRmOffer const&) = delete;
    ~CRmOffer() override;

    bool GetTextParam(int param, FmtStr* out) override;

    // The mission running the offer; CDestroyMission::CreateRuntimeMachines writes it right
    // before the factory, the runtime machine copies it to its m_Mission.
    CRandomMissionObject* Mission = nullptr;
    // Anything outside RmMachineType builds no runtime machine.
    RmMachineType MachineType;
    CSystemInfo* MissionSystem = nullptr;              // the mission system
    // The offer group's CFactionProps::McCostume.
    int McCostume = 0;
    unsigned int VoiceID = 0;                   // pub::GetVoiceID("mc_leg_m01")
    unsigned int OfferBase = 0;                 // OFFER_BASE
    int OfferGroup = -1;                        // OFFER_GROUP
    unsigned int HostileGroup = 0xffffffff;    // HOSTILE_GROUP
    // The original's constructor leaves the next four unset; BuildOfferFromPath writes all
    // four before the offer is handed out. Here they start at 0.
    float Difficulty = 0.0f;                    // MISSION_DIFFICULTY (remapped rank)
    int Reward = 0;                             // REWARD_MONEY
    float RepHit = 0.0f;                        // FACTION_HIT (x 100)
    float RepReward = 0.0f;                     // FACTION_REWARD (x 100)
    FmtStr Text;                                // the offer text
    RmMissionType Type = RM_MISSION_TYPE_ASSASSINATE_SOLAR;
    CRmParamText RewardText;                    // node reward_text
    CRmParamText FailureText;                   // node failure_text
};

// RmRef (RandomMissionDB.h) interface of the offer: its CContentRefObject base.
inline void RmRefAddRef(CRmOffer* object)
{
    object->AddRef();
}

inline void RmRefRelease(CRmOffer* object)
{
    object->Release();
}

// ---------------------------------------------------------------------------------------
// Objectives of an offer component, keyed by objective id. The values are owned: the
// destructor deletes each before the tree is freed. Filled by
// CRandomMissionGenerator::BuildObjectives (signed keys) with the objectives
// CRmObjectiveNavMarker and CRmObjectiveTargets (RandomMissionRuntime.h).
// ---------------------------------------------------------------------------------------
class CRmObjectiveMap
{
public:
    CRmObjectiveMap() = default;
    CRmObjectiveMap(CRmObjectiveMap const&) = delete;
    CRmObjectiveMap& operator=(CRmObjectiveMap const&) = delete;
    virtual ~CRmObjectiveMap();

    std::map<int, CRmParamText*> Objectives;
};

// ---------------------------------------------------------------------------------------
// Comm sequences of an offer (VignetteParams.ini "comm_sequence", RmCommSequence): one
// conversation per sequence, one line per {speaker, text} pair. The generator builds them
// into the vignette offer's General component; the component (SendConversations) sends a
// clone in message RM_MSG_CONVERSATION and the runtime machine hands it to the GCS
// conversation manager, which clones it once more.
// ---------------------------------------------------------------------------------------

// The line bases CGcsCloneableLine (a CGcsLine with a Clone) and CGcsPlayerListLine are
// declared in Gcs.h.

// One line of a comm sequence.
class CRmLine : public CGcsPlayerListLine
{
public:
    // CGcsPlayerListLine(null).
    CRmLine();
    // CGcsPlayerListLine::CanPlay (a direct call) and Prepared.
    bool CanPlay() override;
    // A new member copy.
    CGcsCloneableLine* Clone() override;

    void SetText(char const* value) { Text = value; }

    int SpeakerKind;                           // RmCommLine::Speaker
    int TargetKind;                             // RmCommSequence::Target
    FixedString<0x40> Text;                         // RmCommLine::Text
    // Set to 1 by CRmOfferComponent::PrepareConversation; checked by CanPlay.
    unsigned char Prepared;
};

// A conversation that can copy itself: CGcsConversation with Clone and CloneLines. The GCS
// conversation manager takes this type.
class CRmConversationBase : public CGcsConversation
{
public:
    // A heap copy whose lines are copies too.
    virtual CRmConversationBase* Clone() = 0;
    // m_Lines is replaced by a vector of Clone() of each line; the old pointers are not
    // deleted (a fresh copy shares them).
    virtual void CloneLines();
};

// A comm sequence conversation. Kept by value in the offer components' Conversations list;
// the copy into the list shares the line pointers, as in the original.
class CRmConversation : public CRmConversationBase
{
public:
    CRmConversation() = default;
    // MarkReady has run and every line CanPlay.
    bool IsValid() override;
    // A new member copy, then its CloneLines.
    CRmConversationBase* Clone() override;
    virtual void SetTrigger(int inTrigger);
    virtual int GetTrigger();
    virtual void MarkReady();
    virtual float GetDelay();
    virtual void SetDelay(float inDelay);

private:
    bool m_Ready = false;
    float m_Delay = 0.0f;                         // seconds (SendConversations sends after it)
    int m_Trigger = 0;                            // RmCommSequence::Trigger
};

// ---------------------------------------------------------------------------------------
// Offer component: a message handler registered with the content message router, with the
// comm sequence conversations and objectives of one part of the offer. The runtime machine
// (CRmVignetteMachine) calls SendConversations, PrepareConversation and ResolveLine.
// ---------------------------------------------------------------------------------------
struct CContentPlayerState;         // ContentPlayerState.h

class CRmOfferComponent : public CMessageHandler
{
public:
    CRmOfferComponent();
    CRmOfferComponent(CRmOfferComponent const&) = delete;
    CRmOfferComponent& operator=(CRmOfferComponent const&) = delete;
    ~CRmOfferComponent() override;

    void ReceiveMessage(CStateMachineMessage* msg) override;

    // Every conversation of trigger is prepared (PrepareConversation) and a clone of it sent
    // to machine in a CRmConversationMessage after its delay.
    virtual void SendConversations(int trigger, CRmRuntimeMachine* machine,
                                   CContentPlayerState* player);
    // MarkReady; per line the texts and players cleared, the listeners and the speaker
    // resolved (ResolveLine), the voice line name, PermutationIDs = IDS_COMM_ORDER_1 and
    // Prepared = 1.
    virtual void PrepareConversation(CRmConversation* conversation, CRmRuntimeMachine* machine,
                                     CContentPlayerState* player);
    // The machine's ResolveLine.
    virtual bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                             CContentPlayerState* player);


    bool Active = false;                     // set by the filter that fills it
    // The comm sequence conversations (the generator appends to the vignette offer's General
    // component).
    std::list<CRmConversation> Conversations;
    CRmObjectiveMap Objectives;
};

// A ship group's SpawnTriggerMode (read by the vignette machine).
enum RmSpawnTriggerMode
{
    // the first group at once, a later one once the ships before it are dead
    RM_SPAWN_DEFAULT = 0,
    RM_SPAWN_PHASE_DELAY = 1,    // SpawnTriggerParam seconds after the phase starts
    RM_SPAWN_WAVE_DELAY = 2,     // SpawnTriggerParam seconds after the group before it spawned
    RM_SPAWN_SHIPS_LEFT = 3,     // when SpawnTriggerParam ships of the groups before it are left
};

// The target ships' EndTriggerMode: the trigger the vignette machine arms for the end.
enum RmEndTriggerMode
{
    RM_END_NONE = 0,
    RM_END_TIMER = 1,           // CRmTimerTrigger
    RM_END_SHIP_COUNT = 2,       // CRmShipCountTrigger
    RM_END_SHIP_HEALTH = 3,      // CRmShipHealthTrigger
};

// RmLootSpawn::Kind / CRmLootRecord::Kind (the generator sets them).
enum RmLootKind
{
    RM_LOOT_BONUS = 1,        // a bonus loot of the group (PickRmBonusLoot)
    RM_LOOT_CRITICAL = 2,     // the block's critical loot (PickCriticalLoot)
};

// CRmShipSpawn::ShipKind / CRmShipRecord::Kind: the first ship of a block with a target ship is
// the big ship (objective RM_OBJ_KILL_BIG_SHIPS), every other ship a defensive one (RM_OBJ_KILL_SHIPS).
enum RmShipKind
{
    RM_SHIP_KIND_DEFENSIVE = 1,
    RM_SHIP_KIND_BIG = 2,
};

// One loot object of a vignette: a MissionLoot and the fields below.
struct RmLootSpawn : public MissionLoot
{
    // RmLootKind, 0 until the generator sets it. CountCriticalLoot and the vignette offer's
    // GetTextParam count the critical loot's units and take its CriticalLoot.
    int Kind = 0;
    int CriticalLootMode = 0;                   // RmCriticalLootMode
    // The critical loot record (GetTextParam appends its Name as a loot).
    RmCriticalLoot const* CriticalLoot = nullptr;
};

// One ship of a vignette ship group.
class CRmShipSpawn : public CMissionShip
{
public:
    CRmShipSpawn();
    ~CRmShipSpawn() override;

    MsnNpc Npc;
    // The vignette offer's TargetName on the target ship, else null. Set by the generator for
    // the first ship of a block with RM_SHIP_KIND_BIG (only the assassinate path passes a
    // name). ReleaseTargetName keeps the name reserved while one ship carries it.
    NpcNameParams* TargetName = nullptr;
    int TargetFlags = 2;                        // RM_RECORD_FLAG_TARGET = required kill target, 0 = optional
    int ShipKind = RM_SHIP_KIND_DEFENSIVE;         // RmShipKind
    std::vector<RmLootSpawn> Loot;
};

// One ship group of a vignette, filled by the generator from a ship block.
struct RmShipGroup
{
    RmShipGroup();

    unsigned char Required = 1;                // from the ship block
    unsigned char Spawned = 0;                 // set to 1 by SpawnShipGroup (read by ReleaseTargetName)
    unsigned char ClearPriorTargets = 0;       // from the ship block
    int SpawnTriggerMode = RM_SPAWN_DEFAULT;      // RmSpawnTriggerMode, from the ship block
    int SpawnTriggerParam = -1;                 // seconds or remaining ship count, from the ship block
    CSystemInfo* System = nullptr;              // FindSystemInfo(query DestSys)
    Matrix Orientation;                        // identity
    Vector Position;                            // the objective position
    float Attitude = -2.0f;                     // -2.0 = none; 0.9 friendly / -0.9 hostile
    FixedString<0x30> Name;                         // arrival solar nickname (read by SpawnShipGroup)
    int ArrivalObjID = 0;                       // fallback arrival dock object ID
    int ArrivalDockIndex = -1;                  // arrival dock hardpoint index
    IDString Formation;                        // CreateID("transport_liberty")
    std::vector<CRmShipSpawn> Ships;
    unsigned int Serial;
};

// The serial of the last ship group built (RmShipGroup's constructor).
extern unsigned int g_RmShipGroupSerial;

// One solar of a vignette: the MissionSolar part as the [MsnSolar] template, then the fields
// below.
struct RmSolarSpawn : public MissionSolar
{
    RmSolarSpawn() = default;

    // The solar's attitude towards the players (-2.0 = none; the generator sets -0.9).
    // SpawnSolar sets it with pub::Reputation::SetAttitude and keeps it in the record's
    // Attitude.
    float Attitude = -2.0f;
    RmKillableSolar const* Arch = nullptr;     // KillableSolars entry
    int SolarType = -1;                         // g_RmSolarTypes value
    unsigned int DestSys = 0;                   // the mission system
    // RmRecordFlags, the record's Flags. The generator sets RM_RECORD_FLAG_TARGET for a solar
    // the player must kill ("pk_" flags), 0 otherwise.
    int ModeFlag = RM_RECORD_FLAG_INVINCIBLE;
    // SetInvincible's max HP loss when ModeFlag has RM_RECORD_FLAG_INVINCIBLE (SpawnSolar).
    float MaxHPLoss = 0.0f;
    // SetInvincible's third argument (SpawnSolar).
    unsigned char PlayerCanDamage = 0;
    int Hitpoints = -1;
    std::vector<RmLootSpawn> Loot;
};

// Ship component: the vignette offer's Ships, its hostile and friendly ship groups.
class CRmShipComponent : public CRmOfferComponent
{
public:
    CRmShipComponent() = default;
    ~CRmShipComponent() override;

    // Listeners RM_TARGET_PLAYERS_IN_RANGE / RM_TARGET_PLAYERS_OUT_OF_RANGE around player's
    // ship; everything else is the base's machine call.
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState* player) override;

    std::vector<RmShipGroup> Groups;
    // The objective position. The original's constructors leave it unset; here it starts
    // at 0.
    Vector Position = {};
};

// Target ship component: the vignette offer's TargetShips, the assassination target's group.
// The generator fills it as a CRmShipComponent.
class CRmTargetShipComponent : public CRmShipComponent
{
public:
    CRmTargetShipComponent() = default;
    ~CRmTargetShipComponent() override;

    RmEndTriggerMode EndTriggerMode = RM_END_NONE;
    int EndTriggerParam = -1;                   // seconds / ship count / health percent
};

// Solar component: the vignette offer's Solars.
class CRmSolarComponent : public CRmOfferComponent
{
public:
    CRmSolarComponent() = default;
    ~CRmSolarComponent() override;

    // The ship component's ResolveLine with two differences: RM_TARGET_PLAYERS_IN_RANGE keeps
    // squared distance <= 1e8 (not <), and without player the machine is asked for the
    // listeners (speaker false; the ship component passes true).
    bool ResolveLine(bool speaker, CRmLine* line, CRmRuntimeMachine* machine,
                     CContentPlayerState* player) override;

    // The objective position. The original's constructor leaves it unset; here it starts
    // at 0.
    Vector Position = {};
    std::list<RmSolarSpawn> Solars;
};

// ---------------------------------------------------------------------------------------
// The vignette offer: the base offer with its four components and the target's name.
// ---------------------------------------------------------------------------------------
class CRmVignetteOffer : public CRmOffer
{
public:
    explicit CRmVignetteOffer(RmMachineType inMachineType);
    // ReleaseTargetName, then the members.
    ~CRmVignetteOffer() override;

    // The base offer's parameters first, then RM_TEXT_PARAM_BIG_SOLAR,
    // RM_TEXT_PARAM_OTHER_SOLAR, RM_TEXT_PARAM_CRITICAL_LOOT, RM_TEXT_PARAM_TARGET_FULL_NAME and
    // RM_TEXT_PARAM_TARGET_ZONE.
    bool GetTextParam(int param, FmtStr* out) override;

    // The mission-wide part: the comm sequences of the path (the generator fills
    // Conversations; the destroy solars filter activates it) and the objectives that belong
    // to no target component (BuildObjectives: the guide and return-to-battle objectives),
    // which the vignette machine reads back.
    CRmOfferComponent General;
    CRmTargetShipComponent TargetShips;
    CRmSolarComponent Solars;
    CRmShipComponent Ships;
    NpcNameParams TargetName;                  // the target's name (assassinate filter)

private:
    // The target's name goes back to its faction's name pools unless a ship still carries
    // it.
    void ReleaseTargetName();
    // Over groups' ships, each critical loot (RM_LOOT_CRITICAL) sets *outLoot and adds its
    // units to *inOutCount; a ship's loot scan stops once the count exceeds 1.
    void CountCriticalLoot(std::vector<RmShipGroup> const* groups,
                           RmCriticalLoot const** outLoot, int* inOutCount) const;
};
