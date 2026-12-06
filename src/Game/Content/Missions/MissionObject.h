// The mission object base class: the mission's ships, solars, loot and players, filled from
// the [Msn*] sections of a mission ini. The objectives are declared in MissionObjective.h and
// the NN path in MissionNNPath.h, which includes MissionObjective.h; the members need both.
//
// Retail ctor FUN_06f0e3e0, vtable 06fb85d8 (29 slots, 0..28), object ends at +0x1b0. Derived
// in retail by the TU21 script mission (CMissionScript, ctor FUN_06eb75a0, vtable 06fb4710) ->
// GenericMission / Mission_01a..13 (StoryMissions.cpp), and by DestroyMission (TU27, ctor
// FUN_06eef3d0). The implementation is MissionObject.cpp, MissionPlayer.cpp,
// MissionObjectSpawn.cpp, MissionObjectLoad.cpp and MissionObjective.cpp, with save and snapshot
// in MissionObjectSave.cpp; MissionNNPath.cpp holds the NN path.
//
// Retail: Content.dll, TU38 (06f0e000-06f24080).

#pragma once

#include "Content/Content.h"
#include "Guides/Guides.h"             // ContentGuideHandle (mission ship slot +0x68)
#include "NPCs/ContentNpcShip.h"           // CContentNpcShip (TU43): the mission's NPC ships
#include "NPCs/NpcArchetypes.h"           // NpcShipArchMap (TU42): the mission's npc_ship_file table
#include "ObjListDirective.h"   // MissionDirectiveList (ref-owning directive list)
#include "MissionNNPath.h"      // NNPathLeg; MissionOwnedObjectiveList through MissionObjective.h
#include "Encounters/RandomEncounters.h"   // RandEncShipChoice (TU31): the +0x8c record's ship choices
#include "Core/ContentRef.h"          // RefHandle ([MsnRandEnc] Params / Populator)
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::LootInfo ([MsnLoot] record)
#include "Common/FLIDMaker.h"
#include "Server/Pub.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <list>
#include <map>
#include <vector>

class INIReader;
struct ObjectDestroyedMessage;  // Server/GameObjectEvents.h (controller message 0x39)
class CContentGuide;            // Guides.h (TU37): the refcounted guide of a mission ship slot
class CObjListDirective;        // ObjListDirective.h (TU40)
class CMetaBehavior;            // Guides.h (TU37 [MetaBehavior] object)
class CRandEncParams;           // RandomEncounters.h (TU31 random encounter parameters)
class CRandEncPopulator;        // RandomEncounters.h (TU31 random encounter populator)
struct CContentPlayerState;
struct CSystemInfo;

// ---------------------------------------------------------------------------------------
// [Msn*] records, filled by CMissionObject::LoadMission (FUN_06f172f0, slot 25).
// ---------------------------------------------------------------------------------------

// MissionDirectiveList (the ref-owning [m_ObjList] directive list of the mission ship slot +0x58
// and the [m_ObjList] map +0x100) lives in ObjListDirective.h.

// A [MetaBehavior] list holding one reference on each object: the value of the +0x114 map. The
// reference handling is the same inlined code as MissionDirectiveList's (the copy FUN_06f20230
// and the release loops are ICF-shared: slot 0 AddRef / slot 1 Release on each element); the map
// node value dtor is part of FUN_06f1e120.
class MissionMetaBehaviorList
{
public:
    MissionMetaBehaviorList() = default;
    // FUN_06f20230: the elements copied, each AddRef'ed.
    MissionMetaBehaviorList(MissionMetaBehaviorList const& other);
    MissionMetaBehaviorList& operator=(MissionMetaBehaviorList const&) = delete;
    // Release every element, then erase them.
    ~MissionMetaBehaviorList();

    std::list<CMetaBehavior*> items;
};

// "cargo = good, count" of a mission ship: the 8-byte element of the slot's +0x6c vector
// (read by FUN_06f18eb0, appended by FUN_06f96770).
struct MissionShipCargo
{
    unsigned int goodID;                              // +0x00 pub::GetGoodID of value 0
    int count;                                        // +0x04 ftol(get_value_float(1))
};

// One ship of a [MsnShip]/[MsnFormation] record: the 0x88-byte element of the record's +0xe8
// vector. Vtable 06fb60a8 (one slot: the deleting dtor FUN_06ed2c00 -> FUN_06ed2c20). No RTTI in
// Content; the class name is the port's.
class CMissionShip
{
public:
    // The template of FUN_06f18eb0.
    CMissionShip();
    // FUN_06ed2a60 (placement copy, cdecl (dest, src)): member-wise, the label list and the cargo
    // copied, the directives AddRef'ed (FUN_06f20230), the guide AddRef'ed (slot 0).
    CMissionShip(CMissionShip const& other);
    // FUN_06ed34e0: the old directives and guide released.
    CMissionShip& operator=(CMissionShip const& other);
    // FUN_06ed2c20: the body releases and clears the guide; then the members die.
    virtual ~CMissionShip();

    FixedString<0x30> m_Nickname;                           // +0x04 the record's "nickname"
    IDString m_NpcID;                                  // +0x38 "npc" ([NPC] block, map +0x184)
    std::list<unsigned int> m_LabelIDs;                 // +0x3c CreateID of the nickname and labels
    unsigned char m_Jumper;                            // +0x48 "jumper" (FUN_06f0f150 msg 0x1010)
    // +0x49: "jumper" as well; the save writes it as "original_jump_flag" (FUN_06f0ff90) and
    // message 0x39 copies it back into m_Jumper.
    unsigned char m_OriginalJumpFlag;
    // +0x4c: the ship's [m_ObjList] priority (template 0): the snapshot FUN_06f130b0 stores the
    // NPC's priority (FUN_06f57c80), the save writes "ol_priority", FUN_06f15e20 hands it to the
    // NPC ship parameters (+0x70).
    int m_Priority;
    unsigned char m_RandomName;                        // +0x50 "random_name"
    IDString m_InitObjectives;                         // +0x54 "init_objectives" (when +0x64 is empty)
    MissionDirectiveList m_Directives;                 // +0x58 TODO: no writer in FUN_06f18eb0
    IDString m_InitMetaBehavior;                       // +0x64 "init_metabehavior" (when +0x54 is empty)
    // +0x68: the refcounted guide, a ref-holding member (the copy ctor unwinds it with
    // FUN_06f28e10). The snapshot FUN_06f130b0 copies an NPC ship's +0x178 guide here.
    ContentGuideHandle m_Guide;
    std::vector<MissionShipCargo> m_Cargo;             // +0x6c "cargo"
    int m_HitPoints;                                    // +0x7c "hit_points" (-1)
    int m_OriginalHitPoints;                            // +0x80 "hit_points" initial value (-1), restored on respawn
    float m_Radius;                                     // +0x84 "radius" (7.0f); "arrival_obj" zeroes it
};

// One [MsnShip] or [MsnFormation] section: the value of a mission +0xb8 list node (0xf8 bytes,
// ctor FUN_06f0e2d0, appended by FUN_06f1e750, filled by FUN_06f18eb0). A [MsnShip] keeps its
// one ship slot; a [MsnFormation] drops its own slot ("formation" / "ship" keys) and takes a copy
// of the first slot of each [MsnShip] named by "ship", whose record then leaves the list.
struct MissionShipGroup
{
    // FUN_06f0e2d0.
    MissionShipGroup();

    FixedString<0x30> nickname;                           // +0x00 "nickname"
    CSystemInfo* system;                              // +0x34 "system" (FUN_06f75f30, only when found)
    Matrix orientation;                              // +0x38 "orientation"
    Vector position;                                  // +0x5c "position"
    float relPosHeading;                              // +0x68 "rel_pos" value 0 in radians
    FixedString<0x30> relPosObj;                          // +0x6c "rel_pos" value 1
    float relPosRange;                                // +0xa0 "rel_pos" value 2 (2500.0f)
    unsigned char relPos;                            // +0xa4 set by "rel_pos"
    unsigned char orientationFlag;                       // +0xa5 set by "orientation"
    FixedString<0x30> arrivalObj;                         // +0xa8 "arrival_obj" value 0
    // +0xdc (ctor 0): the SpaceObj the ships launch from - FUN_06f15e20 hands it to
    // CreateNpcShips as the dock target; the snapshot FUN_06f130b0 stores the jump gate of a
    // jumper that is out of every system; the save writes it as "arrival_obj = %u" in place of
    // the position and orientation when (id & 0x3fffffff) != 0.
    unsigned int arrivalObjID;
    int arrivalDockIndex;                             // +0xe0 "arrival_obj" value 1 (-1)
    IDString formation;                              // +0xe4 "formation" (transport_liberty)
    std::vector<CMissionShip> ships;                  // +0xe8
};

// One [MsnLoot] section: the value of a mission +0xd0 list node (0xfc bytes). A stack template
// in LoadMission is appended by FUN_06f1e910 and the keys then write the new last node in place.
struct MissionLoot
{
    // The stack template in FUN_06f172f0 (LootInfo ctor FUN_06f18c10).
    MissionLoot();

    // FUN_06f19ca0.
    bool HasLabel(unsigned int const* labelID) const;

    FixedString<0x30> m_Nickname;                           // +0x00 "nickname" (FUN_06ed0160)
    unsigned int m_SpaceObjID;                          // +0x34 the spawned loot, 0 until then
    unsigned int m_Spawned;                            // +0x38 1 once created (FUN_06f16fa0), 2 after msg 0x39
    // +0x3c: archetype -> equipArchID (+0x40), string_id -> NameId (+0x44), velocity (+0x4c),
    // position (+0x58), orientation (+0x64), angular_velocity (+0x88), equip_amount -> Units
    // (+0x94), health -> HitPtsScale (+0x98).
    pub::SpaceObj::LootInfo m_Info;
    FixedString<0x30> m_RelPosObj;                          // +0xa4 "rel_pos_obj"
    Vector m_RelPosOffset;                              // +0xd8 "rel_pos_offset"
    unsigned char m_RelPos;                            // +0xe4 set by "rel_pos_obj"
    // +0xe8: 0 in the LoadMission template; the loot users (spawn FUN_06f16fa0, HasLabel
    // FUN_06f19ca0) read +0xf0 (the label list), not +0xe8.
    unsigned int Field_0xe8;
    std::list<unsigned int> m_LabelIDs;                 // +0xec CreateID of the nickname and labels
    // +0xf8: SUBOBJ_ID_NONE; message 0x18 writes word parms+8 (FUN_06eb8f50).
    unsigned short m_SubObjID;
    // +0xfa: "can_jettison" stored inverted.
    unsigned char m_CannotJettison;
};

// One [MsnSolar] section: the value of a mission +0xc4 list node (0x4c8 bytes). A stack
// template in LoadMission is appended by FUN_06f1e830; the keys write the new last node in place.
struct MissionSolar
{
    // The stack template in FUN_06f172f0.
    MissionSolar();

    // FUN_06f19c70.
    bool HasLabel(unsigned int const* labelID) const;

    unsigned int m_SpaceObjID;                          // +0x000 the spawned solar, 0 until then
    // +0x004: 1 once created (FUN_06f169a0), 0 again when the mission's objects are destroyed
    // (FUN_06f171a0), 2 when the solar left space (message 0x39).
    unsigned int m_Spawned;
    pub::AI::Personality m_Personality;                 // +0x008 "pilot" (FUN_06f3e020)
    unsigned char m_Pilot;                             // +0x3e0 1 when the pilot was found
    float m_Radius;                                     // +0x3e4 "radius" (default 150.0f)
    FixedString<0x30> m_Nickname;                           // +0x3e8 "nickname"
    Matrix m_Orientation;                              // +0x41c "orientation"
    Vector m_Position;                                  // +0x440 "position"
    unsigned int m_ArchetypeID;                         // +0x44c "archetype" (pub::GetNicknameId)
    unsigned int m_SystemID;                            // +0x450 "system" (pub::GetSystemID)
    unsigned int m_LoadoutID;                           // +0x454 "loadout" (pub::GetLoadoutID)
    int m_VibeGroupID;                                  // +0x458 SolarInfo::VibeGroupId (template -1)
    unsigned int m_Faction;                             // +0x45c "faction" reputation group (-1)
    unsigned int m_BaseID;                              // +0x460 "base" (pub::GetBaseID)
    unsigned int m_VoiceID;                             // +0x464 "voice" (pub::GetVoiceID)
    unsigned int m_CostumeID;                           // +0x468 solar costume ID (template 0)
    std::list<unsigned int> m_LabelIDs;                 // +0x46c CreateID of the nickname and labels
    Costume m_SpaceCostume;                             // +0x478 "costume" (FUN_06f31390)
    FmtStr m_Name;                                      // +0x4ac "string_id" (begin/end_mad_lib)
    unsigned char m_Visit;                              // +0x4c4 "visit = unknowable" -> 0x80
};

// One formation arm of a [MsnRandEnc]: the value of a record +0x30 list node (node 0x20, value
// copied by FUN_06f21b90). Built by FUN_06f14e80, read by FUN_06f15490.
struct MissionRandEncArm
{
    IDString name;                                   // +0x00 CreateID("%s_frm%d")
    unsigned int formationRef;                        // +0x04 the NPC ship's +0x154
    unsigned int id;                                  // +0x08 the same CreateID, pushed on npc +0x17c
    std::list<unsigned int> memberIDs;                // +0x0c SpaceObj ids of the arm's ships
};

// One [MsnRandEnc] section: the value of a mission +0x98 list node (0x48 bytes; a stack
// template in LoadMission copied into the list by FUN_06f21c50). The record holds one reference
// on each of its two TU31 objects.
struct MissionRandEnc
{
    // The stack template in FUN_06f172f0.
    MissionRandEnc();
    // FUN_06f21c50 (placement copy): the handle copies AddRef Params and Populator; the unwind
    // order (arms, then Params) matches the member order.
    MissionRandEnc(MissionRandEnc const& other) = default;
    MissionRandEnc& operator=(MissionRandEnc const&) = delete;
    // FUN_06ed3710 (the +0x98 node value dtor): Populator, then Params, then the arms. Retail's
    // inlined handle dtor also nulls the field; the port's RefHandle does not (the record is
    // dead at that point).
    ~MissionRandEnc() = default;

    FixedString<0x20> nickname;                           // +0x00 "nickname" (FUN_06ea9f40, max 0x20)
    unsigned char enabled;                           // +0x24 ctor 0; Act_EnableEnc / Act_DisableEnc
    IDString nicknameID;                             // +0x28 CreateID of "nickname"
    unsigned int formationIndex;                      // +0x2c "%s_frm%d" counter (FUN_06f14e80)
    std::list<MissionRandEncArm> arms;               // +0x30 (ctor FUN_06f1e640)
    RefHandle<CRandEncParams> params;                // +0x3c "encounter_type" (FUN_06efb830)
    RefHandle<CRandEncPopulator> populator;          // +0x40 "encounter_type" (FUN_06efb980)
    // +0x44: ships of the encounter created so far (FUN_06f14e80); zeroed when the encounter
    // triggers (FUN_06f148f0) and when all of them exist (FUN_06f15490).
    unsigned int npcCount;
};

// One entry of the mission's jumper list (+0x1c, node 0x10: value {npc, state}). A mission ship
// with "jumper" set follows the player through jump gates / holes: message 0x1010 appends
// {npc, 0}, Act_Jumper appends / unlinks it. State (+4): 0 in the mission's
// system; 2 the player jumped and the NPC waits for the jump timer (FUN_06f149f0, the NPC taken
// out of its system); 1 the NPC jumped on its own (FUN_06f149f0 NPC branch). FUN_06f14b40 brings
// state-2 NPCs in through the gate (state 0), FUN_06f14c10 places state-1 NPCs next to the
// launching object (state 0). The mission dtor deletes an NPC whose state is not 0 (it is out
// of every system then, so no system owns it).
// MissionJumper::State (see above).
enum MissionJumperState
{
    JUMPER_IN_SYSTEM = 0,           // in the mission's system
    JUMPER_JUMPED_ALONE = 1,        // the NPC jumped on its own; placed at the launch object
    JUMPER_WAITING_FOR_TIMER = 2,    // the player jumped; brought in once the jump timer passes
};

struct MissionJumper
{
    CContentNpcShip* npc;                             // +0x00
    int state;                                        // +0x04 MissionJumperState
};

// One formation of a random encounter to create again after a load / player respawn: the value
// of a mission +0x8c list node (0x74 bytes, value 0x6c; copy FUN_06f21a60, dtor FUN_06f229c0 ->
// FUN_06f11a40). Written by the mission snapshot FUN_06f130b0 (one record per formation group
// of live encounter ships) and the save load FUN_06f106e0 ([MsnRandEncSave]); saved by
// FUN_06f0ff90; read by FUN_06f145d0, which hands it to the encounter's TU31
// CRandEncParams::SpawnFormation (FUN_06efba30).
struct MissionRandEncRespawn
{
    // The template of FUN_06f130b0. Retail leaves Priority unset (every writer stores it); the
    // port starts it at 0.
    MissionRandEncRespawn();

    IDString encounterID;                            // +0x00 the [MsnRandEnc] NicknameId (+0x28)
    // +0x04: the NPC ships' +0x154 (the formation group they were created in); ships of one
    // group add to the same record.
    unsigned int formationRef;
    Transform placement;                             // +0x08 SpawnFormation's placement
    int count;                                        // +0x38 SpawnFormation's ship count
    // +0x3c: SpawnFormation's per-ship classes: one {ship's m_ClassIDs, 1.0f} per ship (the
    // element dtor FUN_06f1f980 frees the vector at its head).
    std::list<RandEncShipChoice> choices;
    std::list<FixedString<0x30>> names;                   // +0x48 SpawnFormation's ship names
    MissionDirectiveList directives;                 // +0x54 released by the dtor
    // +0x60: the leader's guide, a raw pointer - the snapshot stores it without AddRef, the copy
    // FUN_06f21a60 copies the dword and the dtor FUN_06f11a40 never releases it. The save
    // writes its [MetaBehavior] line (guide +0x18).
    CContentGuide* guide;
    int priority;                                     // +0x64 SpawnFormation's priority ("ol_priority")
    int hitPoints;                                    // +0x68 the leader's hit points ("hit_pts")
};

// Mission player record held in +0x3c (0x3c bytes, vtable 06fb85b8: 0 06f0e2b0 deleting dtor,
// 1 FUN_06f1d3d0, 2 LAB_06f1d420). Constructed inline by slot 2 FUN_06f1b6d0.
class CMissionPlayer
{
public:
    // Inlined in FUN_06f1b6d0; the +8 list's Owner is set to this last.
    CMissionPlayer(unsigned int inPlayerID, CMissionObject* inMission);
    // 06f0e2b0 -> FUN_06f1cd40: the body deletes the +0x28 objectives, then the members die.
    virtual ~CMissionPlayer();
    // Slot 1, FUN_06f1d3d0: +0x25 = b; a false value deletes the +0x28 objectives.
    virtual void SetForceResendObjectives(bool value);
    // Slot 2, LAB_06f1d420: return +0x25.
    virtual bool GetForceResendObjectives();

    // FUN_06f1d110: send the player's objective list (pub::Player::SetMissionObjectives).
    void SendObjectives();
    // FUN_06f1cea0: delete the +8 objectives (FUN_06f1cb40's loop inlined).
    void ClearObjectives();
    // FUN_06f1cee0: send a list holding only a new type 7 objective (Type 0x89) in place of
    // the current objectives, then restore clones of them.
    void SendPlaceholderObjective();

    unsigned int GetPlayerID() const { return m_PlayerID; }
    MissionOwnedObjectiveList const& GetObjectives() const { return m_Objectives; }
    MissionOwnedObjectiveList& GetObjectives() { return m_Objectives; }
    CContentPlayerState* GetPlayerState() const { return m_PlayerState; }
    void SetPlayerState(CContentPlayerState* value) { m_PlayerState = value; }
    bool IsTradelanePathChecked() const { return m_TradelanePathChecked != 0; }
    void MarkTradelanePathChecked() { m_TradelanePathChecked = 1; }
    void ClearTradelanePathChecked() { m_TradelanePathChecked = 0; }

private:
    unsigned int m_PlayerID;                               // +0x04
    MissionOwnedObjectiveList m_Objectives;                // +0x08 (Owner +0x18 = this)
    CMissionObject* m_Mission;                              // +0x1c
    CContentPlayerState* m_PlayerState;                     // +0x20
    unsigned char m_TradelanePathChecked;                  // +0x24 checked once per tradelane ride (ctor 0)
    unsigned char m_ForceResendObjectives;                 // +0x25 bypasses m_SentObjectives dedup (slots 1/2)
    MissionOwnedObjectiveList m_SentObjectives;            // +0x28 (clones kept by FUN_06f1d110; Owner +0x38 = 0)
};

// [Invulnerables] row (list +0x14c, 0x44-byte nodes from FUN_06f1ed80): nickname, then float at
// value+0x34 and bool at value+0x38.
struct MissionInvulnerable
{
    FixedString<0x30> nickname;
    float maxHPLoss;
    unsigned char playerCanDamage;
};

// One attitude between two mission parties (the element of the mission +0x164 vector, 0x74
// bytes, trivially destroyed: the dtor only frees the buffer). The snapshot FUN_06f11ff0 takes
// the attitude of A towards B for every pair of live mission NPCs / spawned solars / the
// player / the +0x174 solar reputations; FUN_06f12c10 (message 0x36) sets them again after the
// player respawns. A party is named by its mission label (resolved with FUN_06f15b90), or, with
// an empty name, given by its reputation. The save writes "vibe = %s, %s, %u, %u, %f"
// ("empty" for an empty name).
struct MissionVibeInfo
{
    FixedString<0x30> objectA;                                // +0x00
    FixedString<0x30> objectB;                                // +0x34
    int repA;                                             // +0x68 used when ObjectA is empty
    int repB;                                             // +0x6c used when ObjectB is empty
    float attitude;                                       // +0x70 A towards B
};

// FUN_06f683b0 (TU53): pub::SpaceObj::GetType(Id) == 0 and (Type & 0xfdff) != 0. The second
// argument is pushed by FUN_06f159f0 but never read.
bool __cdecl IsSpaceObjTypeSet(unsigned int objID, CSystemInfo* unused);
// FUN_06f68360 (TU53, cdecl): pub::Reputation::GetAttitude of FromId's reputation towards
// ToId's (pub::SpaceObj::GetRep of each) into *OutAttitude; true when GetAttitude returned 0.
bool __cdecl GetSpaceObjAttitude(unsigned int fromID, unsigned int toID, float* outAttitude);

// TU38 static initializers read outside MissionObject.cpp (defined there).
extern unsigned int const ID_LOCAL_OBJECTIVE;           // DAT_06fd06c4 CreateID("LOCAL_OBJECTIVE")
extern FixedString<0x30> const PLAYER_LABEL;               // DAT_06fd0690 "Player"
extern unsigned int const ID_MISSION_RANDOM_ENCOUNTER;   // DAT_06fd068c CreateID("Mission_Random_Encounter")

// Retail TU38 base of every mission controller (see file comment).
// Declared slots: 0-28.
class CMissionObject : public IDLL
{
public:
    // FUN_06f0e3e0. Parms is only read as the allocator-proxy byte of the containers.
    CMissionObject(unsigned int const* inControllerID, void const* parms);
    // Slot 1, FUN_06f0e770 -> FUN_06f0ed00 (member teardown) -> operator delete.
    ~CMissionObject() override;

    // Slot 0, FUN_06f0f100.
    void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    // Slot 2, FUN_06f1b6d0: the +0x3c record of the player, created on first use.
    virtual CMissionPlayer* GetOrCreatePlayer(unsigned int inPlayerID);
    // Slot 3, FUN_06f1b830: the +0x3c record of the player, or null.
    virtual CMissionPlayer* FindPlayer(unsigned int inPlayerID);
    // Slot 4, FUN_06f1b8c0: drop the record (objectives, resend, erase, delete).
    virtual void RemovePlayer(CMissionPlayer* player);
    // Slot 5, FUN_06f1b8a0: slot 4 of slot 3.
    virtual void RemovePlayerByID(unsigned int inPlayerID);
    // Slot 6, LAB_06f1b890: the first +0x3c record in key order, or null.
    virtual CMissionPlayer* GetFirstPlayer();

    // Slots 7-10: LAB_06ea1450 (returns 0).
    virtual int Slot07();
    virtual int GetTargetSystemID();
    virtual int GetJumpPreference();
    virtual int Slot10();
    // Slot 11, LAB_06f1b9f0: replace the type 5 run of List (the first type 5 node and
    // the type 5 nodes after it) by two objectives per kind 0 leg / one per kind 1 leg of Legs,
    // inserted before *Where (List's begin when null). Empty Legs just drop the run; an unchanged
    // first leg point (every axis within 1.0 squared) keeps the list and returns false.
    virtual bool BuildPathObjectives(CSystemInfo* system, std::list<NNPathLeg>* legs,
                                     MissionObjectiveList* list, int firstIDs, int legIDs,
                                     int targetIDs, unsigned int targetObjectID, int firstType,
                                     int legType, int targetType,
                                     std::list<CMissionObjective*>::iterator const* where);
    // Slots 12..17: LAB_06ea1460 (true), LAB_06ea1470 / LAB_06ea1480 (false).
    virtual bool FailOnPlayerDeath();
    virtual bool FailOnGroupMemberDeath(unsigned int arg);
    virtual bool FailOnSoloPlayerDeath();
    virtual bool FailOnPlayerLeave();
    virtual bool FailOnGroupMemberLeave(unsigned int arg);
    virtual bool Slot17();
    // Slot 18, FUN_06f1ca50: +0xc = PlayerId, +8 = FUN_06f49b00(&PlayerId).
    virtual void SetPlayer(unsigned int inPlayerID);
    // Slot 19, FUN_06f1b4f0: objective resend timer (messages 2 / 0x20 / 0x36; TU21 override
    // FUN_06eba010 calls it).
    virtual void UpdateObjectiveTimer(pub::Controller::Message messageID, void const* messageParms);
    // Slot 20, FUN_06ea1490 (no-op).
    virtual void Slot20(unsigned int arg0, unsigned int arg1);
    // Slot 21, FUN_06f0f150: the TU38 message body (TU21 overrides with FUN_06eb8f50,
    // which calls this one directly).
    virtual void HandleMissionMessage(pub::Controller::Message messageID, void const* messageParms);
    // Slot 22, FUN_06f0fc40: remove every player, clear the mission tables, +0x19 = 1.
    virtual void EndMission();
    // Slot 23, FUN_06f0fda0 (TU21 override FUN_06eb9760 calls it last).
    virtual void OnMissionSucceed();
    // Slot 24, FUN_06f0fea0 (TU21 override LAB_06eb9870 calls it last).
    virtual void OnMissionFail();
    // Slot 25, FUN_06f172f0: read the mission ini's object sections ([MsnLoot],
    // [MsnSolar], [MsnShip]/[MsnFormation], [MsnRandEnc], [m_ObjList], [MetaBehavior], [Dialog],
    // [Mission], [NNObjective]); the TU21 override FUN_06eb84c0 calls it first.
    virtual void LoadMission(INIReader* reader);
    // Slot 26, FUN_06eef520: -1 (TU21 override LAB_06eb8260 maps FAIL/SUCCEED/NO_STATE).
    virtual int MissionStateFromName(char const* name);
    // Slot 27, LAB_06ea14a0: "NOT_IMPLEMENTED".
    virtual char const* MissionStateToName(int state);
    // Slot 28, FUN_06ebf6f0 (no-op; TU21 override FUN_06ebab90). The argument is a message parms
    // pointer: FUN_06f14b40 passes &{npc SpaceObj id, system id} of a jumper that arrived.
    virtual void OnNpcSystemEnter(void const* parms);

    // FUN_06f15940: SpaceObj id of a mission label ("Player" = the player's ship), or 0.
    unsigned int GetLabelShipID(FixedString<0x30> const* label);
    // FUN_06f15710: live NPC object by nickname, else FUN_06f15840.
    CContentNpcShip* FindNpcByName(FixedString<0x30> const* label);
    // FUN_06f15840: first usable NPC of the +0xb8 record named Label, else FUN_06f15490.
    CContentNpcShip* FindFormationNpc(FixedString<0x30> const* label);
    // FUN_06f15490: first usable NPC of the random-encounter formation named Label.
    CContentNpcShip* FindRandEncFormationNpc(FixedString<0x30> const* label);
    // FUN_06f15b90: ship (FUN_06f15940), else loot (+0xd0), else solar (FUN_06f159f0).
    unsigned int GetLabelObjectID(FixedString<0x30> const* label);
    // FUN_06f15b10: spawned loot id by nickname (case-sensitive), or 0.
    unsigned int GetLootID(FixedString<0x30> const* label);
    // FUN_06f159f0: spawned solar id by nickname, else the universe nickname id if it
    // names a live object.
    unsigned int GetSolarID(FixedString<0x30> const* label);
    // FUN_06f156b0: the +0xa4 NPC whose SpaceObj id is *Id, or null.
    CContentNpcShip* FindNpcByID(unsigned int const* id);
    // FUN_06f15ae0: +0xd0 loot record whose spawned id equals *SpaceObjId, or null.
    MissionLoot* FindLootByID(unsigned int const* spaceObjID);
    // FUN_06f15560: the first ship slot of any +0xb8 record whose nickname matches
    // (stricmp), or null.
    CMissionShip* FindMissionShip(FixedString<0x30> const* nickname);
    // FUN_06f155f0: the costume of a mission ship (its "npc" block in +0x184) or, when no
    // ship has that nickname, of the [MsnSolar] named so (record +0x478); null when neither.
    Costume* GetMissionCostume(FixedString<0x30> const* nickname);
    // FUN_06f159c0: the +0xc4 [MsnSolar] record whose SpaceObjId is *ObjId, or null.
    MissionSolar* FindSolarByID(unsigned int const* objID);
    // FUN_06f15c70 (hidden return TString): the nickname of the mission object with
    // SpaceObj id *ObjId - an NPC (+0xa4, npc +0xd8), a solar (+0xc4), "Player" for the player's
    // ship, a loot (+0xd0); empty when none.
    FixedString<0x30> GetMissionObjectName(unsigned int const* objID);
    // FUN_06f199f0 (the name by value): pub::Player::MarkObj(player, ObjId, Mode); Mode 0
    // drops Name from the [MarkObj] list (+0x140), Mode 1 adds it when absent, any other mode
    // returns false. Returns false when MarkObj failed, true otherwise (and without a player).
    bool MarkMissionObject(unsigned int objID, int mode, FixedString<0x30> name);
    // FUN_06f14980: the +0x1c jumper entry whose NPC nickname equals Nickname (strcmp), or
    // null.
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
    // FUN_06f149f0 (SHIP_LEFT_SYSTEM, the ship that left): the player's ship -> its jump
    // target into m_JumpSystemID / m_JumpGateID and every state-0 jumper leaves its system (state
    // 2); a mission NPC -> its jumper entry (by nickname) leaves its system (state 1).
    void OnShipJump(unsigned int const* shipID);
    // FUN_06f14b40 (message 0x20 with the frame time): while a jump is pending and the
    // timer has not passed m_JumpDelay, add DeltaTime; else bring every state-2 jumper in through
    // m_JumpGateID in m_JumpSystemID (slot 28 with {npc id, system id}) and reset the wait.
    void UpdateJumpers(float deltaTime);
    // FUN_06f145d0 (message 0x36): spawn the +0x128 records again (hit points reset
    // unless bKeepHitPoints) and the +0x8c formations (the matching [MsnRandEnc]'s
    // SpawnFormation), give the first ship of each record its guide or directives, then empty
    // both lists.
    void RespawnMissionObjects(bool keepHitPoints);
    // FUN_06f130b0 (messages 4 and 0x37; MissionObjectSave.cpp): rebuild the respawn lists from the
    // live objects - +0x128 one [MsnShip] record per live mission ship / formation (its ships'
    // hit points, priority, guide or directives, the leader's place when it is in the player's
    // system), +0x8c one record per live random-encounter formation group, +0x134 the spawned
    // [MsnSolar]s of the player's system - then the attitudes (FUN_06f11ff0).
    void SnapshotMissionObjects();
    // FUN_06f11ff0 (MissionObjectSave.cpp): +0x164 rebuilt with the attitudes between the live mission
    // NPCs, the spawned solars of the player's system, the player and the +0x174 reputations.
    void SnapshotVibeInfos();
    // FUN_06f12c10 (message 0x36; MissionObjectSave.cpp): pub::Reputation::SetAttitude for every
    // +0x164 row.
    void ApplyVibeInfos();
    // FUN_06f0ff90 (message 4; MissionObjectSave.cpp): the [MsnShipSave] / [MsnWingSave] /
    // [MsnRandEncSave] / [MsnSolarSave] / [MarkObj] / [Invulnerables] / [Decloaked] /
    // [MsnVibeInfo] sections and the first player's [NNObjective]s.
    void SaveMission(FILE* file);
    // FUN_06f11f70 (message 4; MissionObjectSave.cpp): one [RandomEncounter] section per +0x98 record
    // (its Params' Dump).
    void SaveRandEncs(FILE* file);
    // FUN_06f106e0 (message 5; MissionObjectSave.cpp): the save's sections back into +0x128 / +0x8c /
    // +0x98 / +0x134 / +0x140 / +0x14c / +0x158 / +0x164 (the reader reset first).
    void LoadMissionSave(INIReader* reader);
    // FUN_06f11b90 (MissionObjectSave.cpp): the values of one [RandomEncounter] section.
    void LoadRandEncsSave(INIReader* reader);
    // FUN_06f12e10 (MissionObjectSave.cpp): the "vibe" rows of [MsnVibeInfo].
    void LoadVibeInfos(INIReader* reader);
    // FUN_06f15790 (MissionObjectSave.cpp): the first +0xb8 record whose nickname or one of whose
    // ships' nickname is Nickname (stricmp), or null.
    MissionShipGroup* FindMissionShipGroup(FixedString<0x30> const* nickname);
    // FUN_06f22f50 (the comparator object is the mission): both ships' NPCs exist (FUN_06f15710)
    // and A's formation slot (+0x14c) is below B's (signed).
    bool IsShipBeforeInFormation(CMissionShip const* a, CMissionShip const* b);
    // FUN_06f14c10 (SYSTEM_ENTER: systemID the system entered, arrivalObjID the object the
    // player arrives at): every state-1 jumper is placed next to that object (a jump gate / hole:
    // 700 above it; a dock (0x800): at it; else at the player's ship, GetEmptyPos selection 3),
    // relocated into the system, loses its directives, slot 28 gets {npc id, system id, object
    // id}, state 0; a state-2 jumper sets m_JumpPending.
    void PlaceJumpersAtLaunch(pub::Controller::SystemEnterMessage const* systemEnter);
    // FUN_06f153a0 (message 0x39): per [MsnRandEnc], the first arm holding *ObjId loses
    // it (an arm left empty is erased); a record without arms resets its arm counter.
    void RemoveRandEncMember(unsigned int const* objID);
    // FUN_06f14e30: unlink the first +0x1c jumper entry whose NPC SpaceObj id is *ObjId
    // (the entry is freed, the NPC is not).
    void RemoveJumperNpc(unsigned int const* objID);
    // FUN_06f148f0: offer the message to every enabled random encounter.
    void NotifyRandEncs(pub::Controller::Message messageID, void const* messageParms);
    // FUN_06f14e80: attach a newly created NPC to its random-encounter formation.
    void AttachRandEncNpc(CContentNpcShip* const* npcParms);
    // FUN_06f14780 (prefix): register a newly created NPC (map +0xa4, invulnerable and
    // decloaked lists).
    void RegisterNpc(CContentNpcShip* const* npcParms);
    // FUN_06f19b80: the mission object with SpaceObj id ObjId (NPC +0xa4, solar +0xc4, loot
    // +0xd0) carries the label *LabelId.
    bool HasObjectLabel(unsigned int objID, unsigned int const* labelID);

    // FUN_06f1b260: in every player's list, the first objective named *NicknameId gets hidden =
    // !bVisible. True when any player had one.
    bool SetObjectiveVisible(unsigned int const* nicknameID, bool visible);
    // FUN_06f1b310: every objective named *NicknameId gets Type = State; the sent ones
    // (index > -1) also go to pub::Player::SetMissionObjectiveState.
    void SetObjectiveState(unsigned int const* nicknameID, int state);
    // FUN_06f1b3d0: delete every player's objectives and resend the empty lists.
    void ClearObjectives();
    // FUN_06f1b480: every objective of every player hidden.
    void HideAllObjectives();
    // FUN_06f1b610: FUN_06f1b670 for every player id.
    void RenumberAllObjectives();
    // FUN_06f1b670: renumber the visible objectives of the player (all but the first get Type
    // 10), the hidden ones index -1, then resend.
    void RenumberObjectives(unsigned int inPlayerID);
    // FUN_06f15df0: inPlayerID is in m_DockedPlayerIDs (+0xdc).
    bool IsPlayerDocked(unsigned int inPlayerID);
    // FUN_06f15e20 (callers Act_SpawnShip / SpawnShipRel / SpawnFormation, TU38 respawn): one NPC
    // ship parameter block per ship slot
    // of Group (its [NPC] block: reputation from a generated name or the individual_name,
    // npc_ship_arch, costume / voice, placement, labels, cargo, init_objectives /
    // init_metabehavior), laid out by the record's formation, created in the record's system or
    // the player's (TU58 CreateNpcShips) with the arrival_obj solar as dock target.
    void SpawnMissionShipGroup(MissionShipGroup* group);
    // FUN_06f169a0 (caller FUN_06f171e0): create a [MsnSolar] record's solar in
    // the player's system (id = pub::GetNicknameId of its nickname; moved to an empty spot when
    // its place is taken; reputation from its name and faction; the faction's costume / voice
    // when it has none), then its pilot state, labels, [Invulnerables], [Decloaked], [MarkObj]
    // and the system record's mission objects. False without a player / system or when
    // CreateSolar fails.
    bool SpawnMissionSolarRecord(MissionSolar* solar);
    // FUN_06f16fa0 (caller Act_SpawnLoot): create a [MsnLoot] loot in
    // the player's system (at rel_pos_obj + rel_pos_offset when set), then its labels and
    // [Invulnerables].
    void SpawnMissionLoot(MissionLoot* loot);
    // FUN_06f171e0 (callers Act_SpawnSolar, FUN_06f0f150 with null):
    // SpawnMissionSolarRecord for every [MsnSolar] named Name (stricmp), at Placement when given
    // (the record's own transform restored afterwards); the last result.
    bool SpawnMissionSolar(FixedString<0x30> const* name, Transform const* placement);
    // FUN_06f171a0: every +0xc4 solar record's +4 = 0, then the player's system record destroys
    // its mission objects (TU58 FUN_06f746f0). Called from TU21.
    void DestroyMissionObjects();

    unsigned int GetControllerID() const { return m_ControllerID; }
    CContentPlayerState* GetPlayerState() const { return m_PlayerState; }
    unsigned int GetPlayerID() const { return m_PlayerID; }
    void SetTriggerSavePending(unsigned char value) { m_TriggerSavePending = value; }
    void AddJumper(MissionJumper const& jumper) { m_Jumpers.push_back(jumper); }
    FmtStr const& GetMissionTitle() const { return m_MissionTitle; }
    FmtStr& GetMutableMissionTitle() { return m_MissionTitle; }
    FmtStr const& GetMissionOffer() const { return m_MissionOffer; }
    FmtStr& GetMutableMissionOffer() { return m_MissionOffer; }
    unsigned char GetMissionType() const { return m_MissionType; }
    void SetObjectiveResendTimer(float value) { m_ObjectiveResendTimer = value; }
    std::list<MissionRandEnc>& GetMutableRandEncs() { return m_RandEncs; }
    std::map<unsigned int, CContentNpcShip*> const& GetNpcObjects() const { return m_NpcObjects; }
    std::multimap<unsigned int, unsigned int> const& GetLabelObjects() const { return m_LabelObjects; }
    std::map<unsigned int, MissionDirectiveList> const& GetObjLists() const { return m_ObjLists; }
    std::map<unsigned int, MissionMetaBehaviorList> const& GetMetaBehaviors() const { return m_MetaBehaviors; }
    std::list<MissionInvulnerable>& GetMutableInvulnerables() { return m_Invulnerables; }
    std::list<FixedString<0x30>>& GetMutableDecloakedNames() { return m_DecloakedNames; }
    std::map<unsigned int, MsnNpc>& GetMutableMissionNpcs() { return m_MissionNpcs; }
    std::list<MissionShipGroup>& GetMutableMissionShips() { return m_MissionShips; }
    std::list<MissionSolar>& GetMutableMissionSolars() { return m_MissionSolars; }
    std::list<MissionLoot>& GetMutableMissionLoots() { return m_MissionLoots; }
    std::vector<int>& GetMutableSolarReps() { return m_SolarReps; }

private:
    // FUN_06f172f0's [Mission] section: mission_title, mission_offer, reward, npc_ship_file.
    void LoadMissionHeaderValues(INIReader* reader);

protected:
    unsigned int m_ControllerID;                       // +0x04
    CContentPlayerState* m_PlayerState;                 // +0x08 (FUN_06f49b00 cache)
    unsigned int m_PlayerID;                            // +0x0c
    unsigned int m_Reward;                              // +0x10 cash split over the group by slot 23 (ctor 0)
    float m_HeartbeatInterval;                      // +0x14
    // +0x18: "trigger save pending". Act_Save sets it (with +0x2e4 = the trigger id), TU21
    // message 4 clears it after the save. While set the TU21 save (06ebabb0) writes
    // [TriggerSave] instead of the scripts and TU38 message 4 skips the object save.
    unsigned char m_TriggerSavePending;                // +0x18
    unsigned char m_PendingDestroy;                    // +0x19

private:
    std::list<MissionJumper> m_Jumpers;                // +0x1c (FUN_06f1e440 insert, msg 0x1010)
    // +0x28 / +0x2c: pub::SpaceObj::GetJumpTarget of the gate the player's ship jumped through
    // (FUN_06f149f0): the destination system and the exit gate. Retail's ctor leaves them unset;
    // the port starts them at 0.
    unsigned int m_JumpSystemID = 0;                    // +0x28
    unsigned int m_JumpGateID = 0;                      // +0x2c
    // +0x30: a state-2 jumper waits (set by FUN_06f14c10, message 0x3b); +0x34 the seconds since
    // message 0x26 started the wait, -1.0f when idle (FUN_06f14b40 brings the jumpers in once it
    // passes m_JumpDelay).
    unsigned char m_JumpPending;                       // +0x30 (ctor 0)
    float m_JumpTimer;                                  // +0x34 (ctor -1.0f)
    // +0x38: cleared by the ctor (FUN_06f0e3e0); no other this+0x38 access in TU38, TU21,
    // TU27 or TU47.
    IDString Field_0x38;
    std::map<unsigned int, CMissionPlayer*> m_Players;  // +0x3c

protected:
    // +0x50 / +0x68: FmtStr, ctor inlined.
    FmtStr m_MissionTitle;                              // +0x50 [Mission] "mission_title"
    FmtStr m_MissionOffer;                              // +0x68 [Mission] "mission_offer"
    // +0x80 (ctor 7): the mission type byte - the Type argument of
    // pub::Player::SetMissionObjectives, the random mission's offer type (DestroyMission ctor,
    // RandomMissionDB completion counters).
    unsigned char m_MissionType;

private:
    unsigned char m_Destroyed;                        // +0x81 (FUN_06f0f100)
    float m_ObjectiveResendTimer;                       // +0x84 slot 19 accumulates dt (FADD)
    // +0x88: 0 from the ctor (06f0e4db); no other access in TU38, TU21, TU27, TU47 or
    // TU15/16.
    unsigned int Field_0x88;
    // +0x8c list (ctor FUN_06f1e5b0): random-encounter formations to create again, consumed by
    // FUN_06f145d0 (message 0x36).
    std::list<MissionRandEncRespawn> m_RandEncRespawns;

protected:
    std::list<MissionRandEnc> m_RandEncs;             // +0x98 [MsnRandEnc] (not loaded, see the type)

private:
    // +0xa4 live NPC objects by SpaceObj id (FUN_06f14780 insert).
    std::map<unsigned int, CContentNpcShip*> m_NpcObjects;
    std::list<MissionShipGroup> m_MissionShips;        // +0xb8 [MsnShip] / [MsnFormation]
    std::list<MissionSolar> m_MissionSolars;           // +0xc4 [MsnSolar]
    std::list<MissionLoot> m_MissionLoots;             // +0xd0 [MsnLoot]
    // +0xdc: the players whose ship is docking or docked, for whom the ship's destruction is no
    // mission failure. FUN_06f0f150 appends the player of the ship of every dock event (message
    // 0x27, a landing or a mooring) and erases it again on space enter (0x36, its playerID) and
    // on logout and group leave (8/9, the player id); OnObjectDestroyed then fails no mission
    // for its ship, and CMissionScript::OnObjectDestroyed does not end the mission.
    std::vector<unsigned int> m_DockedPlayerIDs;
    // +0xec multimap (ctor FUN_06f1f4f0): mission label id -> SpaceObj id of each object
    // carrying it. Filled by message 0x1010 (the NPC's +0x17c ids, from the ship slot's labels),
    // the loot spawn FUN_06f16fa0 and the solar spawn FUN_06f169a0; read by FUN_06f14e80 (the
    // random-encounter arm ids) and the Cnd_/Act_ label queries.
    std::multimap<unsigned int, unsigned int> m_LabelObjects;
    // +0x100 map (ctor FUN_06f2d2f0): [m_ObjList] nickname id -> its directives (insert
    // FUN_06f1e9f0).
    std::map<unsigned int, MissionDirectiveList> m_ObjLists;
    // +0x114 map (ctor FUN_06f2e290): [MetaBehavior] nickname id -> its objects (LoadMetaBehavior
    // FUN_06f065e0); the mission ship spawn FUN_06f15e20 hands the first object of
    // "init_metabehavior" to the NPC.
    std::map<unsigned int, MissionMetaBehaviorList> m_MetaBehaviors;
    // +0x128 list (ctor FUN_06f1e800, value dtor FUN_06f227e0): [MsnShip] records to spawn again,
    // consumed by FUN_06f145d0 (message 0x36; SpawnMissionShipGroup on each).
    std::list<MissionShipGroup> m_RespawnShips;
    // +0x134 list (ctor FUN_06ed0440): [MsnSolar] names to spawn again; message 6 spawns each
    // (FUN_06f171e0 with no placement) and empties the list.
    std::list<FixedString<0x30>> m_RespawnSolars;

protected:
    std::list<FixedString<0x30>> m_MarkObjNames;           // +0x140 [MarkObj]
    std::list<MissionInvulnerable> m_Invulnerables;    // +0x14c [Invulnerables]
    std::list<FixedString<0x30>> m_DecloakedNames;          // +0x158 [Decloaked]

private:
    // +0x164 vector: the attitudes taken by the snapshot FUN_06f11ff0 / read by FUN_06f12e10,
    // set again by FUN_06f12c10 (message 0x36), saved as [MsnVibeInfo].
    std::vector<MissionVibeInfo> m_VibeInfos;
    // +0x174 vector<int>: solar reputations - TU21 FUN_06ec9b30 appends
    // pub::SpaceObj::GetSolarRep(obj) once each.
    std::vector<int> m_SolarReps;

protected:
    // +0x184 map<uint, MsnNpc> (ctor FUN_06f1f0c0): the mission ini's [NPC] blocks by nickname
    // id, inserted by FUN_06eb84c0; FUN_06f155f0 reads the costume.
    std::map<unsigned int, MsnNpc> m_MissionNpcs;

private:
    // +0x198 (ctor FUN_06f1d4f0): the [Mission] npc_ship_file table (FUN_06f32510).
    NpcShipArchMap m_NpcShipArchs;
    // +0x1ac (ctor 3): seconds the state-2 jumpers wait (an int compared with m_JumpTimer,
    // FUN_06f14b40).
    int m_JumpDelay;
};
