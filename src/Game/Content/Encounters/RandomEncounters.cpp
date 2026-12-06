// The random encounter parameters and their factories (TU31) and the TL_Attack and SP_Attack
// parameter objects and populators (TU59, TU60), declared in RandomEncounters.h.
//
// Retail: Content.dll, TU31 (06efb550-06efc9a7), TU59 (06f80410-06f81120) and TU60
// (06f81120-06f83ec0).

#include "RandomEncounters.h"

#include "NPCs/Cargo.h"          // GetNpcClassFactions, GetVibeFeelingMask, FactionHasNpcClass
#include "Core/ContentInternal.h"    // ContentMathEngine
#include "Core/ContentPlayerState.h"
#include "Core/StaticIDs.h"
#include "SpaceSupport/DockQueues.h"     // PlaceFormationBlocks (FUN_06f66c80)
#include "EncounterParameters.h"    // EncounterShip
#include "Formations.h"     // FindFormation (FUN_06efd1a0), SetMatrixIdentity
#include "Guides/Guides.h"         // CGuideDesc, SpawnPlan
#include "Missions/MissionObject.h"  // MissionDirectiveList
#include "NPCs/NpcNames.h"       // PickNpcNameGender, BuildNpcName, CreateNpcNameReputation
#include "NPCs/ContentNpcShip.h"        // CContentNpcShipParams, ApplyNpcShipArch, ApplyNpcShipFaction
#include "NPCs/NpcArchetypes.h"       // NpcShipArch
#include "PatrolPath.h"    // PatrolPath::GetZoneSegments
#include "Core/ContentRef.h"      // RefHandle (FUN_06f28e10 holders)
#include "Core/RandomIndex.h"
#include "Missions/MissionCnd.h"     // GetObjectDistanceSq (FUN_06f242e0)
#include "Missions/MissionObjList.h" // CreateObjListDirective, CObjListDelay (TU40)
#include "Missions/ObjListDirective.h"
#include "RandomMissions/RandomMissionDB.h"
#include "SpaceSupport/SpawnPlacement.h"   // SetLeaderGuideTargets (TU53 FUN_06f63cc0)
#include "Universe/SystemInfo.h"     // CSystemInfo
#include "Universe/SystemZoneEnumerator.h" // SystemZone
#include "Common/Csys.h"    // Matrix (pub::SpaceObj::GetLocation)
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Port/MsvcrtCompat.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string.h>

// =======================================================================================
// TU31 -- random encounter parameters and the factories of their two halves
// =======================================================================================

// Helpers local to this file.
namespace
{

    // DAT_06fb7b40: the turn of a spawned formation towards its target, (double)(float)pi.
    double const RAND_ENC_TURN_ANGLE = 3.1415927410125732;

    // The weighted pick inlined three times in TU31 -- RandEncPickWeighted (RandomEncounters.h).
    template <typename ElementType>
    typename std::list<ElementType>::iterator PickWeighted(std::list<ElementType>* elements,
                                                        float ElementType::*weight)
    {
        return RandEncPickWeighted(elements, weight);
    }
} // namespace

// FUN_06efb550. +0x0c, +0x10 and +0x88 are left unset in retail (the port starts them at
// 0 / null).
CRandEncParams::CRandEncParams()
{
    m_PilotID.Clear();
}

// FUN_06efb710: the member lists' destructors.
CRandEncParams::~CRandEncParams()
{
}

// FUN_06efc2d0. bForced is not read. Each formation takes a weighted position out of the copy
// of Positions, but its value is not read: every formation spawns at the same
// PlaceFacingAnchor point (moved when occupied), turned 180 degrees towards the target.
void CRandEncParams::Spawn(bool forced)
{
    (void)forced;
    m_ShipNameCounter = 0;
    m_ShipsSpawned = 0;
    Vector targetPosition;
    Matrix targetRotation;
    pub::SpaceObj::GetLocation(m_TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(m_Positions);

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
    CreateObjListDirective(OBJLIST_GOTO_SHIP, &leader.pointer);
    CObjListGotoShip* const objListGotoShip = static_cast<CObjListGotoShip*>(leader.pointer);
    objListGotoShip->SetTarget(&m_GotoTargetID, 200.0f, -1.0f);
    objListGotoShip->GetMutableOp().m_GotoCruise = 0;
    objListGotoShip->GetMutableOp().m_FlyThrough = 1;
    leaderDirectives.m_Items.push_back(leader.pointer);
    leader->AddRef();

    for (int index = 0; index < m_FormationsToSpawn; ++index)
    {
        std::list<RandEncPosition>::iterator const picked =
            PickWeighted(&freePositions, &RandEncPosition::weight);

        Transform target;
        target.rotation = targetRotation;
        target.translation = targetPosition;
        Transform around;
        SetMatrixIdentity(&around.rotation);
        around.translation = {0.0f, 0.0f, 0.0f};
        PlaceFacingAnchor(&target, &m_SpawnAngle, &m_SpawnDistance, &around);  // FUN_06f243d0

        CSystemInfo* const system = m_Player->GetSystemRecord();
        if (system != nullptr && m_EmptyPosRadius > 0)
        {
            unsigned int const systemID = system->GetSystemID();
            float const radius = (float)m_EmptyPosRadius;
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
        SpawnFormation(&placement, -1, &leaderDirectives.m_Items, nullptr, nullptr, 0, m_DockTarget);
    }
    m_FormationsToSpawn = 0;
    if (leader.pointer != nullptr)
    {
        leader.pointer->Release();
        leader.pointer = nullptr;
    }
}

// FUN_06efba30. Longevity 24.0f / -1.0f is DAT_06fb7ae0 / DAT_06fb7adc. The ship class id of
// the chosen classes (FUN_06f580d0) forms a one-id line that is tried first, the classes
// themselves second (FUN_06f35890 with level -1); no arch drops the blocks and returns false.
// Retail also builds an unused name block (UnusedName: it has EH states) and an unused default
// name request (FUN_06f31650; no destructor, no EH state, not reproduced).
bool CRandEncParams::SpawnFormation(Transform const* placement, int count,
                                    std::list<CObjListDirective*> const* directives,
                                    std::list<RandEncShipChoice> const* choices,
                                    std::list<FixedString<0x30>>* names, int priority,
                                    unsigned int dockTarget)
{
    CSystemInfo* const system = m_Player->GetSystemRecord();
    if (system == nullptr)
        return false;
    std::list<RandEncFormation>::iterator const picked =
        PickWeighted(&m_Formations, &RandEncFormation::weight);
    if (picked == m_Formations.end())
        return false;
    RandEncFormation& formation = *picked;
    if (count == -1)
    {
        int const range = formation.maxCount - formation.minCount + 1;
        formation.count = RandomIndex(range) + formation.minCount;
    }
    else
    {
        formation.count = count;
    }

    std::list<CContentNpcShipParams> blocks;
    m_ShipsSpawned += formation.count;
    bool const noDockTarget = (dockTarget & ID_VALUE_MASK) == 0;
    for (int index = 0; index < formation.count; ++index)
    {
        CContentNpcShipParams params;
        // Never read; built right after the ship block, dies at the end of the iteration
        // (dtor FUN_06ef4e60).
        NpcNameParams unusedName;
        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", m_ShipNameCounter);
            ++m_ShipNameCounter;
            params.m_Nickname = nickname;
        }
        else
        {
            params.m_Nickname = names->front().data;
            names->pop_front();
        }
        params.m_ControllerID = m_ControllerID;
        params.m_Orientation = placement->rotation;
        params.m_Position = placement->translation;
        params.m_Longevity = noDockTarget ? 24.0f : -1.0f;
        params.m_Priority = priority;
        for (std::list<unsigned int>::iterator label = m_Labels.begin(); label != m_Labels.end();
             ++label)
            params.m_LabelIDs.push_back(*label);

        // Retail reads the classes of the list's head when nothing is picked (undefined);
        // the port leaves them empty.
        EncounterShip memberLine;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                PickWeighted(&formation.shipChoices, &RandEncShipChoice::weight);
            if (choice != formation.shipChoices.end())
                memberLine.shipClasses = choice->shipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            memberLine.shipClasses = choice->shipClasses;
        }
        IDString classID;
        classID.Clear();
        FindShipClassByMembers(&classID.m_ID, memberLine.shipClasses);
        EncounterShip classLine;
        if (std::find(classLine.shipClasses.begin(), classLine.shipClasses.end(), classID.m_ID) ==
            classLine.shipClasses.end())
            classLine.shipClasses.insert(classLine.shipClasses.end(), classID.m_ID);

        NpcShipArch* arch = PickFactionShipLineArch((unsigned int)m_AttackerRep,
                                                     &classLine, -1);
        if (arch == nullptr)
            arch = PickFactionShipLineArch((unsigned int)m_AttackerRep, &memberLine, -1);
        if (arch == nullptr)
            return false;

        // The name block dies right after the level store, before the leader's directives.
        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)m_AttackerRep, &name);
            NpcNameRequest request;
            if (BuildNpcName((unsigned int)m_AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)m_AttackerRep, name.gender,
                                    &params);
                ApplyNpcShipArch(&params, arch, nullptr, nullptr);
                if (params.m_ReputationHandle != nullptr)
                    params.m_ReputationHandle->Release();                     // FUN_06f28e10
                params.m_ReputationHandle = nullptr;
                CreateNpcNameReputation(&name, &params.m_ReputationHandle);
            }
            params.m_Level = arch->m_Level;
        }

        // The leader's directives, each AddRef'ed.
        if (index == 0)
        {
            for (std::list<CObjListDirective*>::const_iterator it = directives->begin();
                 it != directives->end(); ++it)
            {
                params.m_Directives.m_Items.push_back(*it);
                (*it)->AddRef();
            }
        }
        blocks.push_back(params);                                          // FUN_06efc860
    }

    PlaceFormationBlocks(&blocks, formation.formation, placement);
    system->CreateNpcShips(&blocks, dockTarget, nullptr);
    return true;
}

// FUN_06efb830.
bool __cdecl CreateRandEncParams(char const* name, CRandEncParams** out)
{
    CRandEncParams* created = nullptr;
    if (_stricmp(name, "TLParams") == 0)
        created = new CRandEncTLParams();                                  // new 0xbc, 06f81bb0
    else if (_stricmp(name, "SPParams") == 0)
        created = new CRandEncSPParams();                                  // new 0xc4, 06f804d0
    *out = created;
    return created != nullptr;
}

// FUN_06efb8e0.
bool __cdecl CreateRandEncParamsByType(int type, CRandEncParams** out)
{
    *out = nullptr;
    if (type == RAND_ENC_PARAMS_SP)
        *out = new CRandEncSPParams();
    else if (type == RAND_ENC_PARAMS_TL)
        *out = new CRandEncTLParams();
    return *out != nullptr;
}

// FUN_06efb980: the 0xc-byte objects are built inline.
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
// TU59 / TU60 -- the SP_Attack and TL_Attack parameter objects and populators
// =======================================================================================

// Helpers local to this file.
namespace
{
    // The "formation" lines of both dumps: Header with (nickname, +0x08, min, max), then
    // ", %u, %f" (ship class id FUN_06f580d0, weight) per ship choice, then "\n".
    // bNameAsNumber: the TL format prints get_string()'s pointer with %u (retail quirk).
    void DumpRandEncFormations(FILE* file, CRandEncParams* params, char const* header,
                               bool nameAsNumber)
    {
        for (std::list<RandEncFormation>::iterator it = params->m_Formations.begin();
             it != params->m_Formations.end(); ++it)
        {
            char const* const name = it->nickname.GetString();
            if (nameAsNumber)
                std::fprintf(file, header,
                             (unsigned int)reinterpret_cast<std::uintptr_t>(name),
                             (double)it->parsedWeight, it->minCount, it->maxCount);
            else
                std::fprintf(file, header, name, (double)it->parsedWeight,
                             it->minCount, it->maxCount);
            for (std::list<RandEncShipChoice>::iterator choice = it->shipChoices.begin();
                 choice != it->shipChoices.end(); ++choice)
            {
                IDString classID;
                classID.Clear();
                FindShipClassByMembers(&classID.m_ID, choice->shipClasses);
                std::fprintf(file, ", %u, %f", classID.m_ID, (double)choice->weight);
            }
            std::fprintf(file, "\n");
        }
    }

    // DAT_06fb6060: degrees to radians (float).
    float const RAND_ENC_DEG_TO_RAD = 0.017453292f;

    // DAT_06fb7b40: the turn of a spawned formation towards its target, (double)(float)pi
    // (shared with TU31).
    double const RAND_ENC_LANE_TURN_ANGLE = 3.1415927410125732;

    // FUN_06f83ec0 (cdecl): *Out = TransformMatrix(*Matrix, *Source) through a local (math
    // engine slot +0x2c).
    void TransformByMatrix(Vector* out, Matrix const* mat, Vector const* source)
    {
        Vector result;
        ContentMathEngine()->TransformMatrix(result, *mat, *source);
        *out = result;
    }

    // FUN_06f83f10 (cdecl): *Out = MulMatrix(*A, *B) through a local (slot +0x20), copied as
    // 9 dwords.
    void MultiplyMatrices(Matrix* out, Matrix const* a, Matrix const* b)
    {
        Matrix result;
        ContentMathEngine()->MulMatrix(result, *a, *b);
        *out = result;
    }

    // FUN_06f24370 (cdecl; only caller the SP Accept): the squared distance from
    // the object to Point (by value), -1.0f (DAT_06fb5e84) when pub::SpaceObj::GetLocation
    // fails. Summed on the x87 stack as (dz^2 + dy^2) + dx^2 and returned unrounded.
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
    // unsigned 64-bit value and stored as float; pushed with FUN_06f7ae20 at the end of +0x28.
    void PushDefaultSpawnPoint(CRandEncParams* params, float x, float z, float weight)
    {
        int const y = RandomIndex(0xc9);
        RandEncPosition point;
        point.position = {x, (float)(long long)(unsigned int)y, z};
        point.weight = weight;
        params->m_Positions.push_back(point);
    }

    // The stretch of the lane the player travelled, inlined twice in the TL Accept: the first
    // ring equal to +0xb0 (the exit) gets pub::SpaceObj::GetTradelaneNextAndPrev (the result
    // is not tested; retail's two out locals are uninitialised, the port's start at 0). Its
    // "next" being +0xac (the entry) means travel towards the lane's start: +0xa8 = -1 and
    // the rings before the exit stay, without the first; otherwise +0xa8 = 1 and the rings
    // from the exit on stay, without the last. The second erase needs a non-empty vector. No
    // exit ring on the lane: nothing changes.
    void TrimTravelledRings(CRandEncTLParams* lane, std::vector<TradeLaneRing>* rings)
    {
        std::vector<TradeLaneRing>::iterator exit = rings->begin();
        while (exit != rings->end() && exit->m_ObjectID != lane->m_ExitRing)
            ++exit;
        if (exit == rings->end())
            return;
        unsigned int next = 0;
        unsigned int prev = 0;
        pub::SpaceObj::GetTradelaneNextAndPrev(exit->m_ObjectID, next, prev);
        if (next == lane->m_EntryRing)
        {
            lane->m_Direction = -1;
            rings->erase(exit, rings->end());
            if (!rings->empty())
                rings->erase(rings->begin());
        }
        else
        {
            lane->m_Direction = 1;
            rings->erase(rings->begin(), exit);
            if (!rings->empty())
                rings->erase(rings->end() - 1);
        }
    }

    // One default spawn point of the TL Accept: x as given, y 0, z = Direction * ZScale (int
    // product); pushed with FUN_06f7ae20.
    void PushLaneSpawnPoint(CRandEncTLParams* lane, float x, int zScale, float weight)
    {
        RandEncPosition point;
        point.position = {x, 0.0f, (float)(lane->m_Direction * zScale)};
        point.weight = weight;
        lane->m_Positions.push_back(point);
    }

    // The attacker filter of the SP Accept (inlined twice): over a copy of Populated,
    // Allowed gets every pair whose group is hostile to Vibe (GetVibeFeelingMask & 4).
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
    // (FUN_06efd1a0). Value 1 float, values 2 / 3 the ship count range, then from value 4
    // pairs of (ship class name, weight): a known, non-empty ship class (FUN_06f58080) adds a
    // choice {its members, weight}. SP copies the name through a 0x40 string first; TL skips
    // a pair whose weight value is empty. The copy pushed into +0x44 gets +0x24 = value 1.
    void ParseRandEncFormationValues(INIReader* reader, CRandEncParams* params,
                                     RandEncFormation* formation, bool laneRules)
    {
        formation->parsedWeight = reader->GetValueFloat(1);
        formation->minCount = reader->GetValueInt(2);
        formation->maxCount = reader->GetValueInt(3);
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
                classID = CreateID(className.data);
            }
            std::vector<unsigned int>* const members = FindShipClass(&classID);
            if (members == nullptr || members->empty())
                continue;
            if (laneRules && reader->IsValueEmpty(index + 1))
                continue;
            RandEncShipChoice choice;
            choice.weight = reader->GetValueFloat(index + 1);
            choice.shipClasses = *members;
            formation->shipChoices.push_back(choice);
        }
        RandEncFormation copy(*formation);
        copy.weight = formation->parsedWeight;
        params->m_Formations.push_back(copy);
    }

    // The "num_forms" line of both dumps: only with a minimum; a zero maximum becomes the
    // number of formations first.
    void DumpRandEncNumForms(FILE* file, CRandEncParams* params)
    {
        if (params->m_NumFormsMin == 0)
            return;
        if (params->m_NumFormsMax == 0)
            params->m_NumFormsMax = (int)params->m_Formations.size();
        std::fprintf(file, "num_forms = %d, %d\n", params->m_NumFormsMin, params->m_NumFormsMax);
    }
} // namespace

// LAB_06f5e540.
int CRandEncTLParams::GetType()
{
    return RAND_ENC_PARAMS_TL;
}

// FUN_06f83af0: pub::SpaceObj::DrainShields on the ring (+0xb4, result not read), then with
// bForced the base body. Otherwise each formation spawns at a weighted spawn point (removed
// from a local copy) turned by the ring's orientation, rotated by turn * orientation, with
// one 25 s "Delay" directive (factory type 1, Op +0x08 = 1); afterwards +0x38 = 0.
void CRandEncTLParams::Spawn(bool forced)
{
    pub::SpaceObj::DrainShields(m_TargetTradelane);
    if (forced)
    {
        CRandEncParams::Spawn(true);
        return;
    }

    // Retail leaves the location unset when GetLocation fails; the port starts it at zero.
    Vector targetPosition = {0.0f, 0.0f, 0.0f};
    Matrix targetRotation;
    std::memset(&targetRotation, 0, sizeof(targetRotation));
    m_ShipNameCounter = 0;
    pub::SpaceObj::GetLocation(m_TargetObjectID, targetPosition, targetRotation);
    std::list<RandEncPosition> freePositions(m_Positions);
    // The frame holds a second copy of the target's rotation next to TargetRotation.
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
    CreateObjListDirective(OBJLIST_DELAY, &leader.pointer);
    CObjListDelay* const delay = static_cast<CObjListDelay*>(leader.pointer);
    delay->SetDelay(25.0f);                                                // FUN_06f27940
    delay->m_Op.m_Priority = 1;                                                // +0x114
    leaderDirectives.m_Items.push_back(leader.pointer);                      // FUN_06f1e390
    leader->AddRef();

    for (int index = 0; index < m_FormationsToSpawn; ++index)
    {
        // Deviation: with nothing picked (an empty copy or a zero sum) retail goes on with the
        // list head's uninitialised value and frees the head itself (undefined); the port
        // skips that formation.
        std::list<RandEncPosition>::iterator const picked =
            RandEncPickWeighted(&freePositions, &RandEncPosition::weight);
        if (picked == freePositions.end())
            continue;

        Vector pointOffset;
        Vector const point = {picked->position.x, picked->position.y, picked->position.z};
        TransformByMatrix(&pointOffset, &targetMatrix, &point);
        placement.translation.x = targetPosition.x + pointOffset.x;       // FUN_06f0bb80
        placement.translation.y = targetPosition.y + pointOffset.y;
        placement.translation.z = targetPosition.z + pointOffset.z;

        freePositions.erase(picked);

        Matrix rotation;
        MultiplyMatrices(&rotation, &turn, &targetMatrix);
        placement.rotation = rotation;
        SpawnLaneFormation(&placement, -1, &leaderDirectives.m_Items, nullptr, nullptr);
    }

    m_FormationsToSpawn = 0;
    if (leader.pointer != nullptr)
    {
        leader.pointer->Release();
        leader.pointer = nullptr;
    }
}

// FUN_06f832b0.
bool CRandEncTLParams::SpawnLaneFormation(Transform const* placement, int count,
                                          std::list<CObjListDirective*> const* directives,
                                          std::list<RandEncShipChoice> const* choices,
                                          std::list<FixedString<0x30>>* names)
{
    // Deviation: with nothing picked retail writes the count into the list head's
    // uninitialised value and spawns from it (undefined); the port creates nothing.
    std::list<RandEncFormation>::iterator const picked =
        RandEncPickWeighted(&m_Formations, &RandEncFormation::weight);
    if (picked == m_Formations.end())
        return true;
    RandEncFormation& formation = *picked;

    if (count == -1)
    {
        int const minimum = formation.minCount;
        int const maximum = formation.maxCount;
        count = RandomIndex(maximum - minimum + 1) + minimum;
    }
    formation.count = count;

    std::list<CContentNpcShipParams> blocks;                               // FUN_06ef6b80
    for (int index = 0; index < formation.count; ++index)
    {
        // The block (FUN_06f33500), then a name block that is never read (retail dead local,
        // dtor FUN_06ef4e60); kept for the construction / destruction order.
        CContentNpcShipParams params;
        NpcNameParams unusedName;

        if (names == nullptr)
        {
            char nickname[0x60];
            std::sprintf(nickname, "rand_enc_ship_%d", m_ShipNameCounter);
            ++m_ShipNameCounter;
            params.m_Nickname = nickname;                                    // FUN_06ed0160
        }
        else
        {
            params.m_Nickname = names->front().data;
            names->pop_front();                                            // FUN_06ecfe80
        }

        // Longevity 24.0f = DAT_06fbc18c.
        params.m_ControllerID = m_ControllerID;
        params.m_Orientation = placement->rotation;
        params.m_Position = placement->translation;
        params.m_Longevity = 24.0f;
        for (std::list<unsigned int>::iterator label = m_Labels.begin(); label != m_Labels.end();
             ++label)
            params.m_LabelIDs.push_back(*label);                          // FUN_06f1e390

        // The ship classes -- a weighted ship choice (deviation: retail reads the list head's
        // value when nothing is picked; the port leaves them empty) or Choices' Index-th
        // element -- passed straight to FUN_06f35890 (only its classes are read).
        EncounterShip line;
        if (choices == nullptr)
        {
            std::list<RandEncShipChoice>::iterator const choice =
                RandEncPickWeighted(&formation.shipChoices, &RandEncShipChoice::weight);
            if (choice != formation.shipChoices.end())
                line.shipClasses = choice->shipClasses;
        }
        else
        {
            std::list<RandEncShipChoice>::const_iterator choice = choices->begin();
            for (int step = 0; step < index; ++step)
                ++choice;
            line.shipClasses = choice->shipClasses;
        }

        // No arch -> this ship is skipped.
        NpcShipArch* const arch =
            PickFactionShipLineArch((unsigned int)m_AttackerRep, &line, -1);
        if (arch == nullptr)
            continue;

        // A named pilot of the attacker faction; the arch with the encounter's pilot (+0x18);
        // the job's scan chance 1.0 (+0x4f4); the name reputation. The name block dies right
        // after the level store, before the leader directives, hence its own scope.
        {
            NpcNameParams name;
            PickNpcNameGender((unsigned int)m_AttackerRep, &name);  // FUN_06f319b0
            NpcNameRequest request;                                           // FUN_06f31650
            if (BuildNpcName((unsigned int)m_AttackerRep, &request, &name, true))
            {
                ApplyNpcShipFaction((unsigned int)m_AttackerRep, name.gender, &params);
                ApplyNpcShipArch(&params, arch, &m_PilotID, nullptr);
                params.m_Personality.m_JobParams.scanChance = 1.0f;
                if (params.m_ReputationHandle != nullptr)
                {
                    params.m_ReputationHandle->Release();                        // FUN_06f28e10
                    params.m_ReputationHandle = nullptr;
                }
                CreateNpcNameReputation(&name, &params.m_ReputationHandle);      // FUN_06f31910
            }
            params.m_Level = arch->m_Level;                                        // arch +0x24
        }

        // The leader gets the directives (one AddRef each).
        if (index == 0)
        {
            for (std::list<CObjListDirective*>::const_iterator it = directives->begin();
                 it != directives->end(); ++it)
            {
                params.m_Directives.m_Items.push_back(*it);
                (*it)->AddRef();
            }
        }
        blocks.push_back(params);                                          // FUN_06efc860
    }

    // A random segment of the ring zone's path (the GetZoneSegments result is not read) and
    // the placement plan (defaults FUN_06f83ad0). Retail indexes the segments and the first
    // block without an emptiness test.
    PatrolPath* const path = m_TargetZone->GetPath();
    std::vector<PatrolPathSegment> segments;
    path->GetZoneSegments(m_TargetZone->m_ZoneID, &segments);
    int const segmentCount = (int)segments.size();
    PatrolPathSegment const& segment = segments[RandomIndex(segmentCount)];
    SpawnPlan plan;
    plan.kind = SPAWN_PLAN_NONE;
    plan.ringID = 0;
    plan.nextRingID = 0;
    plan.dockTarget = 0;
    plan.path = path;

    // The direction ((rand() * 2) >> 15: 0 -> -1, 1 -> +1) and the point it heads for.
    plan.pathDirection = ((std::rand() * 2 / 32768) != 0) ? 1 : -1;
    if (plan.pathDirection == 1)
        plan.pathTargetPoint = segment.secondPoint;
    else
        plan.pathTargetPoint = segment.firstPoint;

    // A new type 3 guide description (FUN_06f06200) held by the first block (its own
    // reference from new is never dropped, as in retail), the plan copied into it and the
    // ring's zone.
    CContentNpcShipParams& leader = blocks.front();
    CGuideDesc* const desc = new CGuideDesc(GUIDE_TYPE_PATROL_PATH, nullptr);
    if (leader.m_GuideDesc.pointer != desc)
    {
        if (leader.m_GuideDesc.pointer != nullptr)
        {
            leader.m_GuideDesc.pointer->Release();
            leader.m_GuideDesc.pointer = nullptr;
        }
        leader.m_GuideDesc.pointer = desc;
        if (desc != nullptr)
            desc->AddRef();
    }
    static_cast<CGuideDesc*>(leader.m_GuideDesc.pointer)->m_Plan = plan;
    static_cast<CGuideDesc*>(leader.m_GuideDesc.pointer)->m_WanderZone = &m_TargetZone->m_ZoneID;

    // TU53 FUN_06f63cc0: the two trade targets of the leader's guide.
    SetLeaderGuideTargets(m_System, &static_cast<CGuideDesc*>(leader.m_GuideDesc.pointer)->m_Plan,
                          &leader);

    PlaceFormationBlocks(&blocks, formation.formation, placement);
    m_System->CreateNpcShips(&blocks, 0, nullptr);
    return true;
}

// FUN_06f81d50.
void CRandEncTLParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "TL_Attack");
    std::fprintf(file, "tl_attack_chance = %d\n", m_TlAttackChance);
    std::fprintf(file, "tl_attack_chance_read_in = %d\n", m_TlAttackChanceReadIn);
    if (!m_Formations.empty())
        DumpRandEncFormations(file, this, "saved_formation = %u, %f, %d, %d", true);
    DumpRandEncNumForms(file, this);
    if (m_TargetTradelane != 0)
        std::fprintf(file, "target_tradelane = %u\n", m_TargetTradelane);
    if (m_TargetShipName.length != 0)
        std::fprintf(file, "target_ship_name = %s\n", m_TargetShipName.data);
    if (m_AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", m_AttackerRep);
    if (m_PilotID.m_ID != 0)
        std::fprintf(file, "pilot_id = %u\n", m_PilotID.m_ID);
}

// LAB_06ee9660.
int CRandEncSPParams::GetType()
{
    return RAND_ENC_PARAMS_SP;
}

// FUN_06f80f10. "time" prints +0xb8 before +0xb4.
void CRandEncSPParams::Dump(FILE* file)
{
    std::fprintf(file, "encounter_type = %s\n", "SP_Attack");
    if (m_ActivationType == RAND_ENC_ACTIVATION_TIME)
        std::fprintf(file, "activation_type = time, %f, %f\n",
                     (double)m_ActivationTime[1], (double)m_ActivationTime[0]);
    else if (m_ActivationType == RAND_ENC_ACTIVATION_LOCATION)
        std::fprintf(file, "activation_type = location, %f, %f, %f, %d\n",
                     (double)m_ActivationLocation.x,
                     (double)m_ActivationLocation.y,
                     (double)m_ActivationLocation.z, m_ActivationRange);
    else
        std::fprintf(file, "activation_type = time_cumulative, %f\n",
                     (double)m_CumulativeTime);
    if (m_TargetShipName.length != 0)
        std::fprintf(file, "target_ship_name = %s\n", m_TargetShipName.data);
    if (!m_Formations.empty())
        DumpRandEncFormations(file, this, "formation = %s, %f, %d, %d", false);
    DumpRandEncNumForms(file, this);
    for (std::list<RandEncPosition>::iterator it = m_Positions.begin(); it != m_Positions.end(); ++it)
        std::fprintf(file, "formation_position = %f, %f, %f\n",
                     (double)it->position.x, (double)it->position.y,
                     (double)it->position.z);
    if (m_AttackerRep != -1)
        std::fprintf(file, "attacker_rep = %d\n", m_AttackerRep);
    if (m_PilotID.m_ID != 0)
        std::fprintf(file, "pilot_id = %u\n", m_PilotID.m_ID);
}

// FUN_06f81ed0. Only message 0x20 ever sets the result.
bool CRandEncTLPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    bool trigger = false;

    if (messageID == pub::Controller::Message::SPACE_EXIT)
    {
        Reset(params);                                      // virtual, slot 5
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
        CContentPlayerShip* const ship = lane->m_Player->GetShipObject();
        if (ship == nullptr || entered->shipID != ship->GetSpaceObjID())
            return trigger;

        if (lane->m_TargetTradelane == 0)
        {
            // The attack chance, rand() * 101 >> 15 against +0xa0; a failed roll raises the
            // chance by 15.
            int const roll = RandomIndex(0x65);
            if (roll > lane->m_TlAttackChance)
            {
                lane->m_TlAttackChance += 15;
                return trigger;
            }
            lane->m_EntryRing = entered->entranceRingID;
            lane->m_ExitRing = entered->exitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->systemID);
            lane->m_System = system;
            system->GetTradeLaneRingsByRing(&lane->m_EntryRing, &rings);     // FUN_06f77bd0
            TrimTravelledRings(lane, &rings);

            // A random ring of the stretch.
            if (rings.empty())
                return trigger;
            int const count = (int)rings.size();
            int index = 0;
            if (count - 1 != 0)
                index = RandomIndex(count);
            lane->m_TargetTradelane = rings[index].m_ObjectID;
            lane->m_TargetObjectID = lane->m_TargetTradelane;
        }
        else
        {
            // A scripted ring keeps its id; the direction is still derived from the lane of
            // that ring (the trimmed rings are not read afterwards).
            lane->m_TargetObjectID = lane->m_TargetTradelane;
            lane->m_EntryRing = entered->entranceRingID;
            lane->m_ExitRing = entered->exitRingID;
            CSystemInfo* const system = FindSystemInfo(&entered->systemID);
            lane->m_System = system;
            system->GetTradeLaneRingsByRing(&lane->m_TargetTradelane, &rings);
            TrimTravelledRings(lane, &rings);
        }

        // Six default spawn points along the travel direction.
        if (lane->m_Positions.size() == 0)
        {
            PushLaneSpawnPoint(lane, 0.0f, 3000, 80.0f);
            PushLaneSpawnPoint(lane, 1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, -1250.0f, 4000, 2.5f);
            PushLaneSpawnPoint(lane, 2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, -2000.0f, 5000, 5.0f);
            PushLaneSpawnPoint(lane, 0.0f, 6750, 5.0f);
        }

        if (lane->m_PilotID.IsEmpty())
            lane->m_PilotID.m_ID = CreateID("pilot_0");
        if (lane->m_FormationsToSpawn == 0)
        {
            if (lane->m_NumFormsMin == 0)
                lane->m_NumFormsMin = 1;
            if (lane->m_NumFormsMax == 0)
                lane->m_NumFormsMax = 3;
            int const maximum = lane->m_NumFormsMax;
            int const minimum = lane->m_NumFormsMin;
            lane->m_FormationsToSpawn = RandomIndex(maximum - minimum + 1) + minimum;
        }

        if (lane->m_AttackerRep == -1)
        {
            // The zone at the attacked ring (GetLocation's result is not tested) must be
            // populated.
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(lane->m_TargetTradelane, position, orientation);
            lane->m_TargetZone = lane->m_System->FindSmallestZoneAt(&position);
            if (lane->m_TargetZone == nullptr)
                return false;
            WeightedVector<unsigned int> const* const population =
                lane->m_TargetZone->GetPopulationFactions();
            if (population == nullptr)
                return false;

            // Per formation to spawn, a weighted formation; the factions flying any of its
            // ship classes, each once.
            std::vector<unsigned int> classFactions;
            for (int index = 0; index < lane->m_FormationsToSpawn; ++index)
            {
                std::list<RandEncFormation>::iterator const formation =
                    RandEncPickWeighted(&lane->m_Formations, &RandEncFormation::weight);
                if (formation == lane->m_Formations.end())
                    continue;
                for (std::list<RandEncShipChoice>::iterator choice =
                         formation->shipChoices.begin();
                     choice != formation->shipChoices.end(); ++choice)
                {
                    std::vector<unsigned int> factions;
                    GetNpcClassFactions(&choice->shipClasses, &factions);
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
                         populationCopy.m_Items.begin();
                     it != populationCopy.m_Items.end(); ++it)
                {
                    if (std::find(classFactions.begin(), classFactions.end(), it->first) !=
                        classFactions.end())
                        populated.push_back(*it);
                }
            }

            // Those hostile to the player (FUN_06f33f80).
            int const vibe = lane->m_Player->GetReputation();
            CollectHostilePairs(&populated, vibe, &allowed);

            // None -> the ring is dropped (+0xb4 = 0) and nothing is
            // armed; else a random attacker and the ship choices it cannot fly erased.
            if (allowed.size() == 0)
            {
                lane->m_TargetTradelane = 0;
                return false;
            }
            int const count = (int)allowed.size();
            int pick = 0;
            if (count - 1 != 0)
                pick = RandomIndex(count);
            std::list<std::pair<unsigned int, float>>::iterator picked = allowed.begin();
            for (unsigned int step = (unsigned int)pick; step != 0; --step)
                ++picked;
            lane->m_AttackerRep = (int)picked->first;

            for (std::list<RandEncFormation>::iterator formation = lane->m_Formations.begin();
                 formation != lane->m_Formations.end(); ++formation)
            {
                std::list<RandEncShipChoice>::iterator choice = formation->shipChoices.begin();
                while (choice != formation->shipChoices.end())
                {
                    if (FactionHasNpcClass((unsigned int)lane->m_AttackerRep,
                                           &choice->shipClasses))
                        ++choice;
                    else
                        choice = formation->shipChoices.erase(choice);  // FUN_06f81940
                }
            }
        }

        m_AttackArmed = true;
        return false;
    }

    if (messageID == pub::Controller::Message::HEARTBEAT)
    {
        // Armed -> fire once the player's ship is within 10000 of the ring: the squared
        // distance (FUN_06f242e0, -1.0 when a location fails) through ftol (the low dword of
        // the truncated 64-bit value) against 100000000, signed.
        if (m_AttackArmed)
        {
            unsigned int shipID = lane->m_Player->GetShipObject()->GetSpaceObjID();
            double const distanceSq = GetObjectDistanceSq(&lane->m_TargetTradelane, &shipID);
            int const truncated = (int)(
                (unsigned int)(long long)distanceSq);
            if (truncated <= 100000000)
                trigger = true;
        }
        // Without a target (+0x84 masked with 0x3fffffff) the named ship (FindObjectIDByName
        // on +8 with the controller id) or else the player's ship.
        if ((lane->m_GotoTargetID & ID_VALUE_MASK) != 0)
            return trigger;

        if (lane->m_TargetShipName.length == 0)
        {
            lane->m_GotoTargetID = lane->m_Player->GetShipObject()->GetSpaceObjID();
        }
        else
        {
            unsigned int const targetID =
                lane->m_System->FindObjectIDByName(&lane->m_TargetShipName, lane->m_ControllerID);
            if (targetID != 0)
                lane->m_GotoTargetID = targetID;
            else
                lane->m_GotoTargetID = lane->m_Player->GetShipObject()->GetSpaceObjID();
        }
        return trigger;
    }

    if (messageID == pub::Controller::Message::SYSTEM_ENTER)
    {
        if (lane->m_TlAttackChance <= 0x32)
            lane->m_TlAttackChance = lane->m_TlAttackChanceReadIn;
    }
    return trigger;
}

// FUN_06f82b90. Same frame as the SP parse (state saved and
// restored, [RandomEncounter] / [MsnRandEnc] with a value), with the lane keys.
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
                lane->m_TargetTradelane = pub::GetNicknameID(reader->GetValueString(0));
            }
            else if (reader->IsValue("target_tradelane"))
            {
                lane->m_TargetTradelane = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("target_ship_name"))
            {
                lane->m_TargetShipName = reader->GetValueString(0);         // FUN_06ea9f40 0x30
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)lane->m_AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                lane->m_AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                lane->m_AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                lane->m_PilotID.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                lane->m_PilotID.m_ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance"))
            {
                lane->m_TlAttackChanceReadIn = reader->GetValueInt(0);
                lane->m_TlAttackChance = reader->GetValueInt(0);
            }
            else if (reader->IsValue("tl_attack_chance_read_in"))
            {
                lane->m_TlAttackChanceReadIn = reader->GetValueInt(0);
            }
            else if (reader->IsValue("formation") || reader->IsValue("saved_formation"))
            {
                // "formation" names both by value 0; "saved_formation" gives the ids as
                // numbers (value 0 for both).
                RandEncFormation formation;
                formation.nickname.Clear();
                if (reader->IsValue("formation"))
                {
                    formation.nickname.m_ID = CreateID(reader->GetValueString(0));
                    unsigned int const formationID = CreateID(reader->GetValueString(0));
                    formation.formation = FindFormation(&formationID);
                }
                else
                {
                    formation.nickname.m_ID = (unsigned int)reader->GetValueInt(0);
                    unsigned int const formationID =
                        (unsigned int)reader->GetValueInt(0);
                    formation.formation = FindFormation(&formationID);
                }
                ParseRandEncFormationValues(reader, lane, &formation, true);
            }
            else if (reader->IsValue("orientation"))
            {
                lane->m_SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * RAND_ENC_DEG_TO_RAD);
                if (!reader->IsValueEmpty(1))
                    lane->m_SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                lane->m_EmptyPosRadius = (int)reader->GetValueFloat(0);    // ftol
            }
            else if (reader->IsValue("label"))
            {
                lane->m_Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("num_forms"))
            {
                lane->m_NumFormsMin = reader->GetValueInt(0);
                lane->m_NumFormsMax = reader->GetValueInt(1);
                lane->m_FormationsToSpawn =
                    RandomIndex(lane->m_NumFormsMax - lane->m_NumFormsMin + 1) +
                    lane->m_NumFormsMin;
            }
        } while (reader->ReadValue());
    }
    reader->SetState(saved);
}

// LAB_06f83280 (RET 4): +8 = 0; Params +0x84 = 0, +0xa0 = +0xa4, +0xb4 = 0.
void CRandEncTLPopulator::Reset(CRandEncParams* params)
{
    CRandEncTLParams* const lane = static_cast<CRandEncTLParams*>(params);
    m_AttackArmed = false;
    lane->m_GotoTargetID = 0;
    lane->m_TlAttackChance = lane->m_TlAttackChanceReadIn;
    lane->m_TargetTradelane = 0;
}

// FUN_06f80680.
bool CRandEncSPPopulator::Accept(CRandEncParams* params, pub::Controller::Message messageID,
                                 void const* messageParms)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    bool trigger = false;

    if (messageID != pub::Controller::Message::HEARTBEAT)
    {
        if (messageID == pub::Controller::Message::SPACE_EXIT)
            Reset(params);                                  // virtual, slot 5
        return trigger;
    }

    // A player with a ship object and a system; a ship in a trade lane (FUN_06f57710) stops
    // the encounter.
    CContentPlayerState* const player = space->m_Player;
    if (player == nullptr)
        return trigger;
    CContentPlayerShip* const ship = player->GetShipObject();
    CSystemInfo* const playerSystem = player->GetSystemRecord();
    if (player->GetShipObject() == nullptr || playerSystem == nullptr || ship == nullptr)
        return trigger;
    if (ship->IsInTradeLane())
        return trigger;

    // +8 = the player's system; without a target (+0x84, masked with
    // 0x3fffffff) the named ship (FindObjectIDByName with the controller id) or else the
    // player's ship becomes both +0x84 and +0x88.
    CSystemInfo* const system = player->GetSystemRecord();
    space->m_System = system;
    if ((space->m_GotoTargetID & ID_VALUE_MASK) == 0)
    {
        unsigned int targetID;
        if (space->m_TargetShipName.length == 0)
        {
            targetID = player->GetShipObject()->GetSpaceObjID();
        }
        else
        {
            targetID = system->FindObjectIDByName(&space->m_TargetShipName, space->m_ControllerID);
            if (targetID == 0)
                targetID = player->GetShipObject()->GetSpaceObjID();
        }
        space->m_GotoTargetID = targetID;
        space->m_TargetObjectID = targetID;
    }

    // The activation. An unset type becomes "time".
    if (space->m_ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
        space->m_ActivationType = RAND_ENC_ACTIVATION_TIME;
    if (space->m_ActivationType == RAND_ENC_ACTIVATION_TIME)
    {
        // Only an exact 0 (DAT_06fb444c) picks the threshold between the ftol'd bounds
        // ([0] high, [1] low).
        if (space->m_CumulativeTime == 0.0f)
        {
            int const high = (int)space->m_ActivationTime[0];
            int const low = (int)space->m_ActivationTime[1];
            int const picked = RandomIndex(high - low + 1) + low;
            space->m_CumulativeTime = (float)(
                (long long)(unsigned int)picked);
        }
        // Below the threshold (or unordered) the message's seconds are added; otherwise both
        // are zeroed and the encounter fires.
        if (!(m_ElapsedTime >= space->m_CumulativeTime))
        {
            m_ElapsedTime = m_ElapsedTime + *static_cast<float const*>(messageParms);
        }
        else
        {
            space->m_CumulativeTime = 0.0f;
            m_ElapsedTime = 0.0f;
            trigger = true;
        }
    }
    else if (space->m_ActivationType == RAND_ENC_ACTIVATION_LOCATION)
    {
        // Fires unless the (squared) range is below the squared distance (or unordered).
        double const distanceSq =
            GetObjectDistanceSqTo(&space->m_GotoTargetID, space->m_ActivationLocation);
        if ((double)space->m_ActivationRange >= distanceSq)
            trigger = true;
    }

    // Without an attacker_rep the target's zone must be populated; this runs whether or not
    // the activation fired.
    WeightedVector<unsigned int> const* population = nullptr;
    if (space->m_AttackerRep == -1)
    {
        Vector position;
        Matrix orientation;
        if (pub::SpaceObj::GetLocation(space->m_GotoTargetID, position, orientation) != 0)
            return false;
        space->m_TargetZone = space->m_System->FindSmallestZoneAt(&position);
        if (space->m_TargetZone == nullptr)
            return false;
        population = space->m_TargetZone->GetPopulationFactions();
        if (population == nullptr)
            return false;
    }
    if (!trigger)
        return trigger;

    if (space->m_PilotID.IsEmpty())
        space->m_PilotID.m_ID = CreateID("pilot_0");

    // The formation count, the range defaulting to 1..3.
    if (space->m_FormationsToSpawn == 0)
    {
        if (space->m_NumFormsMin == 0)
            space->m_NumFormsMin = 1;
        if (space->m_NumFormsMax == 0)
            space->m_NumFormsMax = 3;
        int const maximum = space->m_NumFormsMax;
        int const minimum = space->m_NumFormsMin;
        space->m_FormationsToSpawn = RandomIndex(maximum - minimum + 1) + minimum;
    }

    // Three default spawn points behind the target.
    if (space->m_Positions.size() == 0)
    {
        PushDefaultSpawnPoint(space, 0.0f, -3000.0f, 80.0f);
        PushDefaultSpawnPoint(space, 2000.0f, -3500.0f, 2.5f);
        PushDefaultSpawnPoint(space, -2000.0f, -3500.0f, 2.5f);
    }

    if (space->m_AttackerRep != -1)
        return trigger;

    // Every faction that flies one of the ship classes of any formation, each once.
    std::vector<unsigned int> classFactions;
    for (std::list<RandEncFormation>::iterator formation = space->m_Formations.begin();
         formation != space->m_Formations.end(); ++formation)
    {
        for (std::list<RandEncShipChoice>::iterator choice = formation->shipChoices.begin();
             choice != formation->shipChoices.end(); ++choice)
        {
            std::vector<unsigned int> factions;
            GetNpcClassFactions(&choice->shipClasses, &factions);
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
                 populationCopy.m_Items.begin();
             it != populationCopy.m_Items.end(); ++it)
        {
            if (std::find(classFactions.begin(), classFactions.end(), it->first) !=
                classFactions.end())
                populated.push_back(*it);
        }
    }

    // Those hostile to the target -- the player's reputation
    // (FUN_06f33f80) when the target is the player's ship, else pub::SpaceObj::GetRep (its
    // result is not tested; the port's GetRep writes 0 before any failure).
    if (player->GetShipObject()->GetSpaceObjID() == space->m_GotoTargetID)
    {
        int const vibe = player->GetReputation();
        CollectHostilePairs(&populated, vibe, &allowed);
    }
    else
    {
        int vibe = 0;
        pub::SpaceObj::GetRep(space->m_GotoTargetID, vibe);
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
    space->m_AttackerRep = (int)picked->first;

    for (std::list<RandEncFormation>::iterator formation = space->m_Formations.begin();
         formation != space->m_Formations.end(); ++formation)
    {
        std::list<RandEncShipChoice>::iterator choice = formation->shipChoices.begin();
        while (choice != formation->shipChoices.end())
        {
            if (FactionHasNpcClass((unsigned int)space->m_AttackerRep,
                                   &choice->shipClasses))
                ++choice;
            else
                choice = formation->shipChoices.erase(choice);    // FUN_06f81940
        }
    }
    return trigger;
}

// FUN_06f81120. The reader's state is saved first and restored at
// the end (get_state / set_state); only a [RandomEncounter] or [MsnRandEnc] section with a
// value is read.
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
                space->m_Labels.push_back(CreateID(reader->GetValueString(0)));
            }
            else if (reader->IsValue("activation_type"))
            {
                // Only while no activation was read (+0xa0 == 0). The location range is
                // stored squared.
                char const* const type = reader->GetValueString(0);
                if (_stricmp(type, "location") == 0)
                {
                    if (space->m_ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                    {
                        space->m_ActivationLocation.x = reader->GetValueFloat(1);
                        space->m_ActivationLocation.y = reader->GetValueFloat(2);
                        space->m_ActivationLocation.z = reader->GetValueFloat(3);
                        double const range = reader->GetValueFloat(4);
                        space->m_ActivationRange =
                            (int)(reader->GetValueFloat(4) * range);   // ftol
                        space->m_ActivationType = RAND_ENC_ACTIVATION_LOCATION;
                    }
                }
                else if (_stricmp(type, "time") == 0 && space->m_ActivationType == RAND_ENC_ACTIVATION_TIME_CUMULATIVE)
                {
                    // [1] = value 1, [0] = value 2; the start time is a (rand() * range) >> 15
                    // pick between their truncations, converted as an unsigned 64-bit value.
                    space->m_ActivationTime[1] = reader->GetValueFloat(1);
                    space->m_ActivationTime[0] = reader->GetValueFloat(2);
                    int const high = (int)space->m_ActivationTime[0];
                    int const low = (int)space->m_ActivationTime[1];
                    int const picked = RandomIndex(high - low + 1) + low;
                    space->m_ActivationType = RAND_ENC_ACTIVATION_TIME;
                    space->m_CumulativeTime = (float)(
                        (long long)(unsigned int)picked);
                }
            }
            else if (reader->IsValue("target_ship_name"))
            {
                space->m_TargetShipName = reader->GetValueString(0);        // FUN_06ea9f40 0x30
            }
            else if (reader->IsValue("formation"))
            {
                // Value 0 is both the nickname and the formation.
                RandEncFormation formation;
                formation.nickname.Clear();
                formation.nickname.m_ID = CreateID(reader->GetValueString(0));
                unsigned int const formationID = CreateID(reader->GetValueString(0));
                formation.formation = FindFormation(&formationID);
                ParseRandEncFormationValues(reader, space, &formation, false);
            }
            else if (reader->IsValue("formation_position"))
            {
                RandEncPosition position;
                position.position.x = reader->GetValueFloat(0);
                position.position.y = reader->GetValueFloat(1);
                position.position.z = reader->GetValueFloat(2);
                position.weight = 1.0f;
                space->m_Positions.push_back(position);
            }
            else if (reader->IsValue("orientation"))
            {
                // Degrees (DAT_06fb6060) and an optional distance.
                space->m_SpawnAngle = (float)(
                    (double)reader->GetValueFloat(0) * RAND_ENC_DEG_TO_RAD);
                if (!reader->IsValueEmpty(1))
                    space->m_SpawnDistance = reader->GetValueFloat(1);
            }
            else if (reader->IsValue("radius"))
            {
                space->m_EmptyPosRadius = (int)reader->GetValueFloat(0);   // ftol
            }
            else if (reader->IsValue("attacker_rep_name"))
            {
                unsigned int group = (unsigned int)space->m_AttackerRep;
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                space->m_AttackerRep = (int)group;
            }
            else if (reader->IsValue("attacker_rep"))
            {
                space->m_AttackerRep = reader->GetValueInt(0);
            }
            else if (reader->IsValue("pilot"))
            {
                space->m_PilotID.m_ID = CreateID(reader->GetValueString(0));
            }
            else if (reader->IsValue("pilot_id"))
            {
                space->m_PilotID.m_ID = (unsigned int)reader->GetValueInt(0);
            }
            else if (reader->IsValue("num_forms"))
            {
                space->m_NumFormsMin = reader->GetValueInt(0);
                space->m_NumFormsMax = reader->GetValueInt(1);
                space->m_FormationsToSpawn =
                    RandomIndex(space->m_NumFormsMax - space->m_NumFormsMin + 1) +
                    space->m_NumFormsMin;
            }
            else if (reader->IsValue("arrival_obj"))
            {
                // A number as is, else a nickname.
                if (MsvcrtAtoi(reader->GetValueString(0)) != 0)
                    space->m_DockTarget = (unsigned int)reader->GetValueInt(0);
                else
                    space->m_DockTarget = pub::GetNicknameID(reader->GetValueString(0));
            }
        } while (reader->ReadValue());
    }
    reader->SetState(saved);
}

// LAB_06f818d0 (RET 4): Params +0x84 = 0, +0xbc = 0; +8 = 0.
void CRandEncSPPopulator::Reset(CRandEncParams* params)
{
    CRandEncSPParams* const space = static_cast<CRandEncSPParams*>(params);
    space->m_GotoTargetID = 0;
    space->m_CumulativeTime = 0.0f;
    m_ElapsedTime = 0.0f;
}
