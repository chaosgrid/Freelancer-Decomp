// The random encounter parameters and their factories and the TL_Attack and SP_Attack
// parameter objects and populators, declared in RandomEncounters.h.
//
// Retail: Content.dll.

#include "RandomEncounters.h"

#include "NPCs/Cargo.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/StaticIDs.h"
#include "SpaceSupport/DockQueues.h"
#include "EncounterParameters.h"
#include "Formations.h"
#include "Guides/Guides.h"
#include "Missions/MissionObject.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "NPCs/NpcArchetypes.h"
#include "PatrolPath.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Missions/MissionCnd.h"
#include "Missions/MissionObjList.h"
#include "Missions/ObjListDirective.h"
#include "RandomMissions/RandomMissionDB.h"
#include "SpaceSupport/SpawnPlacement.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Port/MsvcrtCompat.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string.h>

// =======================================================================================
// Random encounter parameters and the factories of their two halves
// =======================================================================================

// Helpers local to this file.
namespace
{

    // The turn of a spawned formation towards its target, (double)(float)pi.
    double const RAND_ENC_TURN_ANGLE = 3.1415927410125732;

    // SYSTEM_ENTER restores tl_attack_chance only while it is at most this percentage.
    constexpr int TL_ATTACK_CHANCE_RESET_LIMIT = 50;

    // The source name of the error lines.
    char const RANDOM_ENCOUNTERS_SOURCE[] = "RandomEncounters.cpp";

    // The formation nicknames HasFormationLayout has reported.
    std::set<unsigned int> g_ReportedFormations;
    // The lane attack zones SpawnLaneFormation has reported (0 for a lane attack with no zone).
    std::set<unsigned int> g_ReportedLaneZones;

    // Whether the formation line names a formation that formations.ini defines. A line that
    // names none cannot lay its ships out; it is logged once per nickname.
    bool HasFormationLayout(RandEncFormation const& formation)
    {
        if (formation.FormationArch != nullptr)
            return true;
        if (g_ReportedFormations.insert(formation.Nickname.ID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Random encounter formation 0x%08x does not exist; the "
                    "formation is not spawned\n",
                    RANDOM_ENCOUNTERS_SOURCE, __LINE__, formation.Nickname.ID);
        }
        return false;
    }

    // The weighted pick of RandEncPickWeighted (RandomEncounters.h).
    template <typename ElementType>
    typename std::list<ElementType>::iterator PickWeighted(std::list<ElementType>* elements,
                                                        float ElementType::*weight)
    {
        return RandEncPickWeighted(elements, weight);
    }
} // namespace

// The original leaves ControllerID, Player and TargetObjectID unset; here they start at
// 0 / null.
// Retail: 0x06efb550
CRandEncParams::CRandEncParams()
{
    PilotID.Clear();
}

// The member lists' destructors.
// Retail: 0x06efb710
CRandEncParams::~CRandEncParams()
{
}

// forced is not read. Each formation takes a weighted position out of the copy
// of Positions, but its value is not read: every formation spawns at the same
// PlaceFacingAnchor point (moved when occupied), turned 180 degrees towards the target.
// Retail: 0x06efc2d0
void CRandEncParams::Spawn(bool forced)
{
    (void)forced;
    ShipNameCounter = 0;
    ShipsSpawned = 0;
    Vector targetPosition;
    Matrix targetRotation;
    pub::SpaceObj::GetLocation(TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(Positions);

    float const turnCos = (float)std::cos(RAND_ENC_TURN_ANGLE);
    float const turnSin = (float)std::sin(RAND_ENC_TURN_ANGLE);
    Matrix turn;
    turn.e[0][0] = turnCos;
    turn.e[0][1] = 0.0f;
    turn.e[0][2] = turnSin;
    turn.e[1][0] = 0.0f;
    turn.e[1][1] = 1.0f;
    turn.e[1][2] = 0.0f;
    turn.e[2][0] = -turnSin;
    turn.e[2][1] = 0.0f;
    turn.e[2][2] = turnCos;

    // The list, then the directive holder; the holder is released first at the end.
    MissionDirectiveList leaderDirectives;
    RefHandle<CObjListDirective> leader;
    CreateObjListDirective(OBJLIST_GOTO_SHIP, &leader.Pointer);
    CObjListGotoShip* const objListGotoShip = static_cast<CObjListGotoShip*>(leader.Pointer);
    objListGotoShip->SetTarget(&GotoTargetID, 200.0f, -1.0f);
    objListGotoShip->Op.GotoCruise = 0;
    objListGotoShip->Op.FlyThrough = 1;
    leaderDirectives.Items.push_back(leader.Pointer);
    leader->AddRef();

    for (int index = 0; index < FormationsToSpawn; ++index)
    {
        std::list<RandEncPosition>::iterator const picked =
            PickWeighted(&freePositions, &RandEncPosition::Weight);

        Transform target;
        target.rotation = targetRotation;
        target.translation = targetPosition;
        Transform around;
        SetMatrixIdentity(&around.rotation);
        around.translation = {0.0f, 0.0f, 0.0f};
        PlaceFacingAnchor(&target, &SpawnAngle, &SpawnDistance, &around);

        CSystemInfo* const spawnSystem = Player->GetSystemRecord();
        if (spawnSystem != nullptr && EmptyPosRadius > 0)
        {
            unsigned int const systemID = spawnSystem->GetSystemID();
            float const radius = (float)EmptyPosRadius;
            Vector point;
            point = around.translation;
            bool empty = true;
            pub::SpaceObj::IsPosEmpty(systemID, point, radius, empty);
            if (!empty)
            {
                // GetEmptyPos is handed a copy of the anchor transform.
                Transform aroundTransform = around;
                pub::SpaceObj::PosSelectionType const selection =
                    pub::SpaceObj::POS_SEL_3D_VOLUME;
                pub::SpaceObj::GetEmptyPos(systemID, aroundTransform, radius, radius, selection,
                                           point);
                around.translation = point;
            }
        }

        // Retail unlinks the picked node unconditionally; with nothing picked that is the
        // list's own head (undefined), which the port does not erase.
        Transform placement = around;
        if (picked != freePositions.end())
            freePositions.erase(picked);
        ContentMathEngine()->MulMatrix(placement.rotation, turn, target.rotation);
        SpawnFormation(&placement, -1, &leaderDirectives.Items, nullptr, nullptr, 0, DockTarget);
    }
    FormationsToSpawn = 0;
    if (leader.Pointer != nullptr)
    {
        leader.Pointer->Release();
        leader.Pointer = nullptr;
    }
}

// The ship class id of the chosen classes (FindShipClassByMembers) forms a one-id line that
// is tried first, the classes themselves second (PickFactionShipLineArch with level -1); no
// arch drops the blocks and returns false. The original also builds an unused name block
// (unusedName) and an unused default name request, which is not reproduced.
// Retail: 0x06efba30
bool CRandEncParams::SpawnFormation(Transform const* placement, int count,
                                    std::list<CObjListDirective*> const* directives,
                                    std::list<RandEncShipChoice> const* choices,
                                    std::list<FixedString<0x30>>* names, int priority,
                                    unsigned int formationDockTarget)
{
    CSystemInfo* const spawnSystem = Player->GetSystemRecord();
    if (spawnSystem == nullptr)
        return false;
    std::list<RandEncFormation>::iterator const picked =
        PickWeighted(&Formations, &RandEncFormation::Weight);
    if (picked == Formations.end())
        return false;
    RandEncFormation& formation = *picked;
    if (!HasFormationLayout(formation))
        return false;
    if (count == -1)
    {
        int const range = formation.MaxCount - formation.MinCount + 1;
        formation.Count = RandomIndex(range) + formation.MinCount;
    }
    else
    {
        formation.Count = count;
    }

    std::list<CContentNpcShipParams> blocks;
    ShipsSpawned += formation.Count;
    bool const noDockTarget = (formationDockTarget & ID_VALUE_MASK) == 0;
    for (int index = 0; index < formation.Count; ++index)
    {
        CContentNpcShipParams params;
        // Never read; built right after the ship block, dies at the end of the iteration.
        NpcNameParams unusedName;
        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", ShipNameCounter);
            ++ShipNameCounter;
            params.Nickname = nickname;
        }
        else
        {
            params.Nickname = names->front().Data;
            names->pop_front();
        }
        params.ControllerID = ControllerID;
        params.Orientation = placement->rotation;
        params.Position = placement->translation;
        params.Longevity = noDockTarget ? 24.0f : -1.0f;
        params.Priority = priority;
        for (std::list<unsigned int>::iterator label = Labels.begin(); label != Labels.end();
             ++label)
            params.LabelIDs.push_back(*label);

        // Retail reads the classes of the list's head when nothing is picked (undefined);
        // the port leaves them empty.
        EncounterShip memberLine;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                PickWeighted(&formation.ShipChoices, &RandEncShipChoice::Weight);
            if (choice != formation.ShipChoices.end())
                memberLine.ShipClasses = choice->ShipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            memberLine.ShipClasses = choice->ShipClasses;
        }
        IDString classID;
        classID.Clear();
        FindShipClassByMembers(&classID.ID, memberLine.ShipClasses);
        EncounterShip classLine;
        if (std::find(classLine.ShipClasses.begin(), classLine.ShipClasses.end(), classID.ID) ==
            classLine.ShipClasses.end())
            classLine.ShipClasses.insert(classLine.ShipClasses.end(), classID.ID);

        NpcShipArch* arch = PickFactionShipLineArch((unsigned int)AttackerRep,
                                                     &classLine, -1);
        if (arch == nullptr)
            arch = PickFactionShipLineArch((unsigned int)AttackerRep, &memberLine, -1);
        if (arch == nullptr)
            return false;

        // The name block dies right after the level store, before the leader's directives.
        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)AttackerRep, &name);
            NpcNameRequest request;
            if (BuildNpcName((unsigned int)AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)AttackerRep, name.Gender,
                                    &params);
                ApplyNpcShipArch(&params, arch, nullptr, nullptr);
                if (params.ReputationHandle != nullptr)
                    params.ReputationHandle->Release();
                params.ReputationHandle = nullptr;
                CreateNpcNameReputation(&name, &params.ReputationHandle);
            }
            params.Level = arch->Level;
        }

        // The leader's directives, each AddRef'ed.
        if (index == 0)
        {
            for (std::list<CObjListDirective*>::const_iterator it = directives->begin();
                 it != directives->end(); ++it)
            {
                params.Directives.Items.push_back(*it);
                (*it)->AddRef();
            }
        }
        blocks.push_back(params);
    }

    PlaceFormationBlocks(&blocks, formation.FormationArch, placement);
    spawnSystem->CreateNpcShips(&blocks, formationDockTarget, nullptr);
    return true;
}

// Retail: 0x06efb830
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out)
{
    CRandEncParams* created = nullptr;
    if (_stricmp(name, "TLParams") == 0)
        created = new CRandEncTLParams();
    else if (_stricmp(name, "SPParams") == 0)
        created = new CRandEncSPParams();
    *out = created;
    return created != nullptr;
}

// Retail: 0x06efb8e0
bool __cdecl CreateRandEncParamsByType(int type, CRandEncParams** out)
{
    *out = nullptr;
    if (type == RAND_ENC_PARAMS_SP)
        *out = new CRandEncSPParams();
    else if (type == RAND_ENC_PARAMS_TL)
        *out = new CRandEncTLParams();
    return *out != nullptr;
}

// Retail: 0x06efb980
bool __cdecl CreateRandEncPopulator(char const* name, CRandEncPopulator** out)
{
    CRandEncPopulator* created = nullptr;
    if (_stricmp(name, "TLPzr") == 0)
        created = new CRandEncTLPopulator();
    else if (_stricmp(name, "SPPzr") == 0)
        created = new CRandEncSPPopulator();
    *out = created;
    return created != nullptr;
}

// =======================================================================================
// The SP_Attack and TL_Attack parameter objects and populators
// =======================================================================================

// Helpers local to this file.
namespace
{
    // The "formation" lines of both dumps: header with (nickname, ParsedWeight, MinCount,
    // MaxCount), then ", %u, %f" (ship class id from FindShipClassByMembers, weight) per ship
    // choice, then "\n". nameAsNumber: the TL format prints GetString()'s pointer with %u, as
    // in the original.
    void DumpRandEncFormations(FILE* file, CRandEncParams* params, char const* header,
                               bool nameAsNumber)
    {
        for (std::list<RandEncFormation>::iterator it = params->Formations.begin();
             it != params->Formations.end(); ++it)
        {
            char const* const name = it->Nickname.GetString();
            if (nameAsNumber)
                std::fprintf(file, header,
                             (unsigned int)reinterpret_cast<std::uintptr_t>(name),
                             (double)it->ParsedWeight, it->MinCount, it->MaxCount);
            else
                std::fprintf(file, header, name, (double)it->ParsedWeight,
                             it->MinCount, it->MaxCount);
            for (std::list<RandEncShipChoice>::iterator choice = it->ShipChoices.begin();
                 choice != it->ShipChoices.end(); ++choice)
            {
                IDString classID;
                classID.Clear();
                FindShipClassByMembers(&classID.ID, choice->ShipClasses);
                std::fprintf(file, ", %u, %f", classID.ID, (double)choice->Weight);
            }
            std::fprintf(file, "\n");
        }
    }

    // Degrees to radians (float).
    float const RAND_ENC_DEG_TO_RAD = 0.017453292f;

    // The turn of a spawned formation towards its target, (double)(float)pi, the same value
    // as RAND_ENC_TURN_ANGLE.
    double const RAND_ENC_LANE_TURN_ANGLE = 3.1415927410125732;

    // *out = TransformMatrix(*mat, *source) through a local.
    // Retail: 0x06f83ec0
    void TransformByMatrix(Vector* out, Matrix const* mat, Vector const* source)
    {
        Vector result;
        ContentMathEngine()->TransformMatrix(result, *mat, *source);
        *out = result;
    }

    // *out = MulMatrix(*a, *b) through a local.
    // Retail: 0x06f83f10
    void MultiplyMatrices(Matrix* out, Matrix const* a, Matrix const* b)
    {
        Matrix result;
        ContentMathEngine()->MulMatrix(result, *a, *b);
        *out = result;
    }

    // Only caller the SP Accept: the squared distance from the object to point (by value),
    // -1.0 when pub::SpaceObj::GetLocation fails. Summed in x87 precision as
    // (dz^2 + dy^2) + dx^2 and returned unrounded.
    // Retail: 0x06f24370
    double GetObjectDistanceSqTo(unsigned int const* objectID, Vector point)
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(*objectID, position, orientation) != 0)
            return -1.0;
        double const dx = (double)position.x - (double)point.x;
        double const dy = (double)position.y - (double)point.y;
        double const dz = (double)position.z - (double)point.z;
        return (dz * dz + dy * dy) + dx * dx;
    }

    // One default spawn point of the SP Accept: y = (rand() * 201) >> 15, converted as an
    // unsigned 64-bit value and stored as float; pushed at the end of Positions.
    void PushDefaultSpawnPoint(CRandEncParams* params, float x, float z, float weight)
    {
        int const y = RandomIndex(0xc9);
        RandEncPosition point;
        point.Position = {x, (float)(long long)(unsigned int)y, z};
        point.Weight = weight;
        params->Positions.push_back(point);
    }

    // The stretch of the lane the player travelled, used twice in the TL Accept: the first
    // ring equal to ExitRing gets pub::SpaceObj::GetTradelaneNextAndPrev (the result is not
    // tested; the original leaves the two out values unset, here they start at 0). Its
    // "next" being EntryRing means travel towards the lane's start: Direction = -1 and the
    // rings before the exit stay, without the first; otherwise Direction = 1 and the rings
    // from the exit on stay, without the last. The second erase needs a non-empty vector. No
    // exit ring on the lane: nothing changes.
    void TrimTravelledRings(CRandEncTLParams* lane, std::vector<TradeLaneRing>* rings)
    {
        std::vector<TradeLaneRing>::iterator exit = rings->begin();
        while (exit != rings->end() && exit->ObjectID != lane->ExitRing)
            ++exit;
        if (exit == rings->end())
            return;
        unsigned int next = 0;
        unsigned int prev = 0;
        pub::SpaceObj::GetTradelaneNextAndPrev(exit->ObjectID, next, prev);
        if (next == lane->EntryRing)
        {
            lane->Direction = -1;
            rings->erase(exit, rings->end());
            if (!rings->empty())
                rings->erase(rings->begin());
        }
        else
        {
            lane->Direction = 1;
            rings->erase(rings->begin(), exit);
            if (!rings->empty())
                rings->erase(rings->end() - 1);
        }
    }

    // One default spawn point of the TL Accept: x as given, y 0, z = Direction * zScale (int
    // product); pushed at the end of Positions.
    void PushLaneSpawnPoint(CRandEncTLParams* lane, float x, int zScale, float weight)
    {
        RandEncPosition point;
        point.Position = {x, 0.0f, (float)(lane->Direction * zScale)};
        point.Weight = weight;
        lane->Positions.push_back(point);
    }

    // The attacker filter of the SP Accept: over a copy of populated, allowed gets every
    // pair whose group is hostile to vibe (GetVibeFeelingMask & FEELING_HOSTILE).
    void CollectHostilePairs(std::list<std::pair<unsigned int, float>> const* populated,
                             int vibe, std::list<std::pair<unsigned int, float>>* allowed)
    {
        std::list<std::pair<unsigned int, float>> copy(*populated);
        allowed->clear();
        for (std::list<std::pair<unsigned int, float>>::iterator it = copy.begin();
             it != copy.end(); ++it)
        {
            if ((GetVibeFeelingMask(it->first, vibe) & FEELING_HOSTILE) != 0)
                allowed->push_back(*it);
        }
    }

    // The formation values shared by both parses (SP "formation", TL "formation" /
    // "saved_formation"); the caller has set the nickname id and the formation
    // (FindFormation). Value 1 float, values 2 / 3 the ship count range, then from value 4
    // pairs of (ship class name, weight): a known, non-empty ship class (FindShipClass) adds a
    // choice {its members, weight}. SP copies the name through a 0x40 string first; TL skips
    // a pair whose weight value is empty. The copy pushed into Formations gets
    // Weight = value 1.
    void ParseRandEncFormationValues(INIReader* reader, CRandEncParams* params,
                                     RandEncFormation* formation, bool laneRules)
    {
        formation->ParsedWeight = reader->GetValueFloat(1);
        formation->MinCount = reader->GetValueInt(2);
        formation->MaxCount = reader->GetValueInt(3);
        for (unsigned int index = 4; !reader->IsValueEmpty(index); index += 2)
        {
            unsigned int classID = 0;
            if (laneRules)
            {
                classID = CreateID(reader->GetValueString(index));
            }
            else
            {
                FixedString<0x40> className;
                className = reader->GetValueString(index);
                classID = CreateID(className.Data);
            }
            std::vector<unsigned int>* const members = FindShipClass(&classID);
            if (members == nullptr || members->empty())
                continue;
            if (laneRules && reader->IsValueEmpty(index + 1))
                continue;
            RandEncShipChoice choice;
            choice.Weight = reader->GetValueFloat(index + 1);
            choice.ShipClasses = *members;
            formation->ShipChoices.push_back(choice);
        }
        RandEncFormation copy(*formation);
        copy.Weight = formation->ParsedWeight;
        params->Formations.push_back(copy);
    }

    // The "num_forms" line of both dumps: only with a minimum; a zero maximum becomes the
    // number of formations first.
    void DumpRandEncNumForms(FILE* file, CRandEncParams* params)
    {
        if (params->NumFormsMin == 0)
            return;
        if (params->NumFormsMax == 0)
            params->NumFormsMax = (int)params->Formations.size();
        std::fprintf(file, "num_forms = %d, %d\n", params->NumFormsMin, params->NumFormsMax);
    }
} // namespace

// Retail: 0x06f5e540
int CRandEncTLParams::GetType()
{
    return RAND_ENC_PARAMS_TL;
}

// pub::SpaceObj::DrainShields on TargetTradelane (result not read), then with forced the
// base body. Otherwise each formation spawns at a weighted spawn point (removed from a local
// copy) turned by the ring's orientation, rotated by turn * orientation, with one 25 s
// "Delay" directive (Op.Priority = 1); afterwards FormationsToSpawn = 0.
// Retail: 0x06f83af0
void CRandEncTLParams::Spawn(bool forced)
{
    pub::SpaceObj::DrainShields(TargetTradelane);
    if (forced)
    {
        CRandEncParams::Spawn(true);
        return;
    }

    // Retail leaves the location unset when GetLocation fails; the port starts it at zero.
    Vector targetPosition = {0.0f, 0.0f, 0.0f};
    Matrix targetRotation;
    std::memset(&targetRotation, 0, sizeof(targetRotation));
    ShipNameCounter = 0;
    pub::SpaceObj::GetLocation(TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(Positions);
    // A second copy of the target's rotation next to targetRotation.
    Matrix targetMatrix = targetRotation;

    float const turnCos = (float)std::cos(RAND_ENC_LANE_TURN_ANGLE);
    float const turnSin = (float)std::sin(RAND_ENC_LANE_TURN_ANGLE);
    Matrix turn;
    turn.e[0][0] = turnCos;
    turn.e[0][1] = 0.0f;
    turn.e[0][2] = turnSin;
    turn.e[1][0] = 0.0f;
    turn.e[1][1] = 1.0f;
    turn.e[1][2] = 0.0f;
    turn.e[2][0] = -turnSin;
    turn.e[2][1] = 0.0f;
    turn.e[2][2] = turnCos;

    Transform placement;
    SetMatrixIdentity(&placement.rotation);
    placement.translation = {0.0f, 0.0f, 0.0f};

    // The list, then the directive holder (retail releases it while still empty, a no-op).
    MissionDirectiveList leaderDirectives;
    RefHandle<CObjListDirective> leader;
    CreateObjListDirective(OBJLIST_DELAY, &leader.Pointer);
    CObjListDelay* const delay = static_cast<CObjListDelay*>(leader.Pointer);
    delay->SetDelay(25.0f);
    delay->Op.Priority = 1;
    leaderDirectives.Items.push_back(leader.Pointer);
    leader->AddRef();

    for (int index = 0; index < FormationsToSpawn; ++index)
    {
        // Deviation: with nothing picked (an empty copy or a zero sum) retail goes on with the
        // list head's uninitialised value and frees the head itself (undefined); the port
        // skips that formation.
        std::list<RandEncPosition>::iterator const picked =
            RandEncPickWeighted(&freePositions, &RandEncPosition::Weight);
        if (picked == freePositions.end())
            continue;

        Vector pointOffset;
        Vector const point = {picked->Position.x, picked->Position.y, picked->Position.z};
        TransformByMatrix(&pointOffset, &targetMatrix, &point);
        placement.translation.x = targetPosition.x + pointOffset.x;
        placement.translation.y = targetPosition.y + pointOffset.y;
        placement.translation.z = targetPosition.z + pointOffset.z;

        freePositions.erase(picked);

        Matrix rotation;
        MultiplyMatrices(&rotation, &turn, &targetMatrix);
        placement.rotation = rotation;
        SpawnLaneFormation(&placement, -1, &leaderDirectives.Items, nullptr, nullptr);
    }

    FormationsToSpawn = 0;
    if (leader.Pointer != nullptr)
    {
        leader.Pointer->Release();
        leader.Pointer = nullptr;
    }
}

// Retail: 0x06f832b0
bool CRandEncTLParams::SpawnLaneFormation(Transform const* placement, int count,
                                          std::list<CObjListDirective*> const* directives,
                                          std::list<RandEncShipChoice> const* choices,
                                          std::list<FixedString<0x30>>* names)
{
    // The formation starts on a segment of the ring zone's path. With no zone (an attacker
    // given in the file leaves the zone unset), a zone with no path_label or a path that has
    // no segment in the zone, no formation is created.
    PatrolPath* const path = TargetZone != nullptr ? TargetZone->GetPath() : nullptr;
    std::vector<PatrolPathSegment> segments;
    if (path != nullptr)
        path->GetZoneSegments(TargetZone->ZoneID, &segments);
    if (segments.empty())
    {
        unsigned int const zoneID = TargetZone != nullptr ? TargetZone->ZoneID : 0;
        if (g_ReportedLaneZones.insert(zoneID).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Random encounter lane attack at ring 0x%08x: zone 0x%08x "
                    "has no path segment to start the formation on (zone 0 when attacker_rep is "
                    "given); the formation is not spawned\n",
                    RANDOM_ENCOUNTERS_SOURCE, __LINE__, TargetTradelane, zoneID);
        }
        return true;
    }

    // Deviation: with nothing picked retail writes the count into the list head's
    // uninitialised value and spawns from it (undefined); the port creates nothing.
    std::list<RandEncFormation>::iterator const picked =
        RandEncPickWeighted(&Formations, &RandEncFormation::Weight);
    if (picked == Formations.end())
        return true;
    RandEncFormation& formation = *picked;
    // A formation line with no formation creates nothing, as a missing pick does.
    if (!HasFormationLayout(formation))
        return true;

    if (count == -1)
    {
        int const minimum = formation.MinCount;
        int const maximum = formation.MaxCount;
        count = RandomIndex(maximum - minimum + 1) + minimum;
    }
    formation.Count = count;

    std::list<CContentNpcShipParams> blocks;
    for (int index = 0; index < formation.Count; ++index)
    {
        // The block, then a name block that is never read; kept for the construction /
        // destruction order.
        CContentNpcShipParams params;
        NpcNameParams unusedName;

        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", ShipNameCounter);
            ++ShipNameCounter;
            params.Nickname = nickname;
        }
        else
        {
            params.Nickname = names->front().Data;
            names->pop_front();
        }

        params.ControllerID = ControllerID;
        params.Orientation = placement->rotation;
        params.Position = placement->translation;
        params.Longevity = 24.0f;
        for (std::list<unsigned int>::iterator label = Labels.begin(); label != Labels.end();
             ++label)
            params.LabelIDs.push_back(*label);

        // The ship classes -- a weighted ship choice (deviation: retail reads the list head's
        // value when nothing is picked; the port leaves them empty) or choices' index-th
        // element -- passed straight to PickFactionShipLineArch (only its classes are read).
        EncounterShip line;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                RandEncPickWeighted(&formation.ShipChoices, &RandEncShipChoice::Weight);
            if (choice != formation.ShipChoices.end())
                line.ShipClasses = choice->ShipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            line.ShipClasses = choice->ShipClasses;
        }

        // No arch -> this ship is skipped.
        NpcShipArch* const arch =
            PickFactionShipLineArch((unsigned int)AttackerRep, &line, -1);
        if (arch == nullptr)
            continue;

        // A named pilot of the attacker faction; the arch with the encounter's PilotID;
        // the job's scan chance 1.0; the name reputation. The name block dies right
        // after the level store, before the leader directives, hence its own scope.
        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)AttackerRep, &name);
            NpcNameRequest request;
            if (BuildNpcName((unsigned int)AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)AttackerRep, name.Gender, &params);
                ApplyNpcShipArch(&params, arch, &PilotID, nullptr);
                params.PilotPersonality.JobParams.ScanChance = 1.0f;
                if (params.ReputationHandle != nullptr)
                {
                    params.ReputationHandle->Release();
                    params.ReputationHandle = nullptr;
                }
                CreateNpcNameReputation(&name, &params.ReputationHandle);
            }
            params.Level = arch->Level;
        }

        // The leader gets the directives (one AddRef each).
        if (index == 0)
        {
            for (std::list<CObjListDirective*>::const_iterator it = directives->begin();
                 it != directives->end(); ++it)
            {
                params.Directives.Items.push_back(*it);
                (*it)->AddRef();
            }
        }
        blocks.push_back(params);
    }

    // No ship has an arch for the attacker, or the count rolled 0: nothing to create.
    if (blocks.empty())
        return true;

    // A random segment of the ring zone's path (the GetZoneSegments result is not read) and
    // the placement plan.
    int const segmentCount = (int)segments.size();
    PatrolPathSegment const& segment = segments[RandomIndex(segmentCount)];
    SpawnPlan plan;
    plan.Kind = SPAWN_PLAN_NONE;
    plan.RingID = 0;
    plan.NextRingID = 0;
    plan.DockTarget = 0;
    plan.Path = path;

    // The direction ((rand() * 2) >> 15: 0 -> -1, 1 -> +1) and the point it heads for.
    plan.PathDirection = ((std::rand() * 2 / 32768) != 0) ? 1 : -1;
    if (plan.PathDirection == 1)
        plan.PathTargetPoint = segment.SecondPoint;
    else
        plan.PathTargetPoint = segment.FirstPoint;

    // A new GUIDE_TYPE_PATROL_PATH guide description held by the first block (its own
    // reference from new is never dropped, as in retail), the plan copied into it and the
    // ring's zone.
    CContentNpcShipParams& leader = blocks.front();
    CGuideDesc* const desc = new CGuideDesc(GUIDE_TYPE_PATROL_PATH, nullptr);
    if (leader.GuideDesc.Pointer != desc)
    {
        if (leader.GuideDesc.Pointer != nullptr)
        {
            leader.GuideDesc.Pointer->Release();
            leader.GuideDesc.Pointer = nullptr;
        }
        leader.GuideDesc.Pointer = desc;
        if (desc != nullptr)
            desc->AddRef();
    }
    static_cast<CGuideDesc*>(leader.GuideDesc.Pointer)->Plan = plan;
    static_cast<CGuideDesc*>(leader.GuideDesc.Pointer)->WanderZone = &TargetZone->ZoneID;

    // The two trade targets of the leader's guide.
    SetLeaderGuideTargets(System, &static_cast<CGuideDesc*>(leader.GuideDesc.Pointer)->Plan,
                          &leader);

    PlaceFormationBlocks(&blocks, formation.FormationArch, placement);
    System->CreateNpcShips(&blocks, 0, nullptr);
    return true;
}

// Retail: 0x06f81d50
void CRandEncTLParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "TL_Attack");
    std::fprintf(file, "tl_attack_chance = %d\n", TlAttackChance);
    std::fprintf(file, "tl_attack_chance_read_in = %d\n", TlAttackChanceReadIn);
    if (!Formations.empty())
        DumpRandEncFormations(file, this, "saved_formation = %u, %f, %d, %d", true);
    DumpRandEncNumForms(file, this);
    if (TargetTradelane != 0)
        std::fprintf(file, "target_tradelane = %u\n", TargetTradelane);
    if (TargetShipName.Length != 0)
        std::fprintf(file, "target_ship_name = %s\n", TargetShipName.Data);
    if (AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", AttackerRep);
    if (PilotID.ID != 0)
        std::fprintf(file, "pilot_id = %u\n", PilotID.ID);
}

// Retail: 0x06ee9660
int CRandEncSPParams::GetType()
{
    return RAND_ENC_PARAMS_SP;
}

// "time" prints ActivationTime[1] before ActivationTime[0].
// Retail: 0x06f80f10
void CRandEncSPParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "SP_Attack");
    if (ActivationType == RAND_ENC_ACTIVATION_TIME)
        std::fprintf(file, "activation_type = time, %f, %f\n",
                     (double)ActivationTime[1], (double)ActivationTime[0]);
    else if (ActivationType == RAND_ENC_ACTIVATION_LOCATION)
        std::fprintf(file, "activation_type = location, %f, %f, %f, %d\n",
                     (double)ActivationLocation.x,
                     (double)ActivationLocation.y,
                     (double)ActivationLocation.z, ActivationRange);
    else
        std::fprintf(file, "activation_type = time_cumulative, %f\n",
                     (double)CumulativeTime);
    if (TargetShipName.Length != 0)
        std::fprintf(file, "target_ship_name = %s\n", TargetShipName.Data);
    if (!Formations.empty())
        DumpRandEncFormations(file, this, "formation = %s, %f, %d, %d", false);
    DumpRandEncNumForms(file, this);
    for (std::list<RandEncPosition>::iterator it = Positions.begin(); it != Positions.end(); ++it)
        std::fprintf(file, "formation_position = %f, %f, %f\n",
                     (double)it->Position.x, (double)it->Position.y,
                     (double)it->Position.z);
    if (AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", AttackerRep);
    if (PilotID.ID != 0)
        std::fprintf(file, "pilot_id = %u\n", PilotID.ID);
}

// Only HEARTBEAT ever sets the result.
// Retail: 0x06f81ed0
bool CRandEncTLPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    bool trigger = false;

    if (messageID == pub::Controller::Message::SPACE_EXIT)
    {
        Reset(params);
        return trigger;
    }

    if (messageID == pub::Controller::Message::TRADELANE_ENTER)
    {
        // A ship entered a trade lane.
        if (m_AttackArmed)
            return trigger;
        pub::Controller::TradelaneMessage const* const entered =
            static_cast<pub::Controller::TradelaneMessage const*>(messageParms);
        std::vector<TradeLaneRing> rings;

        // Only the encounter player's ship.
        CContentPlayerShip* const ship = lane->Player->GetShipObject();
        if (ship == nullptr || entered->ShipID != ship->SpaceObjID)
            return trigger;

        if (lane->TargetTradelane == 0)
        {
            // The attack chance, rand() * 101 >> 15 against TlAttackChance; a failed roll raises the
            // chance by 15.
            int const roll = RandomIndex(0x65);
            if (roll > lane->TlAttackChance)
            {
                lane->TlAttackChance += 15;
                return trigger;
            }
            lane->EntryRing = entered->EntranceRingID;
            lane->ExitRing = entered->ExitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->SystemID);
            lane->System = system;
            system->GetTradeLaneRingsByRing(&lane->EntryRing, &rings);
            TrimTravelledRings(lane, &rings);

            // A random ring of the stretch.
            if (rings.empty())
                return trigger;
            int const count = (int)rings.size();
            int index = 0;
            if (count - 1 != 0)
                index = RandomIndex(count);
            lane->TargetTradelane = rings[index].ObjectID;
            lane->TargetObjectID = lane->TargetTradelane;
        }
        else
        {
            // A scripted ring keeps its id; the direction is still derived from the lane of
            // that ring (the trimmed rings are not read afterwards).
            lane->TargetObjectID = lane->TargetTradelane;
            lane->EntryRing = entered->EntranceRingID;
            lane->ExitRing = entered->ExitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->SystemID);
            lane->System = system;
            system->GetTradeLaneRingsByRing(&lane->TargetTradelane, &rings);
            TrimTravelledRings(lane, &rings);
        }

        // Six default spawn points along the travel direction.
        if (lane->Positions.size() == 0)
        {
            PushLaneSpawnPoint(lane, 0.0f, 3000, 80.0f);
            PushLaneSpawnPoint(lane, 1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, -1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, 2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, -2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, 0.0f, 6750, 5.0f);
        }

        if (lane->PilotID.IsEmpty())
            lane->PilotID.ID = CreateID("pilot_0");
        if (lane->FormationsToSpawn == 0)
        {
            if (lane->NumFormsMin == 0)
                lane->NumFormsMin = 1;
            if (lane->NumFormsMax == 0)
                lane->NumFormsMax = 3;
            int const maximum = lane->NumFormsMax;
            int const minimum = lane->NumFormsMin;
            lane->FormationsToSpawn = RandomIndex(maximum - minimum + 1) + minimum;
        }

        if (lane->AttackerRep == -1)
        {
            // The zone at the attacked ring (GetLocation's result is not tested) must be
            // populated.
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(lane->TargetTradelane, position, orientation);
            lane->TargetZone = lane->System->FindSmallestZoneAt(&position);
            if (lane->TargetZone == nullptr)
                return false;
            WeightedVector<unsigned int> const* const population =
                lane->TargetZone->GetPopulationFactions();
            if (population == nullptr)
                return false;

            // Per formation to spawn, a weighted formation; the factions flying any of its
            // ship classes, each once.
            std::vector<unsigned int> classFactions;
            for (int index = 0; index < lane->FormationsToSpawn; ++index)
            {
                std::list<RandEncFormation>::iterator const formation =
                    RandEncPickWeighted(&lane->Formations, &RandEncFormation::Weight);
                if (formation == lane->Formations.end())
                    continue;
                for (std::list<RandEncShipChoice>::iterator choice =
                         formation->ShipChoices.begin();
                     choice != formation->ShipChoices.end(); ++choice)
                {
                    std::vector<unsigned int> factions;
                    GetNpcClassFactions(&choice->ShipClasses, &factions);
                    for (std::vector<unsigned int>::iterator it = factions.begin();
                         it != factions.end(); ++it)
                    {
                        if (std::find(classFactions.begin(), classFactions.end(), *it) ==
                            classFactions.end())
                            classFactions.insert(classFactions.end(), *it);
                    }
                }
            }

            // The zone's population pairs of those factions.
            std::list<std::pair<unsigned int, float>> populated;
            std::list<std::pair<unsigned int, float>> allowed;
            {
                WeightedVector<unsigned int> const populationCopy(*population);
                for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                         populationCopy.Items.begin();
                     it != populationCopy.Items.end(); ++it)
                {
                    if (std::find(classFactions.begin(), classFactions.end(), it->first) !=
                        classFactions.end())
                        populated.push_back(*it);
                }
            }

            // Those hostile to the player.
            int const vibe = lane->Player->GetReputation();
            CollectHostilePairs(&populated, vibe, &allowed);

            // None -> the ring is dropped (TargetTradelane = 0) and nothing is
            // armed; else a random attacker and the ship choices it cannot fly erased.
            if (allowed.size() == 0)
            {
                lane->TargetTradelane = 0;
                return false;
            }
            int const count = (int)allowed.size();
            int pick = 0;
            if (count - 1 != 0)
                pick = RandomIndex(count);
            std::list<std::pair<unsigned int, float>>::iterator picked = allowed.begin();
            for (unsigned int step = (unsigned int)pick; step != 0; --step)
                ++picked;
            lane->AttackerRep = (int)picked->first;

            for (std::list<RandEncFormation>::iterator formation = lane->Formations.begin();
                 formation != lane->Formations.end(); ++formation)
            {
                std::list<RandEncShipChoice>::iterator choice = formation->ShipChoices.begin();
                while (choice != formation->ShipChoices.end())
                {
                    if (FactionHasNpcClass((unsigned int)lane->AttackerRep,
                                           &choice->ShipClasses))
                        ++choice;
                    else
                        choice = formation->ShipChoices.erase(choice);
                }
            }
        }

        m_AttackArmed = true;
        return false;
    }

    if (messageID == pub::Controller::Message::HEARTBEAT)
    {
        // A player with no ship in space (docked, or dead) neither fires the attack nor
        // becomes its target.
        CContentPlayerShip* const playerShip = lane->Player->GetShipObject();

        // Armed -> fire once the player's ship is within 10000 of the ring: the squared
        // distance (GetObjectDistanceSq, -1.0 when a location fails), truncated to 64 bits and
        // cut to its low 32 bits, against 100000000, signed.
        if (m_AttackArmed && playerShip != nullptr)
        {
            unsigned int shipID = playerShip->SpaceObjID;
            double const distanceSq = GetObjectDistanceSq(&lane->TargetTradelane, &shipID);
            int const truncated = (int)(
                (unsigned int)(long long)distanceSq);
            if (truncated <= 100000000)
                trigger = true;
        }
        // Without a target (GotoTargetID masked with ID_VALUE_MASK) the named ship
        // (FindObjectIDByName on System with the controller id) or else the player's ship.
        if ((lane->GotoTargetID & ID_VALUE_MASK) != 0)
            return trigger;

        if (lane->TargetShipName.Length != 0)
        {
            unsigned int const targetID =
                lane->System->FindObjectIDByName(&lane->TargetShipName, lane->ControllerID);
            if (targetID != 0)
            {
                lane->GotoTargetID = targetID;
                return trigger;
            }
        }
        if (playerShip != nullptr)
            lane->GotoTargetID = playerShip->SpaceObjID;
        return trigger;
    }

    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        if (lane->TlAttackChance <= TL_ATTACK_CHANCE_RESET_LIMIT)
            lane->TlAttackChance = lane->TlAttackChanceReadIn;
    }
    return trigger;
}

// Same frame as the SP parse (state saved and
// restored, [RandomEncounter] / [MsnRandEnc] with a value), with the lane keys.
// Retail: 0x06f82b90
void CRandEncTLPopulator::Parse(INIReader* reader, CRandEncParams* params)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    INIReader::State saved;
    reader->GetState(saved);
    if ((reader->IsHeader("RandomEncounter") || reader->IsHeader("MsnRandEnc")) &&
        reader->ReadValue())
    {
        do
        {
            if (reader->IsValue("target_tradelane_name"))
            {
                lane->TargetTradelane = pub::GetNicknameID(reader->GetValueString(0));
            }
            else if (reader->IsValue("target_tradelane"))
            {
                lane->TargetTradelane = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("target_ship_name"))
            {
                lane->TargetShipName = reader->GetValueString(0);
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)lane->AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                lane->AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                lane->AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                lane->PilotID.ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                lane->PilotID.ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance"))
            {
                lane->TlAttackChanceReadIn = reader->GetValueInt(0);
                lane->TlAttackChance = reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance_read_in"))
            {
                lane->TlAttackChanceReadIn = reader->GetValueInt(0);
            }
            else if (reader->IsValue("formation") || reader->IsValue("saved_formation"))
            {
                // "formation" names both by value 0; "saved_formation" gives the ids as
                // numbers (value 0 for both).
                RandEncFormation formation;
                formation.Nickname.Clear();
                if (reader->IsValue("formation"))
                {
                    formation.Nickname.ID = CreateID(reader->GetValueString(0));
                    unsigned int const formationID = CreateID(reader->GetValueString(0));
                    formation.FormationArch = FindFormation(&formationID);
                }
                else
                {
                    formation.Nickname.ID = (unsigned int)reader->GetValueInt(0);
                    unsigned int const formationID =
                        (unsigned int)reader->GetValueInt(0);
                    formation.FormationArch = FindFormation(&formationID);
                }
                ParseRandEncFormationValues(reader, lane, &formation, true);
            }
            else if (reader->IsValue("orientation"))
            {
                lane->SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * RAND_ENC_DEG_TO_RAD);
                if (!reader->IsValueEmpty(1))
                    lane->SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                lane->EmptyPosRadius = (int)reader->GetValueFloat(0);    // truncated
            }
            else if (reader->IsValue("label"))
            {
                lane->Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("num_forms"))
            {
                lane->NumFormsMin = reader->GetValueInt(0);
                lane->NumFormsMax = reader->GetValueInt(1);
                lane->FormationsToSpawn =
                    RandomIndex(lane->NumFormsMax - lane->NumFormsMin + 1) +
                    lane->NumFormsMin;
            }
        } while (reader->ReadValue());
    }
    reader->SetState(saved);
}

// Retail: 0x06f83280
void CRandEncTLPopulator::Reset(CRandEncParams* params)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    m_AttackArmed = false;
    lane->GotoTargetID = 0;
    lane->TlAttackChance = lane->TlAttackChanceReadIn;
    lane->TargetTradelane = 0;
}

// Retail: 0x06f80680
bool CRandEncSPPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    bool trigger = false;

    if (messageID != pub::Controller::Message::HEARTBEAT)
    {
        if (messageID == pub::Controller::Message::SPACE_EXIT)
            Reset(params);
        return trigger;
    }

    // A player with a ship object and a system; a ship in a trade lane stops
    // the encounter.
    CContentPlayerState* const player = space->Player;
    if (player == nullptr)
        return trigger;
    CContentPlayerShip* const ship = player->GetShipObject();
    CSystemInfo* const playerSystem = player->GetSystemRecord();
    if (player->GetShipObject() == nullptr || playerSystem == nullptr || ship == nullptr)
        return trigger;
    if (ship->IsInTradeLane())
        return trigger;

    // System = the player's system; without a target (GotoTargetID masked with
    // ID_VALUE_MASK) the named ship (FindObjectIDByName with the controller id) or else the
    // player's ship becomes both GotoTargetID and TargetObjectID.
    CSystemInfo* const system = player->GetSystemRecord();
    space->System = system;
    if ((space->GotoTargetID & ID_VALUE_MASK) == 0)
    {
        unsigned int targetID;
        if (space->TargetShipName.Length == 0)
        {
            targetID = player->GetShipObject()->SpaceObjID;
        }
        else
        {
            targetID = system->FindObjectIDByName(&space->TargetShipName, space->ControllerID);
            if (targetID == 0)
                targetID = player->GetShipObject()->SpaceObjID;
        }
        space->GotoTargetID = targetID;
        space->TargetObjectID = targetID;
    }

    // The activation. An unset type becomes "time".
    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
        space->ActivationType = RAND_ENC_ACTIVATION_TIME;
    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME)
    {
        // Only an exact 0 picks the threshold between the truncated bounds
        // ([0] high, [1] low).
        if (space->CumulativeTime == 0.0f)
        {
            int const high = (int)space->ActivationTime[0];
            int const low = (int)space->ActivationTime[1];
            int const picked = RandomIndex(high - low + 1) + low;
            space->CumulativeTime = (float)(
                (long long)(unsigned int)picked);
        }
        // Below the threshold (or unordered) the message's seconds are added; otherwise both
        // are zeroed and the encounter fires.
        if (!(m_ElapsedTime >= space->CumulativeTime))
        {
            m_ElapsedTime = m_ElapsedTime + *static_cast<float const*>(messageParms);
        }
        else
        {
            space->CumulativeTime = 0.0f;
            m_ElapsedTime = 0.0f;
            trigger = true;
        }
    }
    else if (space->ActivationType == RAND_ENC_ACTIVATION_LOCATION)
    {
        // Fires unless the (squared) range is below the squared distance (or unordered).
        double const distanceSq =
            GetObjectDistanceSqTo(&space->GotoTargetID, space->ActivationLocation);
        if ((double)space->ActivationRange >= distanceSq)
            trigger = true;
    }

    // Without an attacker_rep the target's zone must be populated; this runs whether or not
    // the activation fired.
    WeightedVector<unsigned int> const* population = nullptr;
    if (space->AttackerRep == -1)
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(space->GotoTargetID, position, orientation) != 0)
            return false;
        space->TargetZone = space->System->FindSmallestZoneAt(&position);
        if (space->TargetZone == nullptr)
            return false;
        population = space->TargetZone->GetPopulationFactions();
        if (population == nullptr)
            return false;
    }
    if (!trigger)
        return trigger;

    if (space->PilotID.IsEmpty())
        space->PilotID.ID = CreateID("pilot_0");

    // The formation count, the range defaulting to 1..3.
    if (space->FormationsToSpawn == 0)
    {
        if (space->NumFormsMin == 0)
            space->NumFormsMin = 1;
        if (space->NumFormsMax == 0)
            space->NumFormsMax = 3;
        int const maximum = space->NumFormsMax;
        int const minimum = space->NumFormsMin;
        space->FormationsToSpawn = RandomIndex(maximum - minimum + 1) + minimum;
    }

    // Three default spawn points behind the target.
    if (space->Positions.size() == 0)
    {
        PushDefaultSpawnPoint(space, 0.0f, -3000.0f, 80.0f);
        PushDefaultSpawnPoint(space, 2000.0f, -3500.0f, 2.5f);
        PushDefaultSpawnPoint(space, -2000.0f, -3500.0f, 2.5f);
    }

    if (space->AttackerRep != -1)
        return trigger;

    // Every faction that flies one of the ship classes of any formation, each once.
    std::vector<unsigned int> classFactions;
    for (std::list<RandEncFormation>::iterator formation = space->Formations.begin();
         formation != space->Formations.end(); ++formation)
    {
        for (std::list<RandEncShipChoice>::iterator choice = formation->ShipChoices.begin();
             choice != formation->ShipChoices.end(); ++choice)
        {
            std::vector<unsigned int> factions;
            GetNpcClassFactions(&choice->ShipClasses, &factions);
            for (std::vector<unsigned int>::iterator it = factions.begin(); it != factions.end();
                 ++it)
            {
                if (std::find(classFactions.begin(), classFactions.end(), *it) ==
                    classFactions.end())
                    classFactions.insert(classFactions.end(), 1, *it);
            }
        }
    }

    // The zone's population pairs whose faction is in that set, in population order (a copy
    // of the weighted vector is walked).
    std::list<std::pair<unsigned int, float>> populated;
    std::list<std::pair<unsigned int, float>> allowed;
    {
        WeightedVector<unsigned int> const populationCopy(*population);
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 populationCopy.Items.begin();
             it != populationCopy.Items.end(); ++it)
        {
            if (std::find(classFactions.begin(), classFactions.end(), it->first) !=
                classFactions.end())
                populated.push_back(*it);
        }
    }

    // Those hostile to the target -- the player's reputation
    // when the target is the player's ship, else pub::SpaceObj::GetRep (its
    // result is not tested; the port's GetRep writes 0 before any failure).
    if (player->GetShipObject()->SpaceObjID == space->GotoTargetID)
    {
        int const vibe = player->GetReputation();
        CollectHostilePairs(&populated, vibe, &allowed);
    }
    else
    {
        int vibe = 0;
        pub::SpaceObj::GetRep(space->GotoTargetID, vibe);
        CollectHostilePairs(&populated, vibe, &allowed);
    }

    // None -> no spawn; else a random one becomes the attacker and every
    // ship choice that faction cannot fly (FactionHasNpcClass) is erased from its formation.
    if (allowed.size() == 0)
    {
        trigger = false;
        return trigger;
    }
    int const count = (int)allowed.size();
    int index = 0;
    if (count - 1 != 0)
        index = RandomIndex(count);
    std::list<std::pair<unsigned int, float>>::iterator picked = allowed.begin();
    for (unsigned int step = (unsigned int)index; step != 0; --step)
        ++picked;
    space->AttackerRep = (int)picked->first;

    for (std::list<RandEncFormation>::iterator formation = space->Formations.begin();
         formation != space->Formations.end(); ++formation)
    {
        std::list<RandEncShipChoice>::iterator choice = formation->ShipChoices.begin();
        while (choice != formation->ShipChoices.end())
        {
            if (FactionHasNpcClass((unsigned int)space->AttackerRep,
                                   &choice->ShipClasses))
                ++choice;
            else
                choice = formation->ShipChoices.erase(choice);
        }
    }
    return trigger;
}

// The reader's state is saved first and restored at
// the end (GetState / SetState); only a [RandomEncounter] or [MsnRandEnc] section with a
// value is read.
// Retail: 0x06f81120
void CRandEncSPPopulator::Parse(INIReader* reader, CRandEncParams* params)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    INIReader::State saved;
    reader->GetState(saved);
    if ((reader->IsHeader("RandomEncounter") || reader->IsHeader("MsnRandEnc")) &&
        reader->ReadValue())
    {
        do
        {
            if (reader->IsValue("label"))
            {
                space->Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("activation_type"))
            {
                // Only while no activation was read (ActivationType still
                // RAND_ENC_ACTIVATION_TIME_CUMULATIVE). The location range is stored squared.
                char const* const type = reader->GetValueString(0);
                if (_stricmp(type, "location") == 0)
                {
                    if (space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                    {
                        space->ActivationLocation.x = reader->GetValueFloat(1);
                        space->ActivationLocation.y = reader->GetValueFloat(2);
                        space->ActivationLocation.z = reader->GetValueFloat(3);
                        double const range = reader->GetValueFloat(4);
                        space->ActivationRange =
                            (int)(reader->GetValueFloat(4) * range);   // truncated
                        space->ActivationType = RAND_ENC_ACTIVATION_LOCATION;
                    }
                }
                else if (_stricmp(type, "time") == 0 && space->ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                {
                    // [1] = value 1, [0] = value 2; the start time is a (rand() * range) >> 15
                    // pick between their truncations, converted as an unsigned 64-bit value.
                    space->ActivationTime[1] = reader->GetValueFloat(1);
                    space->ActivationTime[0] = reader->GetValueFloat(2);
                    int const high = (int)space->ActivationTime[0];
                    int const low = (int)space->ActivationTime[1];
                    int const picked = RandomIndex(high - low + 1) + low;
                    space->ActivationType = RAND_ENC_ACTIVATION_TIME;
                    space->CumulativeTime = (float)(
                        (long long)(unsigned int)picked);
                }
            }
            else if (reader->IsValue("target_ship_name"))
            {
                space->TargetShipName = reader->GetValueString(0);
            }
            else if (reader->IsValue("formation"))
            {
                // Value 0 is both the nickname and the formation.
                RandEncFormation formation;
                formation.Nickname.Clear();
                formation.Nickname.ID = CreateID(reader->GetValueString(0));
                unsigned int const formationID = CreateID(reader->GetValueString(0));
                formation.FormationArch = FindFormation(&formationID);
                ParseRandEncFormationValues(reader, space, &formation, false);
            }
            else if (reader->IsValue("formation_position"))
            {
                RandEncPosition position;
                position.Position.x = reader->GetValueFloat(0);
                position.Position.y = reader->GetValueFloat(1);
                position.Position.z = reader->GetValueFloat(2);
                position.Weight = 1.0f;
                space->Positions.push_back(position);
            }
            else if (reader->IsValue("orientation"))
            {
                // Degrees and an optional distance.
                space->SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * RAND_ENC_DEG_TO_RAD);
                if (!reader->IsValueEmpty(1))
                    space->SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                space->EmptyPosRadius = (int)reader->GetValueFloat(0);   // truncated
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)space->AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                space->AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                space->AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                space->PilotID.ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                space->PilotID.ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("num_forms"))
            {
                space->NumFormsMin = reader->GetValueInt(0);
                space->NumFormsMax = reader->GetValueInt(1);
                space->FormationsToSpawn =
                    RandomIndex(space->NumFormsMax - space->NumFormsMin + 1) +
                    space->NumFormsMin;
            }
            else if (reader->IsValue("arrival_obj"))
            {
                // A number as is, else a nickname.
                if (MsvcrtAtoi(reader->GetValueString(0)) != 0)
                    space->DockTarget = (unsigned int)reader->GetValueInt(0);
                else
                    space->DockTarget = pub::GetNicknameID(reader->GetValueString(0));
            }
        } while (reader->ReadValue());
    }
    reader->SetState(saved);
}

// Retail: 0x06f818d0
void CRandEncSPPopulator::Reset(CRandEncParams* params)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    space->GotoTargetID = 0;
    space->CumulativeTime = 0.0f;
    m_ElapsedTime = 0.0f;
}
