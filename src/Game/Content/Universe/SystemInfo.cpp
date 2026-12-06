// Implementation of the per-system information declared in SystemInfo.h: loading a system's
// ini and its zones, and the lookups and updates of the players and space objects in it. The
// trade lanes are in SystemInfoTradeLanes.cpp.
//
// Retail: Content.dll, TU58 (the system table is DAT_06fd3a5c).

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "NPCs/Cargo.h"              // GetHostileFactionShares (TU44 FUN_06f35190)
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "Core/Sort.h"        // ContentSort (VC6 _Sort_0; TU58 instance FUN_06f7f370)
#include "Core/StaticIDs.h"   // TU58 static-init thunks
#include "SpaceSupport/DockQueues.h"         // CollectFormationMembers (TU53 FUN_06f66220)
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"       // GetFactionProps (TU48 FUN_06f50650), GetFormation (FUN_06f4f3d0)
#include "Missions/MissionObject.h"      // IsSpaceObjTypeSet (TU53 FUN_06f683b0), FindObjectIDByName
#include "NPCs/ContentNpcShip.h"            // CContentNpcShip, CContentNpcShipParams (TU43)
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"   // CRandEncTLParams, CreateRandEncParamsByType (TU31 FUN_06efb8e0)
#include "Core/ContentRef.h"          // RefHandle (FUN_06f28e10)
#include "Core/RandomIndex.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::Destroy, DESTROY_VANISH
#include "Port/BitCast.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

// LAB_06f75ee0 constructs the map, FUN_06f75f10 (atexit) destroys it (FUN_06f2be60).
std::map<unsigned int, CSystemInfo> g_SystemInfos;

// FUN_06f721c0; the CommReferrable base ctor is inlined in retail.
CSystemInfo::CSystemInfo(unsigned int const* inSystemID)
    : m_SystemID(*inSystemID)
{
}

// FUN_06f75830.
void CSystemInfo::Load(bool loadEncounters)
{
    LoadFromReader(nullptr, loadEncounters);
}

// FUN_06f74ae0.
void CSystemInfo::LoadFromReader(INIReader* reader, bool loadEncounters)
{
    // Count first, then read only on the 0 -> 1 transition.
    int const previousCount = m_LoadCount;
    m_LoadCount = previousCount + 1;
    if (previousCount != 0)
        return;

    INIReader systemReader;
    if (reader == nullptr)
    {
        pub::BuildSystemReader(systemReader, m_SystemID);
        reader = &systemReader;
    }

    m_LocalFaction = 0;
    // The Trade_Lane_Ring objects of the system, keyed by nickname.
    std::map<unsigned int, TradeLaneRingInfo> rings;

    if (loadEncounters)
    {
        m_EncounterParameters = new std::map<unsigned int, EncounterParameters*>();
    }

    while (reader->ReadHeader())
    {
        if (reader->IsHeader("System") || reader->IsHeader("SystemInfo"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("local_faction"))
                    pub::Reputation::GetReputationGroup(m_LocalFaction, reader->GetValueString());
            }
        }
        else if (loadEncounters && reader->IsHeader("EncounterParameters"))
        {
            // "nickname = ...", "filename = ...", by position.
            reader->ReadValue();
            unsigned int encounterID = CreateID(reader->GetValueString());
            reader->ReadValue();
            char fileName[0x104];
            char const* fileNameValue = reader->GetValueString();
            if (fileNameValue == nullptr)
            {
                fileName[0] = '\0';
            }
            else
            {
                // FUN_06ea9f40: bounded copy into the 0x104 buffer.
                strncpy_s(fileName, sizeof(fileName), fileNameValue, _TRUNCATE);
            }

            INIReader encounterReader;
            if (OpenContentDataINI(fileName, &encounterReader))
            {
                // operator new(0x4c) + FUN_06ef3830. A repeated id keeps its node; the old
                // object leaks, as retail.
                EncounterParameters* parameters =
                    new EncounterParameters(&encounterReader, &encounterID, &m_SystemID);
                std::pair<std::map<unsigned int, EncounterParameters*>::iterator, bool> const
                    inserted = m_EncounterParameters->insert(
                        std::pair<unsigned int const, EncounterParameters*>(encounterID, nullptr));
                inserted.first->second = parameters;
            }
        }
        else if (reader->IsHeader("Object"))
        {
            unsigned int objectID = 0;
            Vector position;
            position = {0.0f, 0.0f, 0.0f};
            // The 0x30 block is copied whole below.
            Transform placement;
            SetMatrixIdentity(&placement.rotation);
            placement.translation = {0.0f, 0.0f, 0.0f};
            unsigned int prevRing = 0;
            unsigned int nextRing = 0;
            unsigned int reputation = 0;   // retail leaves it uninitialised
            bool ringFlag = false;
            bool jumpGate = false;
            bool jumpHole = false;
            unsigned int gotoSystem = 0;
            unsigned int gotoObject = 0;

            if (!reader->ReadValue())
                continue;

            do
            {
                if (reader->IsValue("nickname"))
                {
                    // Retail also copies value 0 into a 0x40-byte local string that nothing
                    // reads afterwards.
                    objectID = pub::GetNicknameID(reader->GetValueString(0));
                }
                else if (reader->IsValue("pos"))
                {
                    // Read z, y, x.
                    float z = reader->GetValueFloat(2);
                    float y = reader->GetValueFloat(1);
                    float x = reader->GetValueFloat(0);
                    position = {x, y, z};
                }
                else if (reader->IsValue("rotate"))
                {
                    // Degrees -> radians (DAT_06fb6060), then the rotation matrix on the x87
                    // stack; the float casts are retail's stores.
                    float rotZ = reader->GetValueFloat(2);
                    float rotY = reader->GetValueFloat(1);
                    float rotX = reader->GetValueFloat(0);
                    float const degToRad = 0.0174532924f;
                    float angleX = static_cast<float>(static_cast<double>(rotX) * degToRad);
                    float angleY = static_cast<float>(static_cast<double>(rotY) * degToRad);
                    float angleZ = static_cast<float>(static_cast<double>(rotZ) * degToRad);

                    double sinX = std::sin(static_cast<double>(angleX));
                    double cosX = std::cos(static_cast<double>(angleX));
                    double sinY = std::sin(static_cast<double>(angleY));
                    double cosY = std::cos(static_cast<double>(angleY));  // stored as double
                    double sinZ = std::sin(static_cast<double>(angleZ));
                    double cosZ = std::cos(static_cast<double>(angleZ));

                    double sinYSinX = sinY * sinX;                        // kept on the stack
                    float sinZCosX = static_cast<float>(sinZ * cosX);
                    float cosZCosX = static_cast<float>(cosZ * cosX);

                    Matrix rotated;
                    rotated.e[0][0] = static_cast<float>(cosZ * cosY);
                    rotated.e[0][1] = static_cast<float>(sinYSinX * cosZ - sinZCosX);
                    rotated.e[0][2] = static_cast<float>(cosZCosX * sinY + sinZ * sinX);
                    rotated.e[1][0] = static_cast<float>(sinZ * cosY);
                    rotated.e[1][1] = static_cast<float>(sinYSinX * sinZ + cosZCosX);
                    rotated.e[1][2] = static_cast<float>(sinZCosX * sinY - cosZ * sinX);
                    rotated.e[2][0] = static_cast<float>(-sinY);
                    rotated.e[2][1] = static_cast<float>(cosY * sinX);
                    rotated.e[2][2] = static_cast<float>(cosY * cosX);
                    placement.rotation = rotated;
                }
                else if (reader->IsValue("archetype"))
                {
                    // Any other archetype ends the section's value loop.
                    if (_stricmp("Trade_Lane_Ring", reader->GetValueString(0)) == 0)
                        ringFlag = true;
                    else if (_stricmp("jumpgate", reader->GetValueString(0)) == 0)
                        jumpGate = true;
                    else if (_stricmp("jumphole", reader->GetValueString(0)) == 0)
                        jumpHole = true;
                    else
                        break;
                }
                else if (reader->IsValue("prev_ring"))
                {
                    prevRing = pub::GetNicknameID(reader->GetValueString(0));
                }
                else if (reader->IsValue("next_ring"))
                {
                    nextRing = pub::GetNicknameID(reader->GetValueString(0));
                }
                else if (reader->IsValue("goto"))
                {
                    pub::GetSystemID(gotoSystem, reader->GetValueString(0));
                    gotoObject = pub::GetNicknameID(reader->GetValueString(1));
                }
                else if (reader->IsValue("reputation"))
                {
                    pub::Reputation::GetReputationGroup(reputation, reader->GetValueString(0));
                }
            } while (reader->ReadValue());

            if (ringFlag)
            {
                TradeLaneRingInfo ring;
                ring.objectID = objectID;
                ring.position = position;
                ring.placement = placement;
                ring.prevRing = prevRing;
                ring.nextRing = nextRing;
                ring.reputation = reputation;
                rings.insert(std::pair<unsigned int const, TradeLaneRingInfo>(objectID, ring));
            }

            if (jumpGate || jumpHole)
            {
                SystemJump jump;
                jump.objectID = objectID;
                jump.type = jumpGate ? 1 : (jumpHole ? 2 : -1);
                jump.position = position;
                jump.gotoSystem = gotoSystem;
                jump.gotoObject = gotoObject;
                m_Jumps.insert(m_Jumps.end(), 1, jump);
            }
        }
    }

    // Collect the zones.
    std::vector<ZonePathLabel> pathLabels;
    CSystemZoneEnumerator enumerator;
    enumerator.SetSystem(this);
    enumerator.SetLoadEncounters(loadEncounters);
    enumerator.SetZones(&m_Zones);
    enumerator.SetPathLabels(&pathLabels);
    pub::System::EnumerateZones(m_SystemID, enumerator);

    if (loadEncounters)
    {
        // The m_EncounterParameters objects only live for the enumeration.
        if (m_EncounterParameters != nullptr)
        {
            for (std::map<unsigned int, EncounterParameters*>::iterator it =
                     m_EncounterParameters->begin();
                 it != m_EncounterParameters->end(); ++it)
            {
                if (it->second != nullptr)
                    delete it->second;
            }
            delete m_EncounterParameters;
        }
        m_EncounterParameters = nullptr;
    }

    m_ZoneByID.clear();
    for (std::vector<SystemZone>::iterator it = m_Zones.begin(); it != m_Zones.end(); ++it)
        m_ZoneByID[it->m_ZoneID] = &*it;

    BuildPatrolPaths(&pathLabels);
    BuildTradeLanes(&rings);

    if (loadEncounters)
    {
        for (std::vector<SystemZone>::iterator it = m_Zones.begin(); it != m_Zones.end(); ++it)
        {
            if (it->m_Population.HasPopulationKeys())
                it->m_Population.Validate();
        }
    }
}

// FUN_06f75840.
void CSystemInfo::Unload()
{
    if (--m_LoadCount != 0)
        return;
    m_Jumps.clear();
    m_ZoneByID.clear();
    m_Zones.clear();
}

// FUN_06f748a0.
void CSystemInfo::LoadSolarNpcs(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("Object"))
        {
            // The 0x470 block.
            CSolarNpcDesc desc;
            desc.m_System = this;
            while (reader->ReadValue())
                ParseSolarNpcKey(reader, &desc);                          // FUN_06ed5590

            // Docked = a base was given, or the named object has a docking target.
            bool docked;
            if (desc.m_Nickname.length != 0 && desc.m_Base == nullptr)
            {
                unsigned int const objectID = pub::GetNicknameID(desc.m_Nickname.data);
                unsigned int dockTarget;
                pub::SpaceObj::GetDockingTarget(objectID, dockTarget);
                docked = dockTarget != 0;
            }
            else
            {
                docked = desc.m_Base != nullptr;
            }

            // A named object with a behavior, a base, a docking target, a reputation or a
            // msg_id_prefix becomes a solar NPC.
            if (desc.m_Nickname.length != 0 &&
                (desc.m_StateGraph != -1 || desc.m_Base != nullptr || docked ||
                 desc.m_ReputationGroup != 0xffffffff || desc.GetStoredMsgIDPrefix().length != 0))
            {
                CSolarNpc npc(&desc);                                     // FUN_06ed5720
                m_SolarNpcs.insert(m_SolarNpcs.end(), 1, npc);
            }
        }
        else if (reader->IsHeader("SystemInfo"))
        {
            while (reader->ReadValue())
            {
                if (reader->IsValue("rpop_solar_detection"))
                    m_RpopSolarDetection = reader->GetValueBool(0);
            }
        }
    }
    reader->Reset();
}

// FUN_06f75940.
void CSystemInfo::LoadFull()
{
    INIReader reader;
    pub::BuildSystemReader(reader, m_SystemID);
    LoadSolarNpcs(&reader);
    if (pub::SinglePlayer())
        SpacePopSetSolarDetection(m_RpopSolarDetection);                   // FUN_06f5a7c0
    reader.Reset();
    LoadFromReader(&reader, true);
    RebuildTradeLanes();
    for (std::vector<CSolarNpc>::iterator npc = m_SolarNpcs.begin(); npc != m_SolarNpcs.end(); ++npc)
        npc->SubmitPersonalityState(true);                                // FUN_06ed5960
}

// FUN_06f75bc0.
void CSystemInfo::UnloadFull()
{
    DestroyObjectsIfUnoccupied();
    for (std::vector<CSolarNpc>::iterator npc = m_SolarNpcs.begin(); npc != m_SolarNpcs.end(); ++npc)
    {
        npc->SubmitPersonalityState(false);                               // FUN_06ed5960
        npc->DeleteReputationHandle();                                    // FUN_06ed5940
    }
    m_SolarNpcs.clear();
    m_MissionObjects.clear();
    m_DeferredDestroyObjects.clear();
    if (pub::SinglePlayer())
        SpacePopSetSolarDetection(1);
    // The body of FUN_06f75840, inlined.
    Unload();
}

// FUN_06f72a20: the re-find after the insert is discarded.
void CSystemInfo::AddPlayer(CContentPlayerState* player)
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        if (*it == player)
            return;
    }
    m_Players.insert(m_Players.end(), 1, player);
}

// FUN_06f72c30.
void CSystemInfo::RemovePlayer(CContentPlayerState* player)
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        if (*it == player)
        {
            m_Players.erase(it);
            break;
        }
    }
    if (pub::SinglePlayer())
        DestroyObjectsIfUnoccupied();
}

// FUN_06f72c90: the argument is never read.
void CSystemInfo::OnPlayerChanged(CContentPlayerState* unused)
{
    (void)unused;
    if (pub::SinglePlayer())
        DestroyObjectsIfUnoccupied();
}

// FUN_06f72a80.
void CSystemInfo::DestroyObjectsIfUnoccupied()
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        if ((*it)->GetShipObject() != nullptr)
            return;
    }

    // Over copies of both lists; DestroySpaceObj is FUN_06f34670.
    std::list<CContentSpaceObj*> const spaceObjsCopy(m_SpaceObjs.begin(), m_SpaceObjs.end());
    for (std::list<CContentSpaceObj*>::const_iterator it = spaceObjsCopy.begin();
         it != spaceObjsCopy.end(); ++it)
        (*it)->DestroySpaceObj();

    std::vector<unsigned int> const missionObjectsCopy(m_MissionObjects);
    for (std::vector<unsigned int>::const_iterator it = missionObjectsCopy.begin();
         it != missionObjectsCopy.end(); ++it)
    {
        pub::SpaceObj::Destroy(*it, DESTROY_VANISH);
        RemoveMissionObject(*it);
    }
}

// FUN_06f743e0.
void CSystemInfo::AddMissionObject(unsigned int spaceObjID)
{
    m_MissionObjects.push_back(spaceObjID);
}

// FUN_06f74620.
void CSystemInfo::RemoveMissionObject(unsigned int spaceObjID)
{
    // The reputation out-param reuses the argument's stack slot in retail.
    for (std::vector<unsigned int>::iterator it = m_MissionObjects.begin();
         it != m_MissionObjects.end(); ++it)
    {
        if (*it != spaceObjID)
            continue;
        m_MissionObjects.erase(it);
        int reputation;
        if (pub::SpaceObj::GetRep(spaceObjID, reputation) == 0)
            pub::Reputation::Free(reputation);
        break;
    }
    for (std::vector<unsigned int>::iterator it = m_DeferredDestroyObjects.begin(); it != m_DeferredDestroyObjects.end(); ++it)
    {
        if (*it == spaceObjID)
        {
            m_DeferredDestroyObjects.erase(it);
            break;
        }
    }
}

// FUN_06f745a0.
void CSystemInfo::SetObjectFlag(unsigned int spaceObjID, bool flag)
{
    std::vector<unsigned int>::iterator it = m_DeferredDestroyObjects.begin();
    while (it != m_DeferredDestroyObjects.end() && *it != spaceObjID)
        ++it;
    if (flag)
    {
        if (it == m_DeferredDestroyObjects.end())
            m_DeferredDestroyObjects.insert(m_DeferredDestroyObjects.end(), 1, spaceObjID);
    }
    else if (it != m_DeferredDestroyObjects.end())
    {
        m_DeferredDestroyObjects.erase(it);
    }
}

// FUN_06f746e0.
std::vector<unsigned int>* CSystemInfo::GetMissionObjects()
{
    return &m_MissionObjects;
}

// FUN_06f746f0. The loop body is RemoveMissionObject inlined.
void CSystemInfo::DestroyMissionObjects()
{
    std::vector<unsigned int> const missionObjectsCopy(m_MissionObjects);
    for (std::vector<unsigned int>::const_iterator it = missionObjectsCopy.begin();
         it != missionObjectsCopy.end(); ++it)
    {
        pub::SpaceObj::Destroy(*it, DESTROY_VANISH);
        RemoveMissionObject(*it);
    }
}

// FUN_06f74380.
void CSystemInfo::AddSpaceObj(CContentSpaceObj* object)
{
    m_SpaceObjs.push_back(object);
    object->SetSystem(this);                                              // FUN_06eb7090
}

// FUN_06f74310.
void CSystemInfo::RemoveSpaceObj(unsigned int spaceObjID, bool deleteFlag)
{
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if ((*it)->GetSpaceObjID() != spaceObjID)
            continue;
        if (deleteFlag)
            delete *it;
        m_SpaceObjs.erase(it);
        return;
    }
}

// FUN_06f73930.
CContentSpaceObj* CSystemInfo::FindShip(unsigned int spaceObjID)
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship != nullptr && ship->GetSpaceObjID() == spaceObjID)
            return ship;
    }
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if ((*it)->GetSpaceObjID() == spaceObjID)
            return *it;
    }
    return nullptr;
}

// FUN_06f73a40.
CContentSpaceObj* CSystemInfo::FindShipOrSolar(unsigned int spaceObjID)
{
    CContentSpaceObj* found = FindShip(spaceObjID);                        // inlined
    if (found != nullptr)
        return found;
    // No break: the last match wins.
    for (std::vector<CSolarNpc>::iterator npc = m_SolarNpcs.begin(); npc != m_SolarNpcs.end(); ++npc)
    {
        if (npc->GetSpaceObjID() == spaceObjID)
            found = &*npc;
    }
    return found;
}

// FUN_06f73990.
CContentSpaceObj* CSystemInfo::FindSpaceObj(unsigned int spaceObjID)
{
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if ((*it)->GetSpaceObjID() == spaceObjID)
            return *it;
    }
    return nullptr;
}

// FUN_06f739c0 (strcmp inlined).
CContentSpaceObj* CSystemInfo::FindSpaceObjByNickname(char const* nickname)
{
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if (strcmp(nickname, (*it)->GetNickname().data) == 0)
            return *it;
    }
    return nullptr;
}

// FUN_06f72980.
void CSystemInfo::SendPendingComms(unsigned int arg1, unsigned int unused2, unsigned int key)
{
    (void)unused2;
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
        (*it)->SendPendingComm(arg1, key, 1);                              // FUN_06eb6e00
    for (std::vector<CSolarNpc>::iterator npc = m_SolarNpcs.begin(); npc != m_SolarNpcs.end(); ++npc)
        npc->SendPendingComm(arg1, key, 1);
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship != nullptr)
            ship->SendPendingComm(arg1, key, 1);
    }
}

// Helpers local to this file.
namespace
{
    // Squared distance from Point to Position as TU58's proximity loops compute it: the three
    // differences stay on the x87 stack, summed as (z*z + x*x) + y*y (FUN_06f72dd0's
    // (x*x + z*z) + y*y is the same sum).
    double DistanceSquaredBetween(Vector const* point, Vector const* position)
    {
        double const deltaX = (double)point->x - position->x;
        double const deltaY = (double)point->y - position->y;
        double const deltaZ = (double)point->z - position->z;
        return deltaZ * deltaZ + deltaX * deltaX + deltaY * deltaY;
    }
} // namespace

// FUN_06f72dd0.
bool CSystemInfo::IsPlayerShipNear(Vector const* point, float const* radius, float* outDistanceSq)
{
    // The square is stored as a float.
    float const radiusSq = (float)((double)(*radius) * *radius);
    *outDistanceSq = -1.0f;
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship == nullptr)
            continue;
        Vector position;
        ship->GetPosition(&position);                                     // FUN_06eb70f0
        double const distanceSq = DistanceSquaredBetween(point, &position);
        if (distanceSq <= radiusSq)
        {
            *outDistanceSq = -1.0f;
            return true;
        }
        // The first distance (-1.0f still stored) or a smaller one is kept; unordered is not.
        if (*outDistanceSq == -1.0f || distanceSq < *outDistanceSq)
            *outDistanceSq = (float)distanceSq;
    }
    return false;
}

// FUN_06f72ea0.
void CSystemInfo::FindPlayersNear(Vector const* point, float const* radius,
                                  std::vector<CContentPlayerState*>* out)
{
    out->clear();
    float const radiusSq = static_cast<float>(static_cast<double>(*radius) * *radius);
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship == nullptr)
            continue;
        Vector position;
        ship->GetPosition(&position);                                     // FUN_06eb70f0
        if (DistanceSquaredBetween(point, &position) <= radiusSq)
            out->push_back(*it);
    }
}

// FUN_06f730c0.
bool CSystemInfo::IsSeenByPlayerShip(Vector const* point, float const* maxDistance,
                                     float const* coneAngle)
{
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship == nullptr)
            continue;
        SpaceObjPlacement placement;
        ship->GetPlacement(&placement);                                   // FUN_06eb70a0
        if (IsPointInViewCone(point, &placement, maxDistance, coneAngle))  // FUN_06f672d0
            return true;
    }
    return false;
}

// FUN_06f73130. Both ring outputs reuse the argument slots in retail; only the end ring is
// read.
bool CSystemInfo::IsNearPlayerTradeLaneEndRing(Vector const* point, float const* radius)
{
    float const radiusSq = (float)((double)(*radius) * *radius);
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship == nullptr || !ship->IsInTradeLane())                      // FUN_06f57710
            continue;
        unsigned int entryRing;
        unsigned int endRing;
        ship->GetTradeLaneRings(&entryRing, &endRing);                                // FUN_06f57720
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(endRing, position, orientation);         // result ignored
        if (DistanceSquaredBetween(point, &position) <= radiusSq)
            return true;
    }
    return false;
}

// FUN_06f73210.
bool CSystemInfo::IsNearPlayerTradeLaneSegment(Vector const* point, float const* radius)
{
    float const radiusSq = static_cast<float>(static_cast<double>(*radius) * *radius);
    for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
    {
        CContentPlayerShip* ship = (*it)->GetShipObject();
        if (ship == nullptr || !ship->IsInTradeLane())                      // FUN_06f57710
            continue;
        unsigned int entryRing;
        unsigned int endRing;
        ship->GetTradeLaneRings(&entryRing, &endRing);                                // FUN_06f57720
        Vector start;
        Vector end;
        Matrix orientation;
        pub::SpaceObj::GetLocation(entryRing, start, orientation);
        pub::SpaceObj::GetLocation(endRing, end, orientation);
        Vector closest;
        if (DistanceSquaredToSegment(point, &start, &end, &closest) <= radiusSq)
            return true;
    }
    return false;
}

// FUN_06f732e0.
int CSystemInfo::CreateNpcShip(CContentNpcShipParams const* params, unsigned int dockTarget,
                               CContentNpcShip** outShip)
{
    CContentNpcShipParams copy(*params);
    copy.m_System = this;

    if ((dockTarget & ID_VALUE_MASK) != 0)
    {
        // TU53 FUN_06f60340: its bool is returned as the result.
        return QueueDockLaunch(&copy, dockTarget, outShip) ? 1 : 0;
    }

    // operator new(0x5b0); the ship takes System from the block.
    CContentNpcShip* ship = new CContentNpcShip(&copy);
    if (outShip != nullptr)
        *outShip = ship;
    m_SpaceObjs.push_back(ship);
    unsigned int const controller = 0;
    CContentNpcShip* msgShip = ship;
    pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SHIP_CREATED, &msgShip);
    return 0;
}

// FUN_06f73810. Retail writes the created ship into the OutShips argument slot;
// CreateNpcShip writes it on every path, so a local suffices.
int CSystemInfo::CreateNpcShips(std::list<CContentNpcShipParams> const* paramsList,
                                unsigned int dockTarget, std::list<CContentNpcShip*>* outShips)
{
    CContentNpcShip* ship = nullptr;
    for (std::list<CContentNpcShipParams>::const_iterator it = paramsList->begin();
         it != paramsList->end(); ++it)
    {
        int const result = CreateNpcShip(&*it, dockTarget, &ship);
        // A failed SpacePop ship stops the loop.
        if (result != 0 && it->m_ControllerID == g_SpacePopControllerID)
            return result;
        if (outShips != nullptr && ship != nullptr)
            outShips->push_back(ship);
    }
    return 0;
}

// FUN_06f738c0.
void CSystemInfo::AddJumpingInSpaceObj(CContentSpaceObj* object, unsigned int gateID)
{
    // The AddSpaceObj body (FUN_06f74380) inlined.
    m_SpaceObjs.push_back(object);
    object->SetSystem(this);                                              // FUN_06eb7090
    unsigned int const shipID = object->GetSpaceObjID();
    pub::SpaceObj::JumpIn(shipID, gateID);
}

// FUN_06f73bb0: every object of m_SpaceObjs is taken as an NPC ship (no type check).
void CSystemInfo::SetNpcShipsCommEnabled(bool enabled)
{
    bool const value = !enabled;
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
        static_cast<CContentNpcShip*>(*it)->SetCommMuted(value);
}

// FUN_06f73bf0. The radii are one stack float rewritten before each call.
double CSystemInfo::GetNpcShipLifeRate(CContentNpcShip* ship)
{
    float const playerNear = -1.0f;
    if (ship->IsInTradeLane())                                              // FUN_06f57710
        return playerNear;

    float distanceSq;
    float radius;
    Vector position;
    if (pub::SinglePlayer())
    {
        radius = 2500.0f;
        ship->GetPosition(&position);
        if (IsPlayerShipNear(&position, &radius, &distanceSq))
            return playerNear;

        // IsSeenByPlayerShip inlined.
        float const coneAngle = 70.0f;
        float const maxDistance = 4000.0f;
        ship->GetPosition(&position);
        for (std::vector<CContentPlayerState*>::iterator it = m_Players.begin(); it != m_Players.end(); ++it)
        {
            CContentPlayerShip* playerShip = (*it)->GetShipObject();
            if (playerShip == nullptr)
                continue;
            SpaceObjPlacement placement;
            playerShip->GetPlacement(&placement);                         // FUN_06eb70a0
            if (IsPointInViewCone(&position, &placement, &maxDistance, &coneAngle))
                return playerNear;
        }

        radius = 4000.0f;
        ship->GetPosition(&position);
        if (IsNearPlayerTradeLaneEndRing(&position, &radius))
            return playerNear;
    }
    else
    {
        radius = 2500.0f;
        ship->GetPosition(&position);
        if (IsPlayerShipNear(&position, &radius, &distanceSq))
            return playerNear;
        radius = 4000.0f;
        ship->GetPosition(&position);
        if (IsNearPlayerTradeLaneEndRing(&position, &radius))
            return playerNear;
    }

    radius = 2500.0f;
    ship->GetPosition(&position);
    if (IsNearPlayerTradeLaneSegment(&position, &radius))
        return playerNear;

    // 6250000.0f is DAT_06fb6054, 15.0f DAT_06fbbf08; unordered gives 15.
    if (!(distanceSq > 6250000.0f))
        return 15.0f;
    // Doubles DAT_06fbbc68 / DAT_06fb7a88 / DAT_06fb70c0.
    double const rate = (std::sqrt(static_cast<double>(distanceSq)) - 2500.0) * 0.01 + 1.0;
    if (!(rate > 15.0f))
        return rate;
    return 15.0f;
}

// FUN_06f73dd0.
void CSystemInfo::DestroyFlaggedObjectsAwayFromPlayers(float unused)
{
    (void)unused;
    if (m_DeferredDestroyObjects.empty())
        return;

    // The ids whose object has no player ship within 10000 (DAT_06fbbee4).
    std::vector<unsigned int> awayIDs;
    float const radius = 10000.0f;
    for (std::vector<unsigned int>::iterator it = m_DeferredDestroyObjects.begin(); it != m_DeferredDestroyObjects.end(); ++it)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(*it, position, orientation);          // result ignored
        float distanceSq;
        if (!IsPlayerShipNear(&position, &radius, &distanceSq))
            awayIDs.insert(awayIDs.end(), 1, *it);
    }

    // The RemoveMissionObject body is inlined in retail.
    for (std::vector<unsigned int>::const_iterator it = awayIDs.begin(); it != awayIDs.end(); ++it)
    {
        pub::SpaceObj::Destroy(*it, DESTROY_VANISH);
        RemoveMissionObject(*it);
    }
}

// Helpers local to this file.
namespace
{
    // The player-target test FUN_06f73fa0 inlines twice:
    // true when the ship of some player of Players targets ShipId (pub::SpaceObj::GetTarget).
    // Retail compares the out value whatever GetTarget returned; GetTarget writes 0 to it first
    // (06cf912a).
    bool IsTargetedByPlayerShip(std::vector<CContentPlayerState*> const& players,
                                unsigned int shipID)
    {
        for (std::vector<CContentPlayerState*>::const_iterator it = players.begin(); it != players.end(); ++it)
        {
            CContentPlayerShip* playerShip = (*it)->GetShipObject();
            if (playerShip == nullptr)
                continue;
            unsigned int const playerShipID = playerShip->GetSpaceObjID();
            unsigned int targetID = 0;
            pub::SpaceObj::GetTarget(playerShipID, targetID);
            if (targetID == shipID)
                return true;
        }
        return false;
    }
} // namespace

// FUN_06f73fa0.
void CSystemInfo::UpdateNpcShipLives(float deltaTime)
{
    if (m_SpaceObjs.empty())
        return;

    std::list<CContentSpaceObj*> expired;
    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        CContentNpcShip* ship = static_cast<CContentNpcShip*>(*it);

        // A formation member only has its life refilled.
        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
        {
            if (ship->GetLifeTime() < ship->GetLongevity())
                ship->SetLifeTime(ship->GetLongevity());
            continue;
        }
        // -1.0f (DAT_06fbbee0) is immortal.
        if (ship->GetLongevity() == -1.0f)
            continue;

        // The product stays on the x87 stack for the compare and is stored as a float for the
        // subtraction.
        double const product = GetNpcShipLifeRate(ship) * deltaTime;
        float const step = (float)product;
        if (product < 0.0)
        {
            // A player is near: refill as above.
            if (ship->GetLifeTime() < ship->GetLongevity())
                ship->SetLifeTime(ship->GetLongevity());
            continue;
        }
        // Less or unordered: skip.
        if (!(ship->GetLifeTime() >= 0.0f))
            continue;
        ship->SetLifeTime((float)((double)ship->GetLifeTime() - step));
        // Only a negative life expires.
        if (!(ship->GetLifeTime() < 0.0f))
            continue;
        ship->SetLifeTime(0.0f);

        if (pub::SinglePlayer() && IsTargetedByPlayerShip(m_Players, ship->GetSpaceObjID()))
            continue;

        if (ship->GetFormationID() == NO_FORMATION_ID)
        {
            expired.push_back(ship);
            continue;
        }

        // The whole formation expires together unless one of its ships is a player's
        // (FUN_06f49bc0) or, in single player, targeted by a player.
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, ship->GetFormationID());             // FUN_06f66220
        bool keep = false;
        for (std::vector<CContentShipBase*>::iterator member = members.begin();
             member != members.end(); ++member)
        {
            unsigned int const memberID = (*member)->GetSpaceObjID();
            if (FindContentPlayerStateByShip(&memberID) != nullptr)
            {
                keep = true;
                break;
            }
            if (pub::SinglePlayer() && IsTargetedByPlayerShip(m_Players, memberID))
            {
                keep = true;
                break;
            }
        }
        if (!keep)
        {
            for (std::vector<CContentShipBase*>::iterator member = members.begin();
                 member != members.end(); ++member)
                expired.push_back(*member);
        }
    }

    for (std::list<CContentSpaceObj*>::iterator it = expired.begin(); it != expired.end(); ++it)
        (*it)->DestroySpaceObj();                                         // FUN_06f34670
}

// FUN_06f72cb0.
SystemZone* CSystemInfo::FindZone(unsigned int zoneID)
{
    std::map<unsigned int, SystemZone*>::iterator it = m_ZoneByID.find(zoneID);
    if (it == m_ZoneByID.end())
        return nullptr;
    return it->second;
}

// FUN_06f72d10.
SystemZone* CSystemInfo::FindSmallestZoneAt(Vector const* position)
{
    unsigned int zoneIDs[8];
    unsigned int count;
    SystemZone* best = nullptr;
    float bestRadius = 3.40282347e+38f;                  // 0x7f7fffff
    pub::System::InZones(m_SystemID, *position, 0.0f, zoneIDs, 8, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        // FUN_06f7b0f0 is map::find.
        std::map<unsigned int, SystemZone*>::iterator it = m_ZoneByID.find(zoneIDs[index]);
        if (it == m_ZoneByID.end())
            continue;
        SystemZone* zone = it->second;
        if (zone == nullptr)
            continue;
        float radius = pub::Zone::GetRadius(zone->m_ZoneID);
        if (radius < bestRadius)
        {
            bestRadius = radius;
            best = zone;
        }
    }
    return best;
}

// FUN_06f78ef0. For an unknown id FUN_06f79100 copies the head node's value (retail reads
// whatever the head holds; the port's find() == end() dereference faults instead). The copy
// is then assigned field by field.
void CSystemInfo::GetEncounterParameters(unsigned int id, EncounterParameters* out)
{
    EncounterParameters const found = *m_EncounterParameters->find(id)->second;
    out->m_Nickname = found.m_Nickname;
    out->m_SystemID = found.m_SystemID;
    out->m_ZoneID = found.m_ZoneID;
    out->m_RerollInterval = found.m_RerollInterval;
    out->m_LastRerollTime = found.m_LastRerollTime;
    out->m_Difficulty = found.m_Difficulty;
    out->m_Permutations.clear();
    out->m_Permutations.reserve(found.m_Permutations.size());
    for (std::vector<EncounterPermutation>::const_iterator it = found.m_Permutations.begin();
         it != found.m_Permutations.end(); ++it)
    {
        // Each permutation goes through a stack copy (FUN_06efa740).
        EncounterPermutation const copy(*it);
        out->m_Permutations.insert(out->m_Permutations.end(), copy);
    }
    out->m_CurrentPermutation = found.m_CurrentPermutation;
    out->m_Formations = found.m_Formations;                                     // FUN_06f79980
    out->m_Factions.m_Items.clear();
    out->m_Factions.m_Items.reserve(found.m_Factions.m_Items.size());
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
             found.m_Factions.m_Items.begin();
         it != found.m_Factions.m_Items.end(); ++it)
        out->m_Factions.m_Items.insert(out->m_Factions.m_Items.end(), *it);
}

// Helpers local to this file.
namespace
{
    // The comparator of the sort FUN_06f7f370: path labels by id, unsigned.
    bool PathLabelLess(ZonePathLabel const& a, ZonePathLabel const& b)
    {
        return a.label.m_ID < b.label.m_ID;
    }
} // namespace

// FUN_06f76380.
int CSystemInfo::BuildPatrolPaths(std::vector<ZonePathLabel>* labels)
{
    // FUN_06f7f370, retail's std::sort instance (_Sort FUN_06f7f990, _Median FUN_06f7fea0,
    // _Unguarded_insert FUN_06f7fba0, _Insertion_sort FUN_06f7fc80). ContentSort keeps its
    // order of labels with equal ids -- the zones of one path_label reach the PatrolPath ctor
    // in it.
    ContentSort(labels->data(), labels->data() + labels->size(), PathLabelLess);

    m_Paths.clear();

    // One path per run of equal labels; the run is then erased.
    while (!labels->empty())
    {
        ZonePathLabel* const begin = labels->data();
        ZonePathLabel* const end = begin + labels->size();
        ZonePathLabel* first = begin;
        ZonePathLabel* last = begin;
        while (last != end && last->label.m_ID == first->label.m_ID)
            ++last;

        {
            // The local path is inserted and destroyed before the run is erased.
            PatrolPath path(&first, &last, this);                        // FUN_06f37110
            m_Paths.insert(m_Paths.end(), path);
        }
        labels->erase(labels->begin() + (first - begin), labels->begin() + (last - begin));
    }

    // Every zone of a path points at it. Retail dereferences the zone without a test (the
    // path's zones all came from this system's zone list).
    for (std::vector<PatrolPath>::iterator path = m_Paths.begin(); path != m_Paths.end(); ++path)
    {
        std::vector<unsigned int> pathZoneIDs;
        path->GetZoneIDs(&pathZoneIDs);                                   // FUN_06f37ff0
        for (std::vector<unsigned int>::iterator zoneID = pathZoneIDs.begin();
             zoneID != pathZoneIDs.end(); ++zoneID)
        {
            std::map<unsigned int, SystemZone*>::iterator found = m_ZoneByID.find(*zoneID);
            SystemZone* zone = (found != m_ZoneByID.end()) ? found->second : nullptr;
            zone->SetPath(&*path);                                        // FUN_06fa8120
        }
    }

    // Up to 32 objects of the system, any distance.
    unsigned int objectIDs[0x20];
    Vector origin;
    origin = {0.0f, 0.0f, 0.0f};
    unsigned int objectCount;
    pub::System::ScanObjects(m_SystemID, objectIDs, 0x20, origin, -1.0f,
                             OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                             OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING, objectCount);   // 0x600d60

    // sqrt of DAT_06fbbee8, stored as float.
    float const radius = (float)std::sqrt((double)25000000.0f);

    for (unsigned int objectIndex = 0; objectIndex < objectCount; ++objectIndex)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objectIDs[objectIndex], position, orientation);
        unsigned int zoneIDs[0x4b];
        unsigned int zoneCount;
        pub::System::InZones(m_SystemID, position, radius, zoneIDs, 0x4b, zoneCount);

        // The paths of those zones, each once.
        std::vector<PatrolPath*> nearPaths;
        for (unsigned int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
        {
            std::map<unsigned int, SystemZone*>::iterator found = m_ZoneByID.find(zoneIDs[zoneIndex]);
            if (found == m_ZoneByID.end())
                continue;
            SystemZone* zone = found->second;
            if (zone == nullptr || zone->m_Path == nullptr)
                continue;
            PatrolPath* path = zone->GetPath();                          // FUN_06fa8130
            bool known = false;
            for (std::vector<PatrolPath*>::iterator it = nearPaths.begin(); it != nearPaths.end(); ++it)
            {
                if (*it == path)
                {
                    known = true;
                    break;
                }
            }
            if (!known)
                nearPaths.insert(nearPaths.end(), path);                  // FUN_06eb5770
        }

        for (std::vector<PatrolPath*>::iterator it = nearPaths.begin(); it != nearPaths.end(); ++it)
            (*it)->RegisterObject(objectIDs[objectIndex], &position);     // FUN_06f378c0
    }

    return (int)m_Paths.size();
}

// TU53 FUN_06f611a0.
double __cdecl DistanceSquaredToSegment(Vector const* point, Vector const* start,
                                        Vector const* end, Vector* outClosest)
{
    // Both differences go through FUN_06eb7810 (float stores).
    float const toPointX = point->x - start->x;
    float const toPointY = point->y - start->y;
    float const toPointZ = point->z - start->z;
    float const alongX = end->x - start->x;
    float const alongY = end->y - start->y;
    float const alongZ = end->z - start->z;

    // z, y, x order; the quotient stays on the x87 stack for the first compare and is stored
    // as a float for the rest.
    double const dot = (double)alongZ * toPointZ
                     + (double)alongY * toPointY
                     + (double)alongX * toPointX;
    double const lengthSquared = (double)alongZ * alongZ
                               + (double)alongY * alongY
                               + (double)alongX * alongX;
    double const fraction = dot / lengthSquared;
    float const storedFraction = (float)fraction;

    // Unordered interpolates.
    bool interpolated = false;
    if (fraction > 1.0)
    {
        *outClosest = *end;
    }
    else if (storedFraction < 0.0f)
    {
        *outClosest = *start;
    }
    else
    {
        // The z product is rounded to a float before the add.
        float const scaledZ = (float)((double)alongZ * storedFraction);
        outClosest->x = (float)((double)alongX * storedFraction + start->x);
        outClosest->y = (float)((double)alongY * storedFraction + start->y);
        outClosest->z = scaledZ + start->z;
        interpolated = true;
    }

    if (!interpolated)
    {
        // The offset goes through FUN_06eb7810 (float stores).
        float const offsetX = point->x - outClosest->x;
        float const offsetY = point->y - outClosest->y;
        float const offsetZ = point->z - outClosest->z;
        return (double)offsetZ * offsetZ + (double)offsetY * offsetY
             + (double)offsetX * offsetX;
    }

    // Here the offset stays on the x87 stack.
    double const offsetX = (double)point->x - outClosest->x;
    double const offsetY = (double)point->y - outClosest->y;
    double const offsetZ = (double)point->z - outClosest->z;
    return offsetZ * offsetZ + offsetY * offsetY + offsetX * offsetX;
}

// Helpers local to this file.
namespace
{
    // The integer guess of the reciprocal square root TU53 FUN_06f672d0 inlines twice:
    // 0x5f3759df - (bits >> 1), an arithmetic shift of the float's bits.
    float ReciprocalSqrtGuess(float value)
    {
        int const guessBits = 0x5f3759df - (BitCast<int>(value) >> 1);
        return BitCast<float>(guessBits);
    }
} // namespace

// TU53 FUN_06f672d0. Constants: DAT_06fb605c = 0.5f, DAT_06fb6058 = 1.5f, DAT_06fb6060 =
// 0.0174532924f (degrees to radians).
bool __cdecl IsPointInViewCone(Vector const* point, SpaceObjPlacement const* viewer,
                               float const* maxDistance, float const* coneAngle)
{
    // dy and dz are stored as floats, dx stays on the x87 stack; the sum is also kept as a
    // float.
    double const deltaX = (double)point->x - viewer->m_Position.x;
    float const deltaY = (float)((double)point->y - viewer->m_Position.y);
    double const deltaZWide = (double)point->z - viewer->m_Position.z;
    float const deltaZ = (float)deltaZWide;
    double const lengthSq = deltaZWide * deltaZ + (double)deltaY * deltaY
                          + deltaX * deltaX;
    float const storedLengthSq = (float)lengthSq;

    // |d| = y * (1.5 - y*y*L*0.5) * L; greater or unordered: false.
    float const lengthGuess = ReciprocalSqrtGuess(storedLengthSq);
    double const length = (1.5 - (double)lengthGuess * lengthGuess * lengthSq * 0.5)
                        * lengthGuess * lengthSq;
    if (!(length <= *maxDistance))
        return false;

    // The third orientation column, negated; its square as (z*z + y*y) + x*x.
    double const forwardX = -viewer->m_Orientation.e[0][2];
    double const forwardY = -viewer->m_Orientation.e[1][2];
    double const forwardZ = -viewer->m_Orientation.e[2][2];
    double const forwardSq = forwardZ * forwardZ + forwardY * forwardY + forwardX * forwardX;
    float const forwardGuess = ReciprocalSqrtGuess((float)forwardSq);
    // From here the length square is the float copy.
    double const lengthSqRounded = storedLengthSq;
    float const lengthGuess2 = ReciprocalSqrtGuess(storedLengthSq);

    double const dot = forwardZ * deltaZ + forwardY * deltaY + forwardX * deltaX;
    // Both Newton steps, then |F| * |d| in retail's multiplication order.
    double const forwardStep = 1.5 - (double)forwardGuess * forwardGuess * forwardSq * 0.5;
    double const lengthStep = 1.5 - (double)lengthGuess2 * lengthGuess2
                                    * lengthSqRounded * 0.5;
    double const norms = forwardStep * lengthStep * lengthGuess2 * lengthSqRounded
                       * forwardGuess * forwardSq;
    double const cosToPoint = dot / norms;

    // The half-angle cosine greater than the point's, or unordered: false.
    double const cosHalfAngle = std::cos((double)(*coneAngle) * 0.5
                                         * (double)0.0174532924f);
    return cosHalfAngle <= cosToPoint;
}

// FUN_06f72930.
int CSystemInfo::SendComm(unsigned int senderID, unsigned int targetID, unsigned int textID,
                          unsigned int voiceID, unsigned int captionIDs,
                          Costume const* commCostume, float duration)
{
    int textCount = 1;
    return SendSpaceComm(this, senderID, targetID, &textID, &textCount, voiceID, captionIDs,
                         commCostume, 0, duration, true);
}

// TU53 FUN_06f60dd0: argument 1 is never read.
int __cdecl SendSpaceComm(void const* unused, unsigned int senderID, unsigned int targetID,
                          unsigned int* textIDs, int const* textCount, unsigned int voiceID,
                          unsigned int captionIDs, Costume const* commCostume, unsigned int permutationIDs,
                          float duration, bool interrupt)
{
    (void)unused;
    return pub::SpaceObj::SendComm(senderID, targetID, voiceID, commCostume, captionIDs,
                                   textIDs, *textCount, permutationIDs, duration, interrupt);
}

// FUN_06f75f20.
std::map<unsigned int, CSystemInfo>* __cdecl GetSystemInfos()
{
    return &g_SystemInfos;
}

// FUN_06f75f30.
CSystemInfo* __cdecl FindSystemInfo(unsigned int const* systemID)
{
    std::map<unsigned int, CSystemInfo>::iterator it = g_SystemInfos.find(*systemID);
    if (it == g_SystemInfos.end())
        return nullptr;
    return &it->second;
}

// FUN_06f75f80: one m_SystemInfo per universe system; an id already in the table keeps its
// entry (unique insert).
void __cdecl BuildSystemInfos()
{
    unsigned int systemID = 0;
    if (!pub::NextSystemID(systemID))
        return;
    do
    {
        CSystemInfo info(&systemID);
        std::pair<unsigned int const, CSystemInfo> entry(systemID, info); // FUN_06f79d30
        g_SystemInfos.insert(entry);
    } while (pub::NextSystemID(systemID));
}

// FUN_06f76140.
void __cdecl ClearSystemInfos()
{
    g_SystemInfos.clear();
}

// FUN_06f76200.
void __cdecl LoadDynSysInfo(INIReader* reader)
{
    g_SystemInfos.clear();
    BuildSystemInfos();
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("DynSysInfo"))
            continue;
        while (reader->ReadValue())
        {
            if (!reader->IsValue("nickname"))
                continue;

            // The find result is discarded, as retail.
            unsigned int systemID;
            pub::GetSystemID(systemID, reader->GetValueString());
            std::map<unsigned int, CSystemInfo>::iterator found =
                g_SystemInfos.find(systemID);
            (void)found;
            break;
        }
    }
}

// FUN_06f76350: walks the table and does nothing with it.
void __cdecl VisitSystemInfos()
{
    for (std::map<unsigned int, CSystemInfo>::iterator it = g_SystemInfos.begin();
         it != g_SystemInfos.end(); ++it)
    {
    }
}

// FUN_06f73ac0. "Player" uses FUN_06f49b50, else in single player the first state of the
// player map (DAT_06fd0bcc). The name compare is FUN_06ed01c0; the object is tested for null
// only after the compare, as retail. The fallback id is kept when FUN_06f683b0 accepts it.
unsigned int CSystemInfo::FindObjectIDByName(FixedString<0x30> const* name, unsigned int controllerID)
{
    if (name->length == 0)
        return 0;

    if (strcmp(name->data, "Player") == 0)
    {
        CContentPlayerState* state = FindContentPlayerStateByLiveMission(&controllerID);
        if (state == nullptr)
        {
            if (!pub::SinglePlayer())
                return 0;
            state = GetFirstContentPlayerState();
            if (state == nullptr)
                return 0;
        }
        CContentPlayerShip* ship = state->GetShipObject();
        if (ship == nullptr)
            return 0;
        return ship->GetSpaceObjID();
    }

    for (std::list<CContentSpaceObj*>::iterator it = m_SpaceObjs.begin(); it != m_SpaceObjs.end(); ++it)
    {
        if (*name == (*it)->GetNickname().data && *it != nullptr)
            return (*it)->GetSpaceObjID();
    }

    unsigned int id = pub::GetNicknameID(name->data);
    if (!IsSpaceObjTypeSet(id, this))
        id = 0;
    return id;
}

// ---------------------------------------------------------------------------------------
// Spawn placement helpers (callers in TU53 SpawnPlacement.cpp)
// ---------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    // .rdata 06fbbedc: the ship id CanUseDockTarget gets for a ship not created yet (0).
    unsigned int const NO_DOCKING_SHIP_ID = 0;
} // namespace

// FUN_06f72380.
int CSystemInfo::CollectDockTargets(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                    unsigned int const* group, unsigned int const* excludeID,
                                    Vector const* position, float range,
                                    unsigned int const* typeMask, std::vector<unsigned int>* out)
{
    unsigned int ids[0x20];
    unsigned int count;
    pub::System::ScanObjects(m_SystemID, ids, 0x20, *position, range, *typeMask, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int const* id = &ids[index];
        if (*id == *excludeID)
            continue;
        if (IsContentNpcGateLocked(id))                                             // FUN_06f6d280
            continue;
        unsigned int type;
        pub::SpaceObj::GetType(*id, type);
        if (!CanUseDockTarget(classIDs, shipRep, group, &NO_DOCKING_SHIP_ID, id))     // FUN_06f6cb90
            continue;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            // The ship's reputation, or the group when it has none.
            unsigned int const ownerGroup = *shipRep != -1 ? (unsigned int)(*shipRep)
                                                           : *group;
            if (!IsGroupAtDockBase(&ownerGroup, id))                                // FUN_06f6cb20
                continue;
            // Retail tests the type again (always clear here).
            if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            {
                unsigned int dockingTarget;
                pub::SpaceObj::GetDockingTarget(*id, dockingTarget);
                if (dockingTarget == 0)
                    continue;
            }
        }
        out->push_back(*id);
    }
    return (int)out->size();
}

// FUN_06f724f0.
unsigned int CSystemInfo::PickDockTarget(std::vector<unsigned int> const* classIDs,
                                         int const* shipRep, unsigned int const* group,
                                         unsigned int const* excludeID, Vector const* position,
                                         float range, unsigned int const* typeMask)
{
    std::vector<unsigned int> targets;
    CollectDockTargets(classIDs, shipRep, group, excludeID, position, range, typeMask, &targets);
    if (targets.empty())
        return 0;
    return targets[RandomIndex((int)targets.size())];
}

// FUN_06f725c0.
unsigned int CSystemInfo::PickPathDockTarget(std::vector<unsigned int> const* classIDs,
                                             int const* shipRep, unsigned int const* group,
                                             unsigned int const* excludeID, PatrolPath* path,
                                             int first, int last, float minDistance,
                                             unsigned int const* typeMask)
{
    std::vector<PatrolPathObject> objects;
    path->FindObjectsInRange(&objects, first, last, *typeMask);                    // FUN_06f37aa0
    std::vector<unsigned int> candidates;
    candidates.reserve(objects.size());
    for (std::vector<PatrolPathObject>::const_iterator object = objects.begin();
         object != objects.end(); ++object)
    {
        unsigned int const id = object->objectID;
        if (id == *excludeID)
            continue;
        // The squared distance from *ExcludeId (0.0 without one); both locations are fetched
        // for every object.
        double distanceSq = 0.0;                                                    // DAT_06fb444c
        if (*excludeID != 0)
        {
            Vector excludePosition;
            Vector objectPosition;
            Matrix orientation;
            pub::SpaceObj::GetLocation(*excludeID, excludePosition, orientation);
            pub::SpaceObj::GetLocation(id, objectPosition, orientation);
            Vector const delta = SubtractVectors(objectPosition, excludePosition);
            distanceSq = ((double)delta.z * delta.z +
                          (double)delta.y * delta.y) +
                         (double)delta.x * delta.x;
        }
        // Less or unordered skips.
        if (!(distanceSq >= (double)minDistance))
            continue;
        if (IsContentNpcGateLocked(&id))                                            // FUN_06f6d280
            continue;
        unsigned int type;
        pub::SpaceObj::GetType(id, type);
        if (!CanUseDockTarget(classIDs, shipRep, group, &NO_DOCKING_SHIP_ID, &id))    // FUN_06f6cb90
            continue;
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            unsigned int const ownerGroup = *shipRep != -1 ? (unsigned int)(*shipRep)
                                                           : *group;
            if (!IsGroupAtDockBase(&ownerGroup, &id))                               // FUN_06f6cb20
                continue;
        }
        candidates.push_back(id);
    }
    if (candidates.empty())
        return 0;
    return candidates[RandomIndex((int)candidates.size())];
}
