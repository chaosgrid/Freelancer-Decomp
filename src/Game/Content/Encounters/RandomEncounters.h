// The parameters of a random encounter ([RandomEncounter] / [MsnRandEnc]) and the factories of
// its parameter object and populator.
//
// The base classes, the trade lane and the space attack classes are implemented in
// RandomEncounters.cpp. The killable solar and critical loot tables of the random missions are
// declared in RandomMissionLoot.h, which this header includes.
//
// Retail: Content.dll, TU31 (06efb550-06efc9a7), TU59 and TU60.

#pragma once

#include "Bases/BaseDB.h"
#include "RandomMissions/RandomMissionLoot.h"   // the TU62 killable solar and critical loot tables
#include "Core/ContentRef.h"   // CContentRefObject: the ref-counted base, vtable 06fb43f8
#include "Common/FLIDMaker.h"
#include "Server/Controller.h" // pub::Controller::Message (Accept)
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"            // Transform

#include <cstdio>
#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
class CObjListDirective;
struct CContentPlayerState;
struct Formation;              // Formations.h (TU31 formations.ini record)
struct CSystemInfo;             // SystemInfo.h (TU58)
struct SystemZone;             // SystemZoneEnumerator.h (TU64)

// =======================================================================================
// TU31 (06efb550-06efc9a7) -- the parameters of a random encounter ([RandomEncounter] /
// [MsnRandEnc]) and the factories of its two halves: the parameter object ("TLParams" /
// "SPParams") and the populator ("TLPzr" / "SPPzr") that reads the section into it and
// decides when it spawns. The TL ("TL_Attack", trade-lane attack) classes live in TU60
// (06f81120-06f83ec0), the SP ("SP_Attack") classes in TU59 (06f80410-06f81120); their
// bodies are in RandomEncounters.cpp, as is the TU31 base. Retail has no
// RTTI in Content.dll; the class names are the port's.
// =======================================================================================

// +0x28 element (list node 0x18): "formation_position" -- a spawn point and its weight.
struct RandEncPosition
{
    Vector position;                // +0x00
    float weight;                   // +0x0c summed and picked in FUN_06efc2d0
};

// RandEncFormation +0x18 element (list node 0x1c): one ship-class choice of a formation.
struct RandEncShipChoice
{
    std::vector<unsigned int> shipClasses;  // +0x00 (alloc byte) / +0x04..+0x0c; dtor FUN_06eec8d0
    float weight;                           // +0x10 summed and picked in FUN_06efba30
};

// +0x44 element (list node 0x30, value 0x28; erase FUN_06efc910, value dtor FUN_06efc950):
// one "formation" line of the section.
struct RandEncFormation
{
    Formation* formation = nullptr;        // +0x00 -> FUN_06f66c80 (PlaceFormationBlocks)
    IDString nickname;                     // +0x04 dumped with get_string
    // +0x08: "formation" value 1 (the weight) as read; the parse copies it into Weight
    // (+0x24), which FUN_06efba30 sums and picks (it reads +0x24, not +0x08). Only the
    // dumps read +0x08, writing it back as the line's value 1.
    float parsedWeight = 0.0f;
    int minCount = 0;                       // +0x0c ship count range (FUN_06efba30)
    int maxCount = 0;                       // +0x10
    int count = 0;                          // +0x14 the count picked for the current spawn
    std::list<RandEncShipChoice> shipChoices;  // +0x18 (head +0x1c, size +0x20)
    float weight = 0.0f;                    // +0x24 summed and picked in FUN_06efba30
};

// ---------------------------------------------------------------------------------------
// Parameter object base (retail 0xa0). Ctor FUN_06efb550, dtor FUN_06efb710, deleting dtor
// FUN_06efb690; vtable 06fb7ae4 {AddRef, Release, 06efb690, purecall, FUN_06efc2d0,
// purecall}. The derived TL (0xbc, vtable 06fbc1a4) and SP (0xc4, vtable 06fbbfbc) objects
// add plain values only, so their dtors (06f81c20 / 06f80550) are this dtor inlined.
// ---------------------------------------------------------------------------------------
class CRandEncParams : public CContentRefObject
{
public:
    // FUN_06efb550.
    CRandEncParams();
    // FUN_06efb710: the three lists freed, vptr back to 06fb43f8.
    ~CRandEncParams() override;

    // Slot 3 (purecall in the base): TL 3 (LAB_06f5e540), SP 2 (LAB_06ee9660) -- the type
    // codes of FUN_06efb8e0.
    virtual int GetType() = 0;
    // Slot 4, FUN_06efc2d0 (RET 4): spawn the encounter around the target object (+0x88).
    // The base ignores bForced; the TL override (FUN_06f83af0) spawns at its trade lane unless
    // it is set. Called by the populators and by FUN_06f148f0 (TU38) with 1.
    virtual void Spawn(bool forced);
    // Slot 5 (purecall in the base): the values as INI text (TL FUN_06f81d50, SP FUN_06f80f10).
    virtual void Dump(FILE* file) = 0;

    // FUN_06efba30 (callers Spawn and TU38 FUN_06f145d0): create
    // one weighted-picked formation of the encounter at Placement, through the player's system.
    // Count -1 picks the ship count from the formation's range. A null Choices picks a
    // weighted ship choice per ship, else ship i takes the classes of Choices' i-th element.
    // A null Names numbers the ships "rand_enc_ship_%d", else each ship takes (and removes)
    // the front name. Only the first ship gets Directives. Priority -> ship params +0x70,
    // DockTarget -> CSystemInfo::CreateNpcShips. False when the player has no system, no
    // formation is picked or no npc_ship arch fits a ship.
    // Choices / Names are the TU38 +0x8c record's lists at +0x3c / +0x48: the snapshot writer
    // FUN_06f130b0 (MissionObjectSave.cpp) builds Choices as {npc +0x128 class ids,
    // 1.0f} and Names as the npcs' TString<0x30> nicknames -- the types declared here.
    bool SpawnFormation(Transform const* placement, int count,
                        std::list<CObjListDirective*> const* directives,
                        std::list<RandEncShipChoice> const* choices,
                        std::list<FixedString<0x30>>* names, int priority, unsigned int dockTarget);

    // +0x08: ctor 0; TU58 FUN_06f782e0 writes the trade lane's system.
    CSystemInfo* m_System = nullptr;
    // +0x0c: the controller id given to every ship (-> ship params +0x6c). Retail's ctor
    // leaves it unset; the port starts it at 0.
    unsigned int m_ControllerID = 0;
    // +0x10: the player the encounter belongs to (FUN_06f478c0 on it gives the system).
    // Retail's ctor leaves it unset; the port starts it at null.
    CContentPlayerState* m_Player = nullptr;
    int m_AttackerRep = -1;                   // +0x14 "attacker_rep" -- the ships' faction group
    IDString m_PilotID;                      // +0x18 "pilot_id" (cleared)
    std::list<unsigned int> m_Labels;         // +0x1c "label" ids -> ship params +0x118
    std::list<RandEncPosition> m_Positions;  // +0x28 "formation_position"
    int m_ShipsSpawned = 0;                   // +0x34 ships created by the last Spawn
    int m_FormationsToSpawn = 0;              // +0x38 formations Spawn creates (0 afterwards)
    int m_NumFormsMin = 0;                    // +0x3c "num_forms" (0: not given)
    int m_NumFormsMax = 0;                    // +0x40 (0: the number of formations, set by Dump)
    std::list<RandEncFormation> m_Formations;    // +0x44 (size +0x4c)
    FixedString<0x30> m_TargetShipName;           // +0x50 "target_ship_name" (+0x54 chars)
    // +0x84: the object the leader's goto directive heads for (Spawn: CObjListGotoShip::
    // SetTarget(&m_GotoTargetID, 200, -1)); both populators' Reset zero it.
    unsigned int m_GotoTargetID = 0;
    // +0x88: the object the encounter spawns around (pub::SpaceObj::GetLocation in Spawn).
    // Retail's ctor leaves it unset; the port starts it at 0.
    unsigned int m_TargetObjectID = 0;
    // +0x8c "arrival_obj" (a number or a nickname, SP parse): SpawnFormation's
    // DockTarget in Spawn.
    unsigned int m_DockTarget = 0;
    float m_SpawnAngle = 1.5707964f;          // +0x90 (0x3fc90fdb) -> PlaceFacingAnchor heading
    float m_SpawnDistance = 2500.0f;          // +0x94 -> PlaceFacingAnchor range
    // +0x98 "radius" (ftol): the clearance of the spawn point (pub::SpaceObj::IsPosEmpty /
    // GetEmptyPos radius, as a float); 0 or less skips the test.
    int m_EmptyPosRadius = 7;
    int m_ShipNameCounter = 0;                // +0x9c the %d of "rand_enc_ship_%d"
};

// "TLParams" (retail 0xbc, ctor FUN_06f81bb0): the trade-lane attack.
class CRandEncTLParams : public CRandEncParams
{
public:
    // FUN_06f81bb0.
    CRandEncTLParams() = default;

    int GetType() override;                 // LAB_06f5e540: 3
    // FUN_06f83af0: DrainShields on the ring; bForced -> the base body, else every
    // formation to spawn goes to a weighted spawn point turned by the ring's orientation,
    // with a 25 s delay directive for its leader (SpawnLaneFormation).
    void Spawn(bool forced) override;
    void Dump(FILE* file) override;         // FUN_06f81d50

    // FUN_06f832b0 (only caller Spawn): the lane counterpart of
    // SpawnFormation -- a weighted formation, its ships through the attacker faction's
    // npc_ship archs (a ship without an arch is skipped), named pilots, then the leader's
    // guide description (type 3) walking the path of the ring's zone, and the ships created in
    // +8's system. Always true.
    bool SpawnLaneFormation(Transform const* placement, int count,
                            std::list<CObjListDirective*> const* directives,
                            std::list<RandEncShipChoice> const* choices,
                            std::list<FixedString<0x30>>* names);

    // +0xa0 "tl_attack_chance": the percentage a lane exit rolls against (Accept message
    // 0x16); a failed roll adds 15, message 0x3b restores +0xa4 while it is 50 or less.
    int m_TlAttackChance = 20;
    int m_TlAttackChanceReadIn = 20;          // +0xa4 "tl_attack_chance_read_in"
    // +0xa8: the player's travel direction along the lane, +1 or -1 (Accept 0x16:
    // GetTradelaneNextAndPrev of the exit ring leads back to the entry ring -> -1). The
    // spawn points' z (Accept) scale with it; TU58 FUN_06f782e0 writes it too.
    int m_Direction = 1;
    unsigned int m_EntryRing = 0;             // +0xac message 0x16 [1], the ring entered
    unsigned int m_ExitRing = 0;              // +0xb0 message 0x16 [2], the ring left
    // +0xb4 "target_tradelane": the ring attacked (DrainShields in Spawn); Accept picks a
    // random ring of the travelled stretch when it is 0; Reset clears it.
    unsigned int m_TargetTradelane = 0;
    // +0xb8: the smallest zone around the attacked ring (CSystemInfo::FindSmallestZoneAt in
    // Accept); TU58 FUN_06f782e0 writes its own zone there.
    SystemZone* m_TargetZone = nullptr;
};

// CRandEncSPParams::m_ActivationType, the "activation_type" keywords.
enum RandEncActivation
{
    RAND_ENC_ACTIVATION_TIME_CUMULATIVE = 0,   // "time_cumulative" (the default)
    RAND_ENC_ACTIVATION_LOCATION = 1,         // "location"
    RAND_ENC_ACTIVATION_TIME = 2              // "time"
};

// "SPParams" (retail 0xc4, ctor FUN_06f804d0): the attack in open space.
class CRandEncSPParams : public CRandEncParams
{
public:
    // FUN_06f804d0.
    CRandEncSPParams() = default;

    int GetType() override;                 // LAB_06ee9660: 2
    void Dump(FILE* file) override;         // FUN_06f80f10

    // +0xa0 "activation_type": 0 time_cumulative, 1 location, 2 time.
    int m_ActivationType = 0;
    Vector m_ActivationLocation = {0.0f, 0.0f, 0.0f};    // +0xa4 location
    int m_ActivationRange = 6250000;          // +0xb0 location (0x5f5e10), dumped as %d
    // +0xb4 / +0xb8 "time": Dump prints [1] (+0xb8, 180 by default) before [0] (+0xb4, 300).
    float m_ActivationTime[2] = {300.0f, 180.0f};
    // +0xbc: the time_cumulative threshold; "time" picks it from [m_ActivationTime[1],
    // m_ActivationTime[0]] (Parse, and Accept whenever it is 0).
    float m_CumulativeTime = 0.0f;
    // +0xc0: the smallest zone around the target when the attacker faction was last picked
    // (CSystemInfo::FindSmallestZoneAt in Accept). Retail's ctor leaves it unset.
    SystemZone* m_TargetZone = nullptr;
};

// ---------------------------------------------------------------------------------------
// Populators ("Pzr", 0xc bytes, built inline by FUN_06efb980): read the section into the
// parameter object (slot 4) and decide from the controller messages when it spawns (slot 3).
// Both vtables are {AddRef, Release, FUN_06f06eb0 (empty deleting dtor), Accept, Parse,
// Reset}.
// ---------------------------------------------------------------------------------------
class CRandEncPopulator : public CContentRefObject
{
public:
    // Slot 3 (RET 0xc): a controller message; true when the encounter triggers (FUN_06f148f0
    // then calls Params' Spawn(1) and disables the encounter). Message 0x37 -> Reset.
    virtual bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                        void const* messageParms) = 0;
    // Slot 4 (RET 8): the [RandomEncounter] / [MsnRandEnc] section of Reader into Params.
    virtual void Parse(INIReader* reader, CRandEncParams* params) = 0;
    // Slot 5 (RET 4): Accept calls it on message 0x37.
    virtual void Reset(CRandEncParams* params) = 0;
};

// "TLPzr", vtable 06fb7b14.
class CRandEncTLPopulator : public CRandEncPopulator
{
public:
    // FUN_06f81ed0: 0x16 (a ship entered a trade lane: {ship, entry ring, exit ring, system})
    // arms the attack on a ring of the player's lane; 0x20 fires it once the player's ship
    // is within 10000 of that ring; 0x3b restores the attack chance.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    // FUN_06f82b90.
    void Parse(INIReader* reader, CRandEncParams* params) override;
    // LAB_06f83280.
    void Reset(CRandEncParams* params) override;

private:
    // +0x08: an attack is armed (Accept 0x16); 0x20 then tests the distance.
    // Reset clears it.
    bool m_AttackArmed = false;
};

// "SPPzr", vtable 06fb7afc.
class CRandEncSPPopulator : public CRandEncPopulator
{
public:
    // FUN_06f80680: on 0x20 (MessageParms = the elapsed seconds, float) the activation test,
    // then the formation / position defaults and, without an attacker_rep, the attacker
    // faction picked from the target zone's population.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    // FUN_06f81120.
    void Parse(INIReader* reader, CRandEncParams* params) override;
    // LAB_06f818d0.
    void Reset(CRandEncParams* params) override;

private:
    // +0x08: seconds accumulated towards the time activation (Accept); Reset clears it.
    float m_ElapsedTime = 0.0f;
};

// The weighted pick inlined three times in TU31 and twice in TU60 (TL Accept, TL Spawn): the
// weights are summed into a float; only an exactly zero sum picks nothing; otherwise
// R = Sum * (rand() * DAT_06fb4448 (1/32768)) as a float, and the first element whose
// running float sum reaches R is picked (an unordered compare keeps walking); none -> end.
// Deviation: where retail then uses the list's head node (an empty list, a zero sum, a walk
// past the end), it reads the sentinel's uninitialised value; every caller in the port stops
// on end() instead.
template <typename ElementType>
typename std::list<ElementType>::iterator RandEncPickWeighted(std::list<ElementType>* elements,
                                                           float ElementType::*weight)
{
    float sum = 0.0f;
    for (typename std::list<ElementType>::iterator it = elements->begin(); it != elements->end();
         ++it)
        sum = sum + (*it).*weight;
    if (sum == 0.0f)
        return elements->end();
    double const scaled = (double)std::rand() * (double)(3.0517578125e-05f);
    float const pick = (float)((double)sum * scaled);
    sum = 0.0f;
    for (typename std::list<ElementType>::iterator it = elements->begin(); it != elements->end();
         ++it)
    {
        sum = sum + (*it).*weight;
        if (pick < sum || pick == sum)
            return it;
    }
    return elements->end();
}

// CRandEncParams::GetType, the code CreateRandEncParamsByType takes.
enum RandEncParamsType
{
    RAND_ENC_PARAMS_SP = 2,   // CRandEncSPParams ("SPParams")
    RAND_ENC_PARAMS_TL = 3    // CRandEncTLParams ("TLParams")
};

// FUN_06efb830 (cdecl; callers TU38): "TLParams" or "SPParams" (stricmp) -> a new object in
// *Out, else null. True when *Out is non-null.
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out);
// FUN_06efb8e0 (cdecl; caller TU58): the same by GetType code, 2 SP, 3 TL.
bool __cdecl CreateRandEncParamsByType(int type, CRandEncParams** out);
// FUN_06efb980 (cdecl): "TLPzr" or "SPPzr" -> a new populator in *Out, else null.
bool __cdecl CreateRandEncPopulator(char const* name, CRandEncPopulator** out);
