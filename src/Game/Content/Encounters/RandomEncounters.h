// The parameters of a random encounter ([RandomEncounter] / [MsnRandEnc]) and the factories of
// its parameter object and populator.
//
// The base classes, the trade lane and the space attack classes are implemented in
// RandomEncounters.cpp. The killable solar and critical loot tables of the random missions are
// declared in RandomMissionLoot.h, which this header includes.
//
// Retail: Content.dll.

#pragma once

#include "Bases/BaseDB.h"
#include "RandomMissions/RandomMissionLoot.h"
#include "Core/ContentRef.h"
#include "Common/FLIDMaker.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <cstdlib>
#include <list>
#include <map>
#include <utility>
#include <vector>

class INIReader;
class CObjListDirective;
struct CContentPlayerState;
struct Formation;              // Formations.h (formations.ini record)
struct CSystemInfo;             // SystemInfo.h
struct SystemZone;             // SystemZoneEnumerator.h

// =======================================================================================
// The parameters of a random encounter ([RandomEncounter] / [MsnRandEnc]) and the
// factories of its two halves: the parameter object ("TLParams" / "SPParams") and the
// populator ("TLPzr" / "SPPzr") that reads the section into it and decides when it spawns.
// TL is "TL_Attack" (the trade-lane attack), SP "SP_Attack". The class names are the
// port's.
// =======================================================================================

// CRandEncParams::Positions element: "formation_position" -- a spawn point and its weight.
struct RandEncPosition
{
    Vector Position;
    float Weight;                   // summed and picked in CRandEncParams::Spawn
};

// RandEncFormation::ShipChoices element: one ship-class choice of a formation.
struct RandEncShipChoice
{
    std::vector<unsigned int> ShipClasses;
    float Weight;                           // summed and picked in SpawnFormation
};

// CRandEncParams::Formations element: one "formation" line of the section.
struct RandEncFormation
{
    Formation* FormationArch = nullptr;        // -> PlaceFormationBlocks
    IDString Nickname;                     // dumped with GetString
    // "formation" value 1 (the weight) as read; the parse copies it into Weight, which
    // SpawnFormation sums and picks. Only the dumps read ParsedWeight, writing it back as
    // the line's value 1.
    float ParsedWeight = 0.0f;
    int MinCount = 0;                       // ship count range (SpawnFormation)
    int MaxCount = 0;
    int Count = 0;                          // the count picked for the current spawn
    std::list<RandEncShipChoice> ShipChoices;
    float Weight = 0.0f;                    // summed and picked in SpawnFormation
};

// ---------------------------------------------------------------------------------------
// Parameter object base. The derived TL and SP objects add plain values only.
// ---------------------------------------------------------------------------------------
class CRandEncParams : public CContentRefObject
{
public:
    CRandEncParams();
    // Frees the three lists.
    ~CRandEncParams() override;

    // RAND_ENC_PARAMS_TL or RAND_ENC_PARAMS_SP, the type codes of
    // CreateRandEncParamsByType.
    virtual int GetType() = 0;
    // Spawns the encounter around TargetObjectID. The base ignores forced; the TL override
    // spawns at its trade lane unless it is set. Called by the populators and by the
    // mission code with true.
    virtual void Spawn(bool forced);
    // The values as INI text.
    virtual void Dump(FILE* file) = 0;

    // Callers Spawn and CMissionObject::RespawnMissionObjects. Creates one weighted-picked
    // formation of the encounter at placement, through the player's system.
    // count -1 picks the ship count from the formation's range. A null choices picks a
    // weighted ship choice per ship, else ship i takes the classes of choices' i-th element.
    // A null names numbers the ships "rand_enc_ship_%d", else each ship takes (and removes)
    // the front name. Only the first ship gets directives. priority -> the ship params'
    // Priority, dockTarget -> CSystemInfo::CreateNpcShips. False when the player has no
    // system, no formation is picked or no npc_ship arch fits a ship.
    // choices / names come from CMissionObject::SnapshotMissionObjects
    // (MissionObjectSave.cpp): choices as {npc class ids, 1.0f} and names as the npcs'
    // FixedString<0x30> nicknames.
    bool SpawnFormation(Transform const* placement, int count,
                        std::list<CObjListDirective*> const* directives,
                        std::list<RandEncShipChoice> const* choices,
                        std::list<FixedString<0x30>>* names, int priority, unsigned int dockTarget);

    // Null at first; CSystemInfo::SpawnTradeLaneAttack writes the trade lane's system.
    CSystemInfo* System = nullptr;
    // The controller id given to every ship. The original constructor leaves it unset; here
    // it starts at 0.
    unsigned int ControllerID = 0;
    // The player the encounter belongs to (GetSystemRecord on it gives the system). The
    // original constructor leaves it unset; here it starts at null.
    CContentPlayerState* Player = nullptr;
    int AttackerRep = -1;                   // "attacker_rep" -- the ships' faction group
    IDString PilotID;                      // "pilot_id" (cleared)
    std::list<unsigned int> Labels;         // "label" ids -> the ships' LabelIDs
    std::list<RandEncPosition> Positions;  // "formation_position"
    int ShipsSpawned = 0;                   // ships created by the last Spawn
    int FormationsToSpawn = 0;              // formations Spawn creates (0 afterwards)
    int NumFormsMin = 0;                    // "num_forms" (0: not given)
    int NumFormsMax = 0;                    // (0: the number of formations, set by Dump)
    std::list<RandEncFormation> Formations;
    FixedString<0x30> TargetShipName;           // "target_ship_name"
    // The object the leader's goto directive heads for (Spawn:
    // CObjListGotoShip::SetTarget(&GotoTargetID, 200, -1)); both populators' Reset zero it.
    unsigned int GotoTargetID = 0;
    // The object the encounter spawns around (pub::SpaceObj::GetLocation in Spawn). The
    // original constructor leaves it unset; here it starts at 0.
    unsigned int TargetObjectID = 0;
    // "arrival_obj" (a number or a nickname, SP parse): SpawnFormation's dockTarget in
    // Spawn.
    unsigned int DockTarget = 0;
    float SpawnAngle = 1.5707964f;          // pi/2 -> PlaceFacingAnchor heading
    float SpawnDistance = 2500.0f;          // -> PlaceFacingAnchor range
    // "radius" (truncated): the clearance of the spawn point (pub::SpaceObj::IsPosEmpty /
    // GetEmptyPos radius, as a float); 0 or less skips the test.
    int EmptyPosRadius = 7;
    int ShipNameCounter = 0;                // the %d of "rand_enc_ship_%d"
};

// "TLParams": the trade-lane attack.
class CRandEncTLParams : public CRandEncParams
{
public:
    CRandEncTLParams() = default;

    int GetType() override;
    // DrainShields on the ring; forced -> the base body, else every
    // formation to spawn goes to a weighted spawn point turned by the ring's orientation,
    // with a 25 s delay directive for its leader (SpawnLaneFormation).
    void Spawn(bool forced) override;
    void Dump(FILE* file) override;

    // Only caller Spawn: the lane counterpart of
    // SpawnFormation -- a weighted formation, its ships through the attacker faction's
    // npc_ship archs (a ship without an arch is skipped), named pilots, then the leader's
    // guide description (GUIDE_TYPE_PATROL_PATH) walking the path of the ring's zone, and the
    // ships created in System. Always true.
    bool SpawnLaneFormation(Transform const* placement, int count,
                            std::list<CObjListDirective*> const* directives,
                            std::list<RandEncShipChoice> const* choices,
                            std::list<FixedString<0x30>>* names);

    // "tl_attack_chance": the percentage a trade lane entry rolls against (Accept on
    // TRADELANE_ENTER); a failed roll adds 15, SYSTEM_ENTER restores TlAttackChanceReadIn
    // while it is 50 or less.
    int TlAttackChance = 20;
    int TlAttackChanceReadIn = 20;          // "tl_attack_chance_read_in"
    // The player's travel direction along the lane, +1 or -1 (Accept on TRADELANE_ENTER:
    // GetTradelaneNextAndPrev of the exit ring leads back to the entry ring -> -1). The
    // spawn points' z (Accept) scale with it; CSystemInfo::SpawnTradeLaneAttack writes it too.
    int Direction = 1;
    unsigned int EntryRing = 0;             // TRADELANE_ENTER EntranceRingID, the ring entered
    unsigned int ExitRing = 0;              // TRADELANE_ENTER ExitRingID, the ring left
    // "target_tradelane": the ring attacked (DrainShields in Spawn); Accept picks a
    // random ring of the travelled stretch when it is 0; Reset clears it.
    unsigned int TargetTradelane = 0;
    // The smallest zone around the attacked ring (CSystemInfo::FindSmallestZoneAt in
    // Accept); CSystemInfo::SpawnTradeLaneAttack writes its own zone there.
    SystemZone* TargetZone = nullptr;
};

// CRandEncSPParams::ActivationType, the "activation_type" keywords.
enum RandEncActivation
{
    RAND_ENC_ACTIVATION_TIME_CUMULATIVE = 0,   // "time_cumulative" (the default)
    RAND_ENC_ACTIVATION_LOCATION = 1,         // "location"
    RAND_ENC_ACTIVATION_TIME = 2              // "time"
};

// "SPParams": the attack in open space.
class CRandEncSPParams : public CRandEncParams
{
public:
    CRandEncSPParams() = default;

    int GetType() override;
    void Dump(FILE* file) override;

    // "activation_type", a RandEncActivation.
    int ActivationType = 0;
    Vector ActivationLocation = {0.0f, 0.0f, 0.0f};    // location
    int ActivationRange = 6250000;          // location range, squared; dumped as %d
    // "time": Dump prints [1] (180 by default) before [0] (300).
    float ActivationTime[2] = {300.0f, 180.0f};
    // The time_cumulative threshold; "time" picks it from [ActivationTime[1],
    // ActivationTime[0]] (Parse, and Accept whenever it is 0).
    float CumulativeTime = 0.0f;
    // The smallest zone around the target when the attacker faction was last picked
    // (CSystemInfo::FindSmallestZoneAt in Accept). The original constructor leaves it unset;
    // here it starts at null.
    SystemZone* TargetZone = nullptr;
};

// ---------------------------------------------------------------------------------------
// Populators ("Pzr", built by CreateRandEncPopulator): read the section into the parameter
// object (Parse) and decide from the controller messages when it spawns (Accept).
// ---------------------------------------------------------------------------------------
class CRandEncPopulator : public CContentRefObject
{
public:
    // A controller message; true when the encounter triggers (the mission code then calls
    // params' Spawn(true) and disables the encounter). SPACE_EXIT -> Reset.
    virtual bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                        void const* messageParms) = 0;
    // The [RandomEncounter] / [MsnRandEnc] section of reader into params.
    virtual void Parse(INIReader* reader, CRandEncParams* params) = 0;
    // Accept calls it on SPACE_EXIT.
    virtual void Reset(CRandEncParams* params) = 0;
};

// "TLPzr".
class CRandEncTLPopulator : public CRandEncPopulator
{
public:
    // TRADELANE_ENTER (a ship entered a trade lane: {ship, entry ring, exit ring, system})
    // arms the attack on a ring of the player's lane; HEARTBEAT fires it once the player's
    // ship is within 10000 of that ring; SYSTEM_ENTER restores the attack chance.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    void Parse(INIReader* reader, CRandEncParams* params) override;
    void Reset(CRandEncParams* params) override;

private:
    // An attack is armed (Accept on TRADELANE_ENTER); HEARTBEAT then tests the distance.
    // Reset clears it.
    bool m_AttackArmed = false;
};

// "SPPzr".
class CRandEncSPPopulator : public CRandEncPopulator
{
public:
    // On HEARTBEAT (messageParms = the elapsed seconds, float) the activation test,
    // then the formation / position defaults and, without an attacker_rep, the attacker
    // faction picked from the target zone's population.
    bool Accept(CRandEncParams* params, pub::Controller::Message messageID,
                void const* messageParms) override;
    void Parse(INIReader* reader, CRandEncParams* params) override;
    void Reset(CRandEncParams* params) override;

private:
    // Seconds accumulated towards the time activation (Accept); Reset clears it.
    float m_ElapsedTime = 0.0f;
};

// The weighted pick of the random encounters: the weights are summed into a float; only an
// exactly zero sum picks nothing; otherwise R = sum * (rand() * 1/32768) as a float, and the
// first element whose running float sum reaches R is picked (an unordered compare keeps
// walking); none -> end.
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

// "TLParams" or "SPParams" (stricmp) -> a new object in *out, else null. True when *out is
// non-null.
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out);
// The same by GetType code (RandEncParamsType).
bool __cdecl CreateRandEncParamsByType(int type, CRandEncParams** out);
// "TLPzr" or "SPPzr" -> a new populator in *out, else null.
bool __cdecl CreateRandEncPopulator(char const* name, CRandEncPopulator** out);
