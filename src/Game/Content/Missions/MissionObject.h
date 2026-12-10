// The mission object base class: the mission's ships, solars, loot and players, filled from
// the [Msn*] sections of a mission ini. The objectives are declared in MissionObjective.h and
// the NN path in MissionNNPath.h, which includes MissionObjective.h; the members need both.
//
// Derived by the script mission CMissionScript -> GenericMission / Mission_01a..13
// (StoryMissions.cpp), and by DestroyMission. The implementation is MissionObject.cpp, MissionPlayer.cpp,
// MissionObjectSpawn.cpp, MissionObjectLoad.cpp and MissionObjective.cpp, with save and snapshot
// in MissionObjectSave.cpp; MissionNNPath.cpp holds the NN path.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "Guides/Guides.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "ObjListDirective.h"
#include "MissionNNPath.h"      // NNPathLeg; MissionOwnedObjectiveList through MissionObjective.h
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Server/SpaceObjInfo.h"
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct ObjectDestroyedMessage;  // Server/GameObjectEvents.h (OBJECT_DESTROYED)
class CContentGuide;            // Guides.h: the refcounted guide of a mission ship slot
class CObjListDirective;        // ObjListDirective.h
class CMetaBehavior;            // Guides.h ([MetaBehavior] object)
class CRandEncParams;           // RandomEncounters.h (random encounter parameters)
class CRandEncPopulator;        // RandomEncounters.h (random encounter populator)
struct CContentPlayerState;
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// [Msn*] records, filled by CMissionObject::LoadMission.
// ---------------------------------------------------------------------------------------

// MissionDirectiveList (the ref-owning [ObjList] directive list of CMissionShip::Directives and
// CMissionObject::ObjLists) lives in ObjListDirective.h.

// A [MetaBehavior] list holding one reference on each object: the value of
// CMissionObject::MetaBehaviors. The reference handling is the same as MissionDirectiveList's.
class MissionMetaBehaviorList
{
public:
    MissionMetaBehaviorList() = default;
    // The elements copied, each AddRef'ed.
    MissionMetaBehaviorList(MissionMetaBehaviorList const& other);
    MissionMetaBehaviorList& operator=(MissionMetaBehaviorList const&) = delete;
    // Release every element, then erase them.
    ~MissionMetaBehaviorList();

    std::list<CMetaBehavior*> Items;
};

// "cargo = good, count" of a mission ship: an element of CMissionShip::Cargo.
struct MissionShipCargo
{
    unsigned int GoodID;                              // pub::GetGoodID of value 0
    int Count;                                        // value 1, read as a float and truncated
};

// One ship of a [MsnShip]/[MsnFormation] record: an element of MissionShipGroup::Ships.
class CMissionShip
{
public:
    // The template that LoadMissionShipValues appends.
    CMissionShip();
    // Member-wise: the label list and the cargo copied, the directives and the guide AddRef'ed.
    CMissionShip(CMissionShip const& other);
    // The old directives and guide released.
    CMissionShip& operator=(CMissionShip const& other);
    // The body releases and clears the guide; then the members die.
    virtual ~CMissionShip();

    FixedString<0x30> Nickname;                           // the record's "nickname"
    IDString NpcID;                                  // "npc" (its [NPC] block in CMissionObject::MissionNpcs)
    std::list<unsigned int> LabelIDs;                 // CreateID of the nickname and labels
    unsigned char Jumper;                            // "jumper" (read on NPC_SHIP_CREATED)
    // "jumper" as well; the save writes it as "original_jump_flag" and OBJECT_DESTROYED copies
    // it back into Jumper.
    unsigned char OriginalJumpFlag;
    // The ship's [ObjList] priority (template 0): SnapshotMissionObjects stores the NPC's
    // priority, the save writes "ol_priority", SpawnMissionShipGroup hands it to the NPC ship
    // parameters.
    int Priority;
    unsigned char RandomName;                        // "random_name"
    IDString InitObjectives;                         // "init_objectives" (when InitMetaBehavior is empty)
    MissionDirectiveList Directives;                 // set by the snapshot and the save load; LoadMission leaves it empty
    IDString InitMetaBehavior;                       // "init_metabehavior" (when InitObjectives is empty)
    // The refcounted guide. SnapshotMissionObjects copies an NPC ship's guide here.
    ContentGuideHandle Guide;
    std::vector<MissionShipCargo> Cargo;             // "cargo"
    int HitPoints;                                    // "hit_points" (-1)
    int OriginalHitPoints;                            // "hit_points" initial value (-1), restored on respawn
    float Radius;                                     // "radius" (7.0f); "arrival_obj" zeroes it
};

// One [MsnShip] or [MsnFormation] section: an element of CMissionObject::MissionShips, filled by
// LoadMissionShipValues. A [MsnShip] keeps its one ship slot; a [MsnFormation] drops its own slot
// ("formation" / "ship" keys) and takes a copy of the first slot of each [MsnShip] named by
// "ship", whose record then leaves the list.
struct MissionShipGroup
{
    MissionShipGroup();

    FixedString<0x30> Nickname;                           // "nickname"
    CSystemInfo* System;                              // "system" (only when found)
    Matrix Orientation;                              // "orientation"
    Vector Position;                                  // "position"
    float RelPosHeading;                              // "rel_pos" value 0 in radians
    FixedString<0x30> RelPosObj;                          // "rel_pos" value 1
    float RelPosRange;                                // "rel_pos" value 2 (2500.0f)
    unsigned char RelPos;                            // set by "rel_pos"
    unsigned char OrientationFlag;                       // set by "orientation"
    FixedString<0x30> ArrivalObj;                         // "arrival_obj" value 0
    // The SpaceObj the ships launch from (0 at first): SpawnMissionShipGroup hands it to
    // CreateNpcShips as the dock target; SnapshotMissionObjects stores the jump gate of a
    // jumper that is out of every system; the save writes it as "arrival_obj = %u" in place of
    // the position and orientation when (id & ID_VALUE_MASK) != 0.
    unsigned int ArrivalObjID;
    int ArrivalDockIndex;                             // "arrival_obj" value 1 (-1)
    IDString Formation;                              // "formation" (transport_liberty)
    std::vector<CMissionShip> Ships;
};

// One [MsnLoot] section: an element of CMissionObject::MissionLoots. LoadMission appends a fresh
// record and the keys then write it in place.
struct MissionLoot
{
    // The template LoadMission appends.
    MissionLoot();

    bool HasLabel(unsigned int const* labelID) const;

    FixedString<0x30> Nickname;                           // "nickname"
    unsigned int SpaceObjID;                          // the spawned loot, 0 until then
    unsigned int Spawned;                            // 1 once created (SpawnMissionLoot), 2 after OBJECT_DESTROYED
    // archetype -> EquipArchID, string_id -> NameID, velocity, position, orientation,
    // angular_velocity, equip_amount -> Units, health -> HitPtsScale.
    pub::SpaceObj::LootInfo Info;
    FixedString<0x30> RelPosObj;                          // "rel_pos_obj"
    Vector RelPosOffset;                              // "rel_pos_offset"
    unsigned char RelPos;                            // set by "rel_pos_obj"
    // The original has a dword here that the LoadMission template zeroes; nothing reads it.
    std::list<unsigned int> LabelIDs;                 // CreateID of the nickname and labels
    // SUBOBJ_ID_NONE at first; CMissionScript stores the sub-object id of a LOOT_ACQUIRED here.
    unsigned short SubObjID;
    // "can_jettison" stored inverted.
    unsigned char CannotJettison;
};

// One [MsnSolar] section: an element of CMissionObject::MissionSolars. LoadMission appends a
// fresh record; the keys write it in place.
struct MissionSolar
{
    // The template LoadMission appends.
    MissionSolar();

    bool HasLabel(unsigned int const* labelID) const;

    unsigned int SpaceObjID;                          // the spawned solar, 0 until then
    // 1 once created (SpawnMissionSolarRecord), 0 again when the mission's objects are destroyed
    // (DestroyMissionObjects), 2 when the solar left space (OBJECT_DESTROYED).
    unsigned int Spawned;
    pub::AI::Personality PilotPersonality;                 // "pilot" (GetPilotPersonality)
    unsigned char Pilot;                             // 1 when the pilot was found
    float Radius;                                     // "radius" (default 150.0f)
    FixedString<0x30> Nickname;                           // "nickname"
    Matrix Orientation;                              // "orientation"
    Vector Position;                                  // "position"
    unsigned int ArchetypeID;                         // "archetype" (pub::GetNicknameID)
    unsigned int SystemID;                            // "system" (pub::GetSystemID)
    unsigned int LoadoutID;                           // "loadout" (pub::GetLoadoutID)
    int VibeGroupID;                                  // SolarInfo::VibeGroupID (template -1)
    unsigned int Faction;                             // "faction" reputation group (-1)
    unsigned int BaseID;                              // "base" (pub::GetBaseID)
    unsigned int VoiceID;                             // "voice" (pub::GetVoiceID)
    unsigned int CostumeID;                           // solar costume ID (template 0)
    std::list<unsigned int> LabelIDs;                 // CreateID of the nickname and labels
    Costume SpaceCostume;                             // "costume" (ParseSpaceCostume)
    FmtStr Name;                                      // "string_id" (BeginMadLib / EndMadLib)
    unsigned char Visit;                              // "visit = unknowable" -> 0x80
};

// One formation arm of a [MsnRandEnc]: an element of MissionRandEnc::Arms. Built by
// AttachRandEncNpc, read by FindRandEncFormationNpc.
struct MissionRandEncArm
{
    IDString Name;                                   // CreateID("%s_frm%d")
    unsigned int FormationRef;                        // the NPC ship's formation id
    unsigned int ID;                                  // the same CreateID, added to the NPC's label ids
    std::list<unsigned int> MemberIDs;                // SpaceObj ids of the arm's ships
};

// One [MsnRandEnc] section: an element of CMissionObject::RandEncs (LoadMission fills a local
// record and copies it into the list). The record holds one reference on each of its two
// random-encounter objects.
struct MissionRandEnc
{
    // The local template record of LoadMission.
    MissionRandEnc();
    // The handle copies AddRef Params and Populator.
    MissionRandEnc(MissionRandEnc const& other) = default;
    MissionRandEnc& operator=(MissionRandEnc const&) = delete;
    // Populator, then Params, then the arms. The original also nulls each handle; RefHandle
    // does not (the record is dead at that point).
    ~MissionRandEnc() = default;

    FixedString<0x20> Nickname;                           // "nickname" (at most 0x20 chars)
    unsigned char Enabled;                           // 0 at first; Act_EnableEnc / Act_DisableEnc
    IDString NicknameID;                             // CreateID of "nickname"
    unsigned int FormationIndex;                      // "%s_frm%d" counter (AttachRandEncNpc)
    std::list<MissionRandEncArm> Arms;
    RefHandle<CRandEncParams> Params;                // "encounter_type" (CreateRandEncParams)
    RefHandle<CRandEncPopulator> Populator;          // "encounter_type" (CreateRandEncPopulator)
    // Ships of the encounter created so far (AttachRandEncNpc); zeroed when the encounter
    // triggers (NotifyRandEncs) and when all of them exist.
    unsigned int NpcCount;
};

// One entry of CMissionObject::Jumpers. A mission ship with "jumper" set follows the player
// through jump gates / holes: NPC_SHIP_CREATED appends {npc, JUMPER_IN_SYSTEM}, Act_Jumper
// appends / unlinks it. OnShipJump takes the NPC out of its system with JUMPER_WAITING_FOR_TIMER
// (the player jumped) or JUMPER_JUMPED_ALONE (the NPC jumped on its own). UpdateJumpers brings
// the waiting NPCs in through the gate, PlaceJumpersAtLaunch places the others next to the
// launching object; both set JUMPER_IN_SYSTEM again. The mission destructor deletes an NPC whose
// state is not JUMPER_IN_SYSTEM (it is out of every system then, so no system owns it).
// MissionJumper::State (see above).
enum MissionJumperState
{
    JUMPER_IN_SYSTEM = 0,           // in the mission's system
    JUMPER_JUMPED_ALONE = 1,        // the NPC jumped on its own; placed at the launch object
    JUMPER_WAITING_FOR_TIMER = 2,    // the player jumped; brought in once the jump timer passes
};

struct MissionJumper
{
    CContentNpcShip* Npc;
    int State;                                        // MissionJumperState
};

// One formation of a random encounter to create again after a load / player respawn: an
// element of CMissionObject::RandEncRespawns. Written by SnapshotMissionObjects (one record per
// formation group of live encounter ships) and LoadMissionSave ([MsnRandEncSave]); saved by
// SaveMission; read by RespawnMissionObjects, which hands it to the encounter's
// CRandEncParams::SpawnFormation.
struct MissionRandEncRespawn
{
    // The template of SnapshotMissionObjects. The original leaves Priority unset (every writer
    // stores it); here it starts at 0.
    MissionRandEncRespawn();

    IDString EncounterID;                            // the [MsnRandEnc] NicknameID
    // The NPC ships' formation id (the formation group they were created in); ships of one
    // group add to the same record.
    unsigned int FormationRef;
    Transform Placement;                             // SpawnFormation's placement
    int Count;                                        // SpawnFormation's ship count
    // SpawnFormation's per-ship classes: one {ship's class ids, 1.0f} per ship.
    std::list<RandEncShipChoice> Choices;
    std::list<FixedString<0x30>> Names;                   // SpawnFormation's ship names
    MissionDirectiveList Directives;                 // released by the destructor
    // The leader's guide, a raw pointer: the snapshot stores it without AddRef, a copy copies
    // the pointer and the destructor never releases it. The save writes its [MetaBehavior] line.
    CContentGuide* Guide;
    int Priority;                                     // SpawnFormation's priority ("ol_priority")
    int HitPoints;                                    // the leader's hit points ("hit_pts")
};

// The mission's record of one player in CMissionObject::Players: the player's objectives and
// the clones last sent. GetOrCreatePlayer creates it.
class CMissionPlayer
{
public:
    // The objective list's Owner is set to this last.
    CMissionPlayer(unsigned int inPlayerID, CMissionObject* inMission);
    // The body deletes the sent objectives, then the members die.
    virtual ~CMissionPlayer();
    // Sets m_ForceResendObjectives; a false value deletes the sent objectives.
    virtual void SetForceResendObjectives(bool value);
    // Returns m_ForceResendObjectives.
    virtual bool GetForceResendObjectives();

    // Send the player's objective list (pub::Player::SetMissionObjectives).
    void SendObjectives();
    // Delete the objectives.
    void ClearObjectives();
    // Send a list holding only a new NNOBJ_TEXT objective (Type 0x89) in place of
    // the current objectives, then restore clones of them.
    void SendPlaceholderObjective();

    unsigned int GetPlayerID() const { return m_PlayerID; }
    MissionOwnedObjectiveList const& GetObjectives() const { return m_Objectives; }
    MissionOwnedObjectiveList& GetObjectives() { return m_Objectives; }
    bool IsTradelanePathChecked() const { return m_TradelanePathChecked != 0; }
    void MarkTradelanePathChecked() { m_TradelanePathChecked = 1; }
    void ClearTradelanePathChecked() { m_TradelanePathChecked = 0; }

private:
    unsigned int m_PlayerID;
    MissionOwnedObjectiveList m_Objectives;                // Owner = this
    CMissionObject* m_Mission;
public:
    CContentPlayerState* PlayerState;
private:
    unsigned char m_TradelanePathChecked;                  // checked once per tradelane ride (0 at first)
    unsigned char m_ForceResendObjectives;                 // bypasses the m_SentObjectives dedup
    MissionOwnedObjectiveList m_SentObjectives;            // clones kept by SendObjectives; Owner null
};

// One [Invulnerables] row of CMissionObject::Invulnerables: the object's nickname, the most hit
// points it may lose and whether the player can damage it.
struct MissionInvulnerable
{
    FixedString<0x30> Nickname;
    float MaxHPLoss;
    unsigned char PlayerCanDamage;
};

// One attitude between two mission parties: an element of CMissionObject::VibeInfos.
// SnapshotVibeInfos takes the attitude of A towards B for every pair of live mission NPCs /
// spawned solars / the player / the SolarReps reputations; ApplyVibeInfos (SPACE_ENTER) sets them
// again after the player respawns. A party is named by its mission label (resolved with
// GetLabelObjectID), or, with an empty name, given by its reputation. The save writes
// "vibe = %s, %s, %u, %u, %f" ("empty" for an empty name).
struct MissionVibeInfo
{
    FixedString<0x30> ObjectA;
    FixedString<0x30> ObjectB;
    int RepA;                                             // used when ObjectA is empty
    int RepB;                                             // used when ObjectB is empty
    float Attitude;                                       // A towards B
};

// pub::SpaceObj::GetType(objID) succeeds and the type has a bit of OBJ_SOLAR_NO_WAYPOINT_MASK
// set. GetSolarID passes the second argument; it is never read.
bool __cdecl IsSpaceObjTypeSet(unsigned int objID, CSystemInfo* unused);
// pub::Reputation::GetAttitude of fromID's reputation towards toID's (pub::SpaceObj::GetRep of
// each) into *outAttitude; true when GetAttitude returned 0.
bool __cdecl GetSpaceObjAttitude(unsigned int fromID, unsigned int toID, float* outAttitude);

// Mission constants read outside MissionObject.cpp (defined there).
extern unsigned int const ID_LOCAL_OBJECTIVE;           // CreateID("LOCAL_OBJECTIVE")
extern FixedString<0x30> const PLAYER_LABEL;               // "Player"
extern unsigned int const ID_MISSION_RANDOM_ENCOUNTER;   // CreateID("Mission_Random_Encounter")

// The base of every mission controller (see the file comment).
class CMissionObject : public IDLL
{
public:
    // The original reads parms only for the allocator byte of the containers; here it is unused.
    CMissionObject(unsigned int const* inControllerID, void const* parms);
    ~CMissionObject() override;

    void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    // The player's record in Players, created on first use.
    virtual CMissionPlayer* GetOrCreatePlayer(unsigned int inPlayerID);
    // The player's record in Players, or null.
    virtual CMissionPlayer* FindPlayer(unsigned int inPlayerID);
    // Drop the record (objectives, resend, erase, delete).
    virtual void RemovePlayer(CMissionPlayer* player);
    // FindPlayer, then RemovePlayer.
    virtual void RemovePlayerByID(unsigned int inPlayerID);
    // The first record of Players in key order, or null.
    virtual CMissionPlayer* GetFirstPlayer();

    // Each of these four returns 0.
    virtual int Slot07();
    virtual int GetTargetSystemID();
    virtual int GetJumpPreference();
    virtual int Slot10();
    // Replace the NNOBJ_PATH run of list (the first NNOBJ_PATH node and the NNOBJ_PATH nodes
    // after it) by two objectives per NN_PATH_LEG_TRADE_LANE leg / one per NN_PATH_LEG_FLIGHT
    // leg of legs, inserted before *where (list's begin when null). Empty legs just drop the
    // run; an unchanged first leg point (every axis within 1.0 squared) keeps the list and
    // returns false.
    virtual bool BuildPathObjectives(CSystemInfo* system, std::list<NNPathLeg>* legs,
                                     MissionObjectiveList* list, int firstIDs, int legIDs,
                                     int targetIDs, unsigned int targetObjectID, int firstType,
                                     int legType, int targetType,
                                     std::list<CMissionObjective*>::iterator const* where);
    // FailOnPlayerDeath, FailOnSoloPlayerDeath and Slot17 return true, the others false.
    virtual bool FailOnPlayerDeath();
    virtual bool FailOnGroupMemberDeath(unsigned int arg);
    virtual bool FailOnSoloPlayerDeath();
    virtual bool FailOnPlayerLeave();
    virtual bool FailOnGroupMemberLeave(unsigned int arg);
    virtual bool Slot17();
    // PlayerID = inPlayerID, PlayerState = its FindContentPlayerState.
    virtual void SetPlayer(unsigned int inPlayerID);
    // The objective resend timer (BASE_EXIT / HEARTBEAT / SPACE_ENTER; the CMissionScript
    // override calls it).
    virtual void UpdateObjectiveTimer(pub::Controller::Message messageID, void const* messageParms);
    // No-op.
    virtual void Slot20(unsigned int arg0, unsigned int arg1);
    // The message body (CMissionScript overrides it and calls this one directly).
    virtual void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms);
    // Remove every player, clear the mission tables, PendingDestroy = 1.
    virtual void EndMission();
    // The CMissionScript override calls it last.
    virtual void OnMissionSucceed();
    // The CMissionScript override calls it last.
    virtual void OnMissionFail();
    // Read the mission ini's object sections ([MsnLoot], [MsnSolar], [MsnShip]/[MsnFormation],
    // [MsnRandEnc], [ObjList], [MetaBehavior], [Dialog], [Mission], [NNObjective]); the
    // CMissionScript override calls it first.
    virtual void LoadMission(INIReader* reader);
    // -1 (the CMissionScript override maps FAIL/SUCCEED/NO_STATE).
    virtual int MissionStateFromName(char const* name);
    // "NOT_IMPLEMENTED".
    virtual char const* MissionStateToName(int state);
    // No-op (CMissionScript overrides it). The argument is an NpcSystemEnterMessage: UpdateJumpers
    // and PlaceJumpersAtLaunch pass the arrival of a jumper.
    virtual void OnNpcSystemEnter(void const* parms);

    // SpaceObj id of a mission label ("Player" = the player's ship), or 0.
    unsigned int GetLabelShipID(FixedString<0x30> const* label);
    // Live NPC object by nickname, else FindFormationNpc.
    CContentNpcShip* FindNpcByName(FixedString<0x30> const* label);
    // First usable NPC of the MissionShips record named label, else FindRandEncFormationNpc.
    CContentNpcShip* FindFormationNpc(FixedString<0x30> const* label);
    // First usable NPC of the random-encounter formation named label.
    CContentNpcShip* FindRandEncFormationNpc(FixedString<0x30> const* label);
    // Ship (GetLabelShipID), else loot (GetLootID), else solar (GetSolarID).
    unsigned int GetLabelObjectID(FixedString<0x30> const* label);
    // Spawned loot id by nickname (case-sensitive), or 0.
    unsigned int GetLootID(FixedString<0x30> const* label);
    // Spawned solar id by nickname, else the universe nickname id if it
    // names a live object.
    unsigned int GetSolarID(FixedString<0x30> const* label);
    // The NpcObjects entry whose SpaceObj id is *id, or null.
    CContentNpcShip* FindNpcByID(unsigned int const* id);
    // The MissionLoots record whose spawned id equals *spaceObjID, or null.
    MissionLoot* FindLootByID(unsigned int const* spaceObjID);
    // The first ship slot of any MissionShips record whose nickname matches
    // (stricmp), or null.
    CMissionShip* FindMissionShip(FixedString<0x30> const* nickname);
    // The costume of a mission ship (its "npc" block in MissionNpcs) or, when no ship has that
    // nickname, of the [MsnSolar] named so (its SpaceCostume); null when neither.
    Costume* GetMissionCostume(FixedString<0x30> const* nickname);
    // The MissionSolars record whose SpaceObjID is *objID, or null.
    MissionSolar* FindSolarByID(unsigned int const* objID);
    // The nickname of the mission object with SpaceObj id *objID: an NPC (NpcObjects), a solar
    // (MissionSolars), "Player" for the player's ship, a loot (MissionLoots); empty when none.
    FixedString<0x30> GetMissionObjectName(unsigned int const* objID);
    // pub::Player::MarkObj(player, objID, mode); mode 0 drops name from MarkObjNames, mode 1
    // adds it when absent, any other mode returns false. Returns false when MarkObj failed, true
    // otherwise (and without a player).
    bool MarkMissionObject(unsigned int objID, int mode, FixedString<0x30> name);
    // The Jumpers entry whose NPC nickname equals nickname (strcmp), or null.
    MissionJumper* FindJumperNpc(FixedString<0x30> const* nickname);
    // HandleMissionMessage's OBJECT_DESTROYED case: the NPC's ship slot gets its jumper flag
    // back, the jumper entry, random-encounter arm, system mission object, NPC or solar / loot
    // record and label entries of the destroyed SpaceObj go, then the player and group-member
    // death fail tests on the owning player.
    void OnObjectDestroyed(ObjectDestroyedMessage const* destroyed);
    // HandleMissionMessage's FORMATION_LEADER_CHANGED case: when the old leader is an NPC of
    // this mission, a visible rep_inst objective that names the new leader renumbers every
    // player's objectives.
    void OnFormationLeaderChanged(pub::Controller::FormationLeaderChangedMessage const* changed);
    // HandleMissionMessage's NPC_SHIP_CREATED case (messageParms = {npc}): an NPC of this mission
    // is marked ([MarkObj]), becomes a jumper, joins its random encounter and its labels go into
    // the label multimap.
    void OnNpcShipCreated(void const* messageParms);
    // SHIP_LEFT_SYSTEM with the ship that left: the player's ship -> its jump target into
    // JumpSystemID / JumpGateID and every JUMPER_IN_SYSTEM jumper leaves its system
    // (JUMPER_WAITING_FOR_TIMER); a mission NPC -> its jumper entry (by nickname) leaves its
    // system (JUMPER_JUMPED_ALONE).
    void OnShipJump(unsigned int const* shipID);
    // HEARTBEAT with the frame time: while a jump is pending and the timer has not passed
    // JumpDelay, add deltaTime; else bring every JUMPER_WAITING_FOR_TIMER jumper in through
    // JumpGateID in JumpSystemID (OnNpcSystemEnter with {npc id, system id}) and reset the wait.
    void UpdateJumpers(float deltaTime);
    // SPACE_ENTER: spawn the RespawnShips records again (hit points reset unless keepHitPoints)
    // and the RandEncRespawns formations (the matching [MsnRandEnc]'s SpawnFormation), give the
    // first ship of each record its guide or directives, then empty both lists.
    void RespawnMissionObjects(bool keepHitPoints);
    // PLAYER_SAVE and SPACE_EXIT (MissionObjectSave.cpp): rebuild the respawn lists from the
    // live objects - RespawnShips one [MsnShip] record per live mission ship / formation (its
    // ships' hit points, priority, guide or directives, the leader's place when it is in the
    // player's system), RandEncRespawns one record per live random-encounter formation group,
    // RespawnSolars the spawned [MsnSolar]s of the player's system - then the attitudes
    // (SnapshotVibeInfos).
    void SnapshotMissionObjects();
    // (MissionObjectSave.cpp): VibeInfos rebuilt with the attitudes between the live mission
    // NPCs, the spawned solars of the player's system, the player and the SolarReps reputations.
    void SnapshotVibeInfos();
    // SPACE_ENTER (MissionObjectSave.cpp): pub::Reputation::SetAttitude for every VibeInfos row.
    void ApplyVibeInfos();
    // PLAYER_SAVE (MissionObjectSave.cpp): the [MsnShipSave] / [MsnWingSave] /
    // [MsnRandEncSave] / [MsnSolarSave] / [MarkObj] / [Invulnerables] / [Decloaked] /
    // [MsnVibeInfo] sections and the first player's [NNObjective]s.
    void SaveMission(FILE* file);
    // PLAYER_SAVE (MissionObjectSave.cpp): one [RandomEncounter] section per RandEncs record
    // (its Params' Dump).
    void SaveRandEncs(FILE* file);
    // PLAYER_LOAD (MissionObjectSave.cpp): the save's sections back into RespawnShips /
    // RandEncRespawns / RandEncs / RespawnSolars / MarkObjNames / Invulnerables /
    // DecloakedNames / VibeInfos (the reader reset first).
    void LoadMissionSave(INIReader* reader);
    // (MissionObjectSave.cpp): the values of one [RandomEncounter] section.
    void LoadRandEncsSave(INIReader* reader);
    // (MissionObjectSave.cpp): the "vibe" rows of [MsnVibeInfo].
    void LoadVibeInfos(INIReader* reader);
    // (MissionObjectSave.cpp): the first MissionShips record whose nickname or one of whose
    // ships' nickname is nickname (stricmp), or null.
    MissionShipGroup* FindMissionShipGroup(FixedString<0x30> const* nickname);
    // The formation sort's comparator: both ships' NPCs exist (FindNpcByName) and a's formation
    // slot is below b's (signed).
    bool IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b);
    // SYSTEM_ENTER (SystemID the system entered, ArrivalObjID the object the player arrives
    // at): every JUMPER_JUMPED_ALONE jumper is placed next to that object (OBJ_JUMP_GATE: 700
    // above it; OBJ_JUMP_HOLE: at it; else at the player's ship, GetEmptyPos selection 3),
    // relocated into the system, loses its directives, OnNpcSystemEnter gets {npc id, system id,
    // object id}, JUMPER_IN_SYSTEM; a JUMPER_WAITING_FOR_TIMER jumper sets JumpPending.
    void PlaceJumpersAtLaunch(pub::Controller::SystemEnterMessage const* systemEnter);
    // OBJECT_DESTROYED: per [MsnRandEnc], the first arm holding *objID loses it (an arm left
    // empty is erased); a record without arms resets its arm counter.
    void RemoveRandEncMember(unsigned int const* objID);
    // Unlink the first Jumpers entry whose NPC SpaceObj id is *objID
    // (the entry is freed, the NPC is not).
    void RemoveJumperNpc(unsigned int const* objID);
    // Offer the message to every enabled random encounter.
    void NotifyRandEncs(pub::Controller::Message messageID, void const* messageParms);
    // Attach a newly created NPC to its random-encounter formation.
    void AttachRandEncNpc(CContentNpcShip* const* npcParms);
    // Register a newly created NPC (NpcObjects, the [Invulnerables] and [Decloaked] rows).
    void RegisterNpc(CContentNpcShip* const* npcParms);
    // The mission object with SpaceObj id objID (NPC, solar or loot) carries the label
    // *labelID.
    bool HasObjectLabel(unsigned int objID, unsigned int const* labelID);

    // In every player's list, the first objective named *nicknameID gets Hidden =
    // !visible. True when any player had one.
    bool SetObjectiveVisible(unsigned int const* nicknameID, bool visible);
    // Every objective named *nicknameID gets Type = state; the sent ones
    // (index > -1) also go to pub::Player::SetMissionObjectiveState.
    void SetObjectiveState(unsigned int const* nicknameID, int state);
    // Delete every player's objectives and resend the empty lists.
    void ClearObjectives();
    // Every objective of every player hidden.
    void HideAllObjectives();
    // RenumberObjectives for every player id.
    void RenumberAllObjectives();
    // Renumber the visible objectives of the player (all but the first get Type
    // 10), the hidden ones index -1, then resend.
    void RenumberObjectives(unsigned int inPlayerID);
    // inPlayerID is in DockedPlayerIDs.
    bool IsPlayerDocked(unsigned int inPlayerID);
    // (callers Act_SpawnShip / SpawnShipRel / SpawnFormation, RespawnMissionObjects): one NPC
    // ship parameter block per ship slot of group (its [NPC] block: reputation from a generated
    // name or the individual_name, npc_ship_arch, costume / voice, placement, labels, cargo,
    // init_objectives / init_metabehavior), laid out by the record's formation, created in the
    // record's system or the player's (CSystemInfo::CreateNpcShips) with the arrival_obj solar as
    // dock target.
    void SpawnMissionShipGroup(MissionShipGroup* group);
    // (caller SpawnMissionSolar): create a [MsnSolar] record's solar in
    // the player's system (id = pub::GetNicknameID of its nickname; moved to an empty spot when
    // its place is taken; reputation from its name and faction; the faction's costume / voice
    // when it has none), then its pilot state, labels, [Invulnerables], [Decloaked], [MarkObj]
    // and the system record's mission objects. False without a player / system or when
    // CreateSolar fails.
    bool SpawnMissionSolarRecord(MissionSolar* solar);
    // (caller Act_SpawnLoot): create a [MsnLoot] loot in
    // the player's system (at rel_pos_obj + rel_pos_offset when set), then its labels and
    // [Invulnerables].
    void SpawnMissionLoot(MissionLoot* loot);
    // (callers Act_SpawnSolar, HandleMissionMessage with null):
    // SpawnMissionSolarRecord for every [MsnSolar] named name (stricmp), at placement when given
    // (the record's own transform restored afterwards); the last result.
    bool SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement);
    // Every MissionSolars record's Spawned = 0, then the player's system record destroys its
    // mission objects. Called from CMissionScript.
    void DestroyMissionObjects();

private:
    // LoadMission's [Mission] section: mission_title, mission_offer, reward, npc_ship_file.
    void LoadMissionHeaderValues(INIReader* reader);

public:
    unsigned int ControllerID;
    CContentPlayerState* PlayerState;                 // FindContentPlayerState(PlayerID), cached
    unsigned int PlayerID;
    unsigned int Reward;                              // cash split over the group by OnMissionSucceed (0 at first)
    float HeartbeatInterval;
    // "Trigger save pending". Act_Save sets it (CMissionScript keeps the trigger id) and
    // CMissionScript clears it after its PLAYER_SAVE. While set the CMissionScript save writes
    // [TriggerSave] instead of the scripts and HandleMissionMessage skips the object save.
    unsigned char TriggerSavePending;
    unsigned char PendingDestroy;

    std::list<MissionJumper> Jumpers;                // appended on NPC_SHIP_CREATED
    // pub::SpaceObj::GetJumpTarget of the gate the player's ship jumped through (OnShipJump):
    // the destination system and the exit gate. The original constructor leaves them unset;
    // here they start at 0.
    unsigned int JumpSystemID = 0;
    unsigned int JumpGateID = 0;
    // JumpPending: a JUMPER_WAITING_FOR_TIMER jumper waits (set by PlaceJumpersAtLaunch on
    // SYSTEM_ENTER); JumpTimer: the seconds since JUMP_IN_COMPLETE started the wait, -1.0f when
    // idle (UpdateJumpers brings the jumpers in once it passes JumpDelay).
    unsigned char JumpPending;                       // 0 at first
    float JumpTimer;                                  // -1.0f at first
    // The original has an IDString here that the constructor clears; nothing reads it.
    std::map<unsigned int, CMissionPlayer*> Players;

    FmtStr MissionTitle;                              // [Mission] "mission_title"
    FmtStr MissionOffer;                              // [Mission] "mission_offer"
    // (7 at first) The mission type byte - the Type argument of
    // pub::Player::SetMissionObjectives, the random mission's offer type (DestroyMission ctor,
    // RandomMissionDB completion counters).
    unsigned char MissionType;

    unsigned char Destroyed;
    float ObjectiveResendTimer;                       // UpdateObjectiveTimer adds the frame time
    // The original has a dword here that the constructor zeroes; nothing reads it.
    // Random-encounter formations to create again, consumed by RespawnMissionObjects
    // (SPACE_ENTER).
    std::list<MissionRandEncRespawn> RandEncRespawns;

    std::list<MissionRandEnc> RandEncs;             // [MsnRandEnc]

    // Live NPC objects by SpaceObj id (RegisterNpc inserts).
    std::map<unsigned int, CContentNpcShip*> NpcObjects;
    std::list<MissionShipGroup> MissionShips;
    std::list<MissionSolar> MissionSolars;
    std::list<MissionLoot> MissionLoots;
    // The players whose ship is docking or docked, for whom the ship's destruction is no
    // mission failure. HandleMissionMessage appends the player of the ship of every DOCK_EVENT
    // (a landing or a mooring) and erases it again on SPACE_ENTER and on PLAYER_LOGOUT and
    // GROUP_MEMBER_LEFT; OnObjectDestroyed then fails no mission for its ship, and
    // CMissionScript::OnObjectDestroyed does not end the mission.
    std::vector<unsigned int> DockedPlayerIDs;
    // Mission label id -> SpaceObj id of each object carrying it. Filled by NPC_SHIP_CREATED (the
    // NPC's label ids, from the ship slot's labels), SpawnMissionLoot and
    // SpawnMissionSolarRecord; read by AttachRandEncNpc (the random-encounter arm ids) and the
    // Cnd_/Act_ label queries.
    std::multimap<unsigned int, unsigned int> LabelObjects;
    // [ObjList] nickname id -> its directives.
    std::map<unsigned int, MissionDirectiveList> ObjLists;
    // [MetaBehavior] nickname id -> its objects (LoadMetaBehavior); SpawnMissionShipGroup hands
    // the first object of "init_metabehavior" to the NPC.
    std::map<unsigned int, MissionMetaBehaviorList> MetaBehaviors;
    // [MsnShip] records to spawn again, consumed by RespawnMissionObjects (SPACE_ENTER;
    // SpawnMissionShipGroup on each).
    std::list<MissionShipGroup> RespawnShips;
    // [MsnSolar] names to spawn again; PLAYER_LAUNCH spawns each (SpawnMissionSolar with no
    // placement) and empties the list.
    std::list<FixedString<0x30>> RespawnSolars;

    std::list<FixedString<0x30>> MarkObjNames;
    std::list<MissionInvulnerable> Invulnerables;
    std::list<FixedString<0x30>> DecloakedNames;

    // The attitudes taken by SnapshotVibeInfos / read by LoadVibeInfos, set again by
    // ApplyVibeInfos (SPACE_ENTER), saved as [MsnVibeInfo].
    std::vector<MissionVibeInfo> VibeInfos;
    // Solar reputations: CMissionScript appends pub::SpaceObj::GetSolarRep(obj) once each.
    std::vector<int> SolarReps;

    // The mission ini's [NPC] blocks by nickname id, inserted by the CMissionScript
    // LoadMission; GetMissionCostume reads the costume.
    std::map<unsigned int, MsnNpc> MissionNpcs;

    // The [Mission] npc_ship_file table (LoadNpcShipArchs).
    NpcShipArchMap NpcShipArchs;
    // (3 at first) Seconds the JUMPER_WAITING_FOR_TIMER jumpers wait (an int compared with
    // JumpTimer in UpdateJumpers).
    int JumpDelay;
};
