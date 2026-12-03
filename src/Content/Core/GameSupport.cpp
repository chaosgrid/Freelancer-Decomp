// The GameSupport controller: the game-wide controller that loads the game tables, keeps the
// game time and the player states, and handles the global game messages (heartbeat, base and
// system enter / exit, tradelane enter / exit, save and load, best-path requests).
//
// CreateInstance("GameSupport") builds an 8-byte object (FUN_06efeb10); vtable 06fb7d74 has
// slot 0 HandleMessage (LAB_06efec50) and slot 1 the deleting dtor (FUN_06efeb90).
//
// Retail: Content.dll, TU33 (06efe8e0-06f00670).

#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/GateLocks.h"
#include "StaticIDs.h"   // TU33 static IDs 06efe8e0..06efeac0
#include "DefaultID.h"   // TU33 06efeae0 (CreateID("default") -> DAT_06fcf3e8)
#include "Bases/BaseDB.h"
#include "SpaceSupport/DockQueues.h"         // AllocateFormationID (FUN_06efeb00)
#include "Core/GameTables.h"
#include "Missions/MissionObject.h"      // NNPathLeg
#include "SpaceSupport/SpacePaths.h"         // BuildNNPath (FUN_06f5ea40)
#include "SpaceSupport/SpaceSupport.h"       // BuildBestPathLegs (FUN_06f5e910)
#include "Universe/SystemInfo.h"
#include "Universe/SystemConnections.h"  // InitSystemPathTables (TU41)
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"

#include "RandomMissions/RandomMissionDB.h"   // GetShipMissionProperties (TU51)

#include <algorithm>
#include <cmath>
#include <list>
#include <new>
#include <vector>

namespace
{
    // Retail DAT_06fcf430: total time accumulated from GameSupport heartbeats.
    double g_GameSupportElapsed = 0.0;

    struct PlayerIDMessage
    {
        unsigned int playerID;
    };

    struct BaseMessage
    {
        unsigned int baseID;
        unsigned int playerID;
    };

    struct PlayerSaveMessage
    {
        unsigned int playerID;
        FILE* file;
    };

    struct PlayerLoadMessage
    {
        unsigned int playerID;
        INIReader* reader;
    };

    struct FLocationMessage
    {
        unsigned int locationID;
        unsigned int playerID;
    };

    struct SystemMessage
    {
        unsigned int systemID;
        // +0x04 the system on the other side of the jump: the destination for SYSTEM_EXIT
        // (Cnd_SystemExit FUN_06ec1f00 matches it against its s1), the system left for
        // SYSTEM_ENTER (Cnd_SystemEnter FUN_06ec1e30). Not read by GameSupport.
        unsigned int otherSystemID;
        unsigned int playerID;
    };

    // {group, feeling} collected by CGroupFeelingEnumerator (8-byte stride).
    struct GroupFeeling
    {
        unsigned int groupID;
        float feeling;
    };

    // Local of GameSupport msg 0x33: vtable 06fb7d7c (slot 0 LAB_06f00000),
    // +4 vector<GroupFeeling>, +0x14 player reputation (pub::Player::GetRep out).
    struct CGroupFeelingEnumerator : pub::Reputation::CEnumerator
    {
        std::vector<GroupFeeling> m_Feelings;                  // +0x04
        int m_Reputation = 0;                                   // +0x14

        char Execute(unsigned int groupID) override;
    };

    // LAB_06f00000 (06f00000-06f001f4, RET 4): feeling of the player's vibe towards
    // the group (0 when the call fails), push_back {group, feeling}, return 1.
    char CGroupFeelingEnumerator::Execute(unsigned int groupID)
    {
        float feeling;
        if (pub::Reputation::GetGroupFeelingsTowards(m_Reputation, groupID, feeling) != 0)
            feeling = 0.0f;

        GroupFeeling entry;
        entry.groupID = groupID;
        entry.feeling = feeling;
        m_Feelings.push_back(entry);
        return 1;
    }

    // Block handed to pub::Player::ReturnPlayerStats by msg 0x33: this 0x34-byte header, then shipTypesKilledCount {ship type, count} pairs,
    // then GroupCount {group, feeling} pairs.
    struct PlayerStatsBlock
    {
        int randomMissionsCompleted;                          // +0x00 type 7 + types 0..5
        int randomMissionsAborted;                            // +0x04 types 0..5
        int randomMissionsFailed;                             // +0x08 types 0..5
        float totalCashEarned;                                // +0x0c (float)(int)
        float totalTimePlayed;                                // +0x10 (float)(int)
        int systemsVisited;                                   // +0x14
        int basesVisited;                                     // +0x18
        int holesVisited;                                     // +0x1c
        unsigned int shipTypesKilledCount;                    // +0x20
        int rank;                                             // +0x24
        int worth;                                            // +0x28 cash + (int)asset value
        int moneyNeededToNextRank;                            // +0x2c
        int groupCount;                                       // +0x30
    };
    static_assert(sizeof(PlayerStatsBlock) == 0x34, "retail stats header is 0x34 bytes");

    // GameSupport message 0x31 parms (0x28 bytes).
    struct BestPathRequest
    {
        unsigned int playerID;                                // +0x00 the ReturnBestPath target
        // +0x04: the client's request word (Server IServerImpl::RequestBestPath packs client
        // data +0x00 here); Content only echoes it into the reply header +0.
        unsigned int clientCookie;
        unsigned int fromSystemID;                            // +0x08
        Vector fromPosition;                                  // +0x0c
        Vector toPosition;                                    // +0x18
        unsigned int toSystemID;                              // +0x24
    };
    static_assert(sizeof(BestPathRequest) == 0x28, "retail msg 0x31 parms are 0x28 bytes");

    // Reply block of message 0x31 for pub::Player::ReturnBestPath: this 0xc-byte header, then
    // Count points.
    struct BestPathHeader
    {
        unsigned int clientCookie;                            // +0x00 = request +0x04
        int count;                                            // +0x04
        // +0x08: same system -- set when BuildBestPathLegs (FUN_06f5e910) found no lane path;
        // across systems -- the failure flag (no route, a locked gate, a missing system
        // or a failed system path).
        bool flag8;
    };
    static_assert(sizeof(BestPathHeader) == 0xc, "retail best path header is 0xc bytes");

    struct BestPathPoint
    {
        Vector position;                                      // +0x00
        unsigned int objectID;                                // +0x0c leg ring / connection
        unsigned int systemID;                                // +0x10
    };
    static_assert(sizeof(BestPathPoint) == 0x14, "retail best path point is 0x14 bytes");

    struct CGameSupport : IDLL
    {
        unsigned int m_ControllerID;                            // +4

        explicit CGameSupport(unsigned int inControllerID);
        ~CGameSupport() override;
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // FUN_06f002e0 (message 5).
        static void OnPlayerLoad(PlayerLoadMessage const* message);
        // Message 0x33 body.
        static void OnPlayerStatsRequest(unsigned int const* playerID);
        // Message 0x36 body.
        static void OnPlayerLaunch(unsigned int const* playerID);
        // Message 0x31 body.
        static void OnBestPathRequest(BestPathRequest const* request);
    };

    // The point loop shared by both halves of message 0x31: per leg, its start point unless
    // it equals the previous end point (any unequal or unordered component adds it) --
    // dropped again when it is the block's first point and has no object -- then its end
    // point. Last is the previous end point (all zero at the start); Index the block's point
    // count, which the caller caps. Returns the last point written (null when none).
    BestPathPoint* AppendLegPoints(BestPathPoint* points, int* index, Vector* last,
                                    NNPathLeg const* leg, unsigned int systemID)
    {
        if (!(last->x == leg->pointA.x && last->y == leg->pointA.y && last->z == leg->pointA.z))
        {
            BestPathPoint* start = &points[*index];
            start->position = leg->pointA;
            start->objectID = leg->objectA;
            if (*index != 0 || leg->objectA != 0)
            {
                start->systemID = systemID;
                ++*index;
            }
        }
        BestPathPoint* end = &points[*index];
        end->position = leg->pointB;
        end->systemID = systemID;
        *last = end->position;
        end->objectID = leg->objectB;
        ++*index;
        return end;
    }

    // GameSupport message 0x31: the best path between two points, sent with
    // pub::Player::ReturnBestPath.
    void CGameSupport::OnBestPathRequest(BestPathRequest const* request)
    {
        if (request->fromSystemID == request->toSystemID)
        {
            // No system record -> no reply.
            CSystemInfo* system = FindSystemInfo(&request->fromSystemID);        // FUN_06f75f30
            if (system == nullptr)
                return;
            system->Load(false);                                                // FUN_06f75830

            std::list<NNPathLeg> legs;
            float const range = 500.0f;
            bool const path = BuildBestPathLegs(request->playerID, system, &request->fromPosition,
                                                 &request->toPosition, &legs, 0x19, &range, 1);

            // Two points per leg at most.
            std::vector<unsigned char> data(legs.size() * 0x28 + sizeof(BestPathHeader));
            BestPathHeader* header = reinterpret_cast<BestPathHeader*>(data.data());
            BestPathPoint* points =
                reinterpret_cast<BestPathPoint*>(data.data() + sizeof(BestPathHeader));
            int count = 0;
            Vector last;
            last = {0.0f, 0.0f, 0.0f};
            for (std::list<NNPathLeg>::const_iterator leg = legs.begin(); leg != legs.end(); ++leg)
                AppendLegPoints(points, &count, &last, &*leg, request->fromSystemID);

            header->clientCookie = request->clientCookie;
            header->count = count;
            header->flag8 = !path;
            pub::Player::ReturnBestPath(request->playerID, data.data(),
                                        count * (int)sizeof(BestPathPoint) +
                                            (int)sizeof(BestPathHeader));
            // The block is freed before the unload; the legs after it.
            data.clear();
            data.shrink_to_fit();
            system->Unload();                                                   // FUN_06f75840
            return;
        }

        // A 0x7c8 block (header + 99 points) and the gate path (type 1) between the systems
        // (FUN_06f29d80).
        // Deviation: the port allocates two points more than retail. The cap test sits only at
        // the loop top, so a leg that starts at point 98 writes point 99, 0x14 bytes past
        // retail's block, and the reply then reads it. The send size is retail's; only the
        // overrun lands in owned memory.
        int const maxPoints = 0x63;
        std::vector<unsigned char> data(0x7c8 + 2 * sizeof(BestPathPoint));
        BestPathHeader* header = reinterpret_cast<BestPathHeader*>(data.data());
        BestPathPoint* points =
            reinterpret_cast<BestPathPoint*>(data.data() + sizeof(BestPathHeader));
        std::list<unsigned int> route =
            GetSystemPath(request->fromSystemID, request->toSystemID, CONN_TYPE_JUMP_GATE);

        // The gates locked for the player (or everybody).
        std::vector<unsigned int> lockedGates;
        CollectContentGateLocks(request->playerID, lockedGates);

        if (route.size() < 2)
        {
            header->clientCookie = request->clientCookie;
            header->count = 0;
            header->flag8 = true;
            pub::Player::ReturnBestPath(request->playerID, data.data(),
                                        (int)sizeof(BestPathHeader));
            return;
        }

        // The walk starts at the route's second system.
        unsigned int currentSystemID = request->fromSystemID;
        unsigned int previousSystemID = currentSystemID;
        std::list<unsigned int>::const_iterator next = route.begin();
        ++next;
        int count = 0;
        bool failed = false;
        for (;;)
        {
            // Past the route's end, the target system.
            unsigned int nextSystemID;
            if (next != route.end())
            {
                nextSystemID = *next;
                ++next;
            }
            else
            {
                nextSystemID = request->toSystemID;
            }

            CSystemInfo* system = FindSystemInfo(&currentSystemID);
            if (system == nullptr)
            {
                failed = true;
                break;
            }
            system->Load(false);

            // Where the trip through this system starts: the request's point, or the jump in
            // from the previous system (FUN_06f29c10 type 1, its position FUN_06f2a190). A
            // locked entry gate is a failure; an earlier failure also stops here (only tested
            // when gates are locked).
            bool exitIsConnection = false;
            unsigned int exitObjectID = 0;
            Vector start;
            if (currentSystemID == request->fromSystemID)
            {
                start = request->fromPosition;
            }
            else
            {
                unsigned int const entryObjectID =
                    GetNextHopConnectionObject(currentSystemID, previousSystemID, CONN_TYPE_JUMP_GATE);
                Vector position;
                GetConnectionPosition(currentSystemID, entryObjectID, &position);
                start = position;
                if (!lockedGates.empty())
                {
                    if (std::find(lockedGates.begin(), lockedGates.end(), entryObjectID) !=
                        lockedGates.end())
                    {
                        failed = true;
                        break;
                    }
                    if (failed)
                        break;
                }
            }

            // Where it ends: the request's point, or the jump out to the next system.
            Vector end;
            if (currentSystemID == request->toSystemID)
            {
                end = request->toPosition;
            }
            else
            {
                exitObjectID = GetNextHopConnectionObject(currentSystemID, nextSystemID, CONN_TYPE_JUMP_GATE);
                Vector position;
                GetConnectionPosition(currentSystemID, exitObjectID, &position);
                end = position;
                exitIsConnection = true;
            }

            // A failed path marks the failure, and the walk goes on.
            std::list<NNPathLeg> legs;
            float const range = 1.0f;
            if (!BuildNNPath(system, &start, &end, &legs, 0x19, &range, 0))
            {
                failed = true;
            }
            else
            {
                // The last point written in this system gets the exit connection as its
                // object.
                BestPathPoint* lastPoint = nullptr;
                Vector last;
                last = {0.0f, 0.0f, 0.0f};
                for (std::list<NNPathLeg>::const_iterator leg = legs.begin();
                     leg != legs.end() && count < maxPoints; ++leg)
                {
                    lastPoint = AppendLegPoints(points, &count, &last, &*leg, currentSystemID);
                }
                if (lastPoint != nullptr && exitIsConnection)
                    lastPoint->objectID = exitObjectID;
            }

            system->Unload();
            if (currentSystemID == nextSystemID)
                break;
            previousSystemID = currentSystemID;
            currentSystemID = nextSystemID;
            if (count >= maxPoints)
                break;
        }

        if (failed)
            count = 0;
        header->clientCookie = request->clientCookie;
        header->flag8 = failed;
        header->count = count;
        pub::Player::ReturnBestPath(request->playerID, data.data(),
                                    count * (int)sizeof(BestPathPoint) +
                                        (int)sizeof(BestPathHeader));
    }

    // GameSupport message 0x36: build the player ship.
    void CGameSupport::OnPlayerLaunch(unsigned int const* playerID)
    {
        CContentPlayerShipParams params;                                        // FUN_06efff70
        params.m_ShipID = 0;
        pub::Player::GetShip(*playerID, params.m_ShipID);
        unsigned int shipArch;
        pub::Player::GetShipID(*playerID, shipArch);
        params.m_ShipArchID = shipArch;
        GetShipMissionProperties(shipArch, &params.m_ClassIDs);                   // FUN_06f587d0

        // The reputation handle takes the player state.
        CContentPlayerState* state = FindContentPlayerState(*playerID);          // FUN_06f49b00
        if (params.m_ReputationHandle != state)
        {
            if (params.m_ReputationHandle != nullptr)
                params.m_ReputationHandle->Release();
            params.m_ReputationHandle = state;
            if (state != nullptr)
                state->AddRef();
        }
        params.m_System = state->GetSystemRecord();                               // FUN_06f478c0

        // Fighters and freighters get their class id once.
        unsigned int type;
        pub::SpaceObj::GetType(params.m_ShipID, type);
        unsigned int const* classID = nullptr;
        if ((type & OBJ_FIGHTER) != 0)
            classID = &ID_FIGHTER;                                              // DAT_06fcf400
        else if ((type & OBJ_FREIGHTER) != 0)
            classID = &ID_FREIGHTER;                                            // DAT_06fcf3fc
        if (classID != nullptr &&
            std::find(params.m_ClassIDs.begin(), params.m_ClassIDs.end(), *classID) == params.m_ClassIDs.end())
        {
            params.m_ClassIDs.insert(params.m_ClassIDs.end(), *classID);           // FUN_06eae440
        }

        state->SetShipObject(new CContentPlayerShip(&params));                   // FUN_06f471d0, FUN_06f47880
    }

    // FUN_06efeb10 (06efeb10-06efeb89).
    CGameSupport::CGameSupport(unsigned int inControllerID)
        : m_ControllerID(inControllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, 1.0f);
        // The router ctor publishes itself in g_MessageRouter (DAT_06fcf254); the pointer is
        // not kept here.
        new CContentMessageRouter;
        LoadContentGameTables();
    }

    // FUN_06efebb0 (06efebb0-06efec06).
    CGameSupport::~CGameSupport()
    {
        UnloadContentGameTables();                                             // FUN_06efe870
        if (g_MessageRouter != nullptr)
            delete g_MessageRouter;
    }

    // FUN_06f002e0 (06f002e0-06f003d6).
    void CGameSupport::OnPlayerLoad(PlayerLoadMessage const* message)
    {
        CContentPlayerState* state = ReplaceContentPlayerState(message->playerID);
        message->reader->Reset();
        state->Load(message->reader);
    }

    // GameSupport message 0x33: build the statistics block and send it with
    // pub::Player::ReturnPlayerStats. Parms = &player id.
    void CGameSupport::OnPlayerStatsRequest(unsigned int const* playerID)
    {
        CContentPlayerState* state = FindContentPlayerState(*playerID);
        if (state == nullptr)
            return;

        CGroupFeelingEnumerator groups;
        pub::Player::GetRep(*playerID, groups.m_Reputation);
        pub::Reputation::EnumerateGroups(groups);
        int groupCount = (int)groups.m_Feelings.size();

        unsigned int shipTypeCount = state->GetShipTypesKilledCount();
        int groupsOffset = (int)(shipTypeCount * 8 + 0x34);
        int blockSize = groupsOffset + groupCount * 8;
        unsigned char* data = static_cast<unsigned char*>(operator new(blockSize));
        PlayerStatsBlock* block = reinterpret_cast<PlayerStatsBlock*>(data);

        state->CopyShipTypesKilled(reinterpret_cast<unsigned int*>(data + 0x34));
        block->randomMissionsCompleted = 0;
        block->randomMissionsAborted = 0;
        block->randomMissionsFailed = 0;
        block->randomMissionsCompleted += state->GetRandomMissionsCompleted(7);
        for (unsigned char missionType = 0; missionType < 6; ++missionType)
        {
            block->randomMissionsCompleted += state->GetRandomMissionsCompleted(missionType);
            block->randomMissionsAborted += state->GetRandomMissionsAborted(missionType);
            block->randomMissionsFailed += state->GetRandomMissionsFailed(missionType);
        }
        block->basesVisited = state->GetBasesVisitedCount();
        block->holesVisited = state->GetHolesVisitedCount();
        block->systemsVisited = state->GetSystemsVisitedCount();
        block->totalCashEarned = (float)state->GetTotalCashEarned();
        block->totalTimePlayed = (float)state->GetTotalTimePlayed();
        block->shipTypesKilledCount = shipTypeCount;

        if (pub::SinglePlayer())
        {
            pub::Player::GetRank(*playerID, block->rank);
        }
        else
        {
            float rank;
            pub::Reputation::GetRank(groups.m_Reputation, rank);
            block->rank = (int)rank;
        }

        int cash;
        pub::Player::InspectCash(*playerID, cash);
        float assetValue = 0.0f;
        pub::Player::GetAssetValue(*playerID, assetValue);
        block->worth = cash + (int)assetValue;
        pub::Player::GetMoneyNeededToNextRank(*playerID, block->moneyNeededToNextRank);

        block->groupCount = groupCount;
        GroupFeeling* groupOut = reinterpret_cast<GroupFeeling*>(data + groupsOffset);
        for (int index = 0; index < groupCount; ++index)
            groupOut[index] = groups.m_Feelings[index];

        pub::Player::ReturnPlayerStats(*playerID, data, blockSize);
        operator delete(data);
    }

    // LAB_06efec50 (06efec50-06effecd). Messages above 0x41 and the unlisted
    // ids in 0..0x41 fall through to the common return.
    void CGameSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        switch (messageID)
        {
        case Message::PLAYER_WORTH_CHANGED:
        {
            PlayerIDMessage const* message = static_cast<PlayerIDMessage const*>(parms);
            FindContentPlayerState(message->playerID)->RecalculateRank();
            break;
        }
        case Message::BASE_ENTER:
        {
            BaseMessage const* message = static_cast<BaseMessage const*>(parms);
            // Retail calls OnBaseChange on the lookup without a test (06eff196); the port skips it
            // for a player Content has no state for.
            CContentPlayerState* const state = FindContentPlayerState(message->playerID);
            if (state != nullptr)
                state->OnBaseChange(message->baseID);
            CContentBase* base = FindContentBaseInfo(&message->baseID);
            if (base != nullptr)
            {
                base->Load(nullptr);                            // FUN_06eaa820
                base->OnPlayerEnter(message->playerID);         // FUN_06eaa3e0
            }
            break;
        }
        case Message::BASE_EXIT:
        {
            BaseMessage const* message = static_cast<BaseMessage const*>(parms);
            CContentBase* base = FindContentBaseInfo(&message->baseID);
            CContentPlayerState* state = FindContentPlayerState(message->playerID);
            if (state != nullptr)
            {
                if (base != nullptr)
                    base->OnPlayerExit(message->playerID);      // FUN_06eaa790
                state->OnBaseChange(0);
            }
            break;
        }
        case Message::PLAYER_SAVE:
        {
            PlayerSaveMessage const* message = static_cast<PlayerSaveMessage const*>(parms);
            FindContentPlayerState(message->playerID)->Save(message->file);
            break;
        }
        case Message::PLAYER_LOAD:
            OnPlayerLoad(static_cast<PlayerLoadMessage const*>(parms));
            break;
        case Message::HEARTBEAT:
        {
            // Parms = float elapsed.
            float deltaTime = *static_cast<float const*>(parms);
            g_GameSupportElapsed = g_GameSupportElapsed + deltaTime;
            UpdateAllContentPlayerTimes(deltaTime);
            break;
        }
        case Message::LOCATION_ENTER:
        {
            FLocationMessage const* message = static_cast<FLocationMessage const*>(parms);
            FindContentPlayerState(message->playerID)->SetLocation(message->locationID);
            break;
        }
        case Message::LOCATION_EXIT:
        {
            FLocationMessage const* message = static_cast<FLocationMessage const*>(parms);
            FindContentPlayerState(message->playerID)->SetLocation(0);
            break;
        }
        case Message::SPACE_EXIT:
        {
            FLocationMessage const* message = static_cast<FLocationMessage const*>(parms);
            FindContentPlayerState(message->playerID)->SetShipObject(nullptr);
            break;
        }
        case Message::OBJECT_DESTROYED:
        {
            // Parms = ship id.
            CContentPlayerState* state =
                FindContentPlayerStateByShip(static_cast<unsigned int const*>(parms));
            if (state != nullptr)
            {
                state->SetShipObject(nullptr);
                state->m_ShipDestroyed = 1;
            }
            break;
        }
        case Message::SYSTEM_EXIT:
        {
            SystemMessage const* message = static_cast<SystemMessage const*>(parms);
            FindContentPlayerState(message->playerID)->OnSystemChange(0);
            break;
        }
        case Message::PLAYER_LOGOUT:
            // Parms = &player id.
            RemoveContentPlayerState(*static_cast<unsigned int const*>(parms));
            break;
        case Message::REQUEST_PLAYER_STATS:
            OnPlayerStatsRequest(static_cast<unsigned int const*>(parms));
            break;
        case Message::SYSTEM_ENTER:
        {
            SystemMessage const* message = static_cast<SystemMessage const*>(parms);
            FindContentPlayerState(message->playerID)->OnSystemChange(message->systemID);
            break;
        }
        case Message::LOAD_GAME:
        {
            // Parms = INI_Reader*.
            INIReader* reader = static_cast<INIReader*>(const_cast<void*>(parms));
            LoadDynBaseInfo(reader);                            // FUN_06eabf40
            reader->Reset();
            LoadContentGateLocks(reader);                       // FUN_06f67cd0
            reader->Reset();
            LoadDynSysInfo(reader);                             // FUN_06f76200
            reader->Reset();
            InitSystemPathTables();                             // FUN_06f29a90
            break;
        }
        case Message::SAVE_GAME:
        {
            // Parms = FILE*.
            FILE* file = static_cast<FILE*>(const_cast<void*>(parms));
            SaveContentBases(file);                             // FUN_06eac090
            SaveContentGateLocks(file);                         // FUN_06f67bc0
            VisitSystemInfos();                                 // FUN_06f76350
            break;
        }
        case Message::TRADELANE_ENTER:
        {
            // Parms = {ship, entry ring, target ring, system}. Retail tests neither System nor
            // the lane; the port tests both.
            unsigned int const* message = static_cast<unsigned int const*>(parms);
            CSystemInfo* system = FindSystemInfo(&message[3]);                  // FUN_06f75f30
            // Retail calls FindShip on the record without a null test; the port skips a message
            // for a system without a record.
            if (system == nullptr)
                break;
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(message[0]));   // FUN_06f73930
            if (ship == nullptr)
                break;
            TradeLane* lane;
            system->FindTradeLaneByRing(&message[1], &lane);                    // FUN_06f77e00
            // Retail reads the lane without a test (06efed55..06efed9a); the entry ring comes from
            // the client, so the port skips a ring that has no lane.
            if (lane == nullptr)
                break;
            std::vector<TradeLaneRing> const& rings = lane->rings;
            unsigned int entryIndex = 0xffffffff;
            unsigned int targetIndex = 0xffffffff;
            for (unsigned int index = 0; index < rings.size(); ++index)
            {
                unsigned int const ringID = rings[index].m_ObjectID;
                if (ringID == message[1])
                {
                    entryIndex = index;
                    if (targetIndex != 0xffffffff)
                        break;
                }
                else if (ringID == message[2])
                {
                    targetIndex = index;
                    if (entryIndex != 0xffffffff)
                        break;
                }
            }
            unsigned int shipID = ship->m_SpaceObjID;
            // Unsigned compare: forward when the entry comes first.
            if (entryIndex < targetIndex)
            {
                ship->SetTradeLaneRings(&message[1], &rings.back().m_ObjectID);         // FUN_06f576f0
                int const direction = 1;
                system->AddTradeLaneShip(&message[1], &direction, &shipID);     // FUN_06f78110
            }
            else
            {
                ship->SetTradeLaneRings(&message[1], &rings.front().m_ObjectID);
                int const direction = -1;
                system->AddTradeLaneShip(&message[1], &direction, &shipID);
            }
            break;
        }
        case Message::TRADELANE_EXIT:
        {
            // Parms = {ship, ring, ?, system}.
            unsigned int const* message = static_cast<unsigned int const*>(parms);
            CSystemInfo* system = FindSystemInfo(&message[3]);                  // FUN_06f75f30
            // Retail tests System only after FindShip used it (06efed1e-06efed2d); the port tests
            // it first.
            if (system == nullptr)
                break;
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(message[0]));   // FUN_06f73930
            if (ship == nullptr)
                break;
            unsigned int const noRing = 0;                                      // DAT_06fb7d60
            ship->SetTradeLaneRings(&noRing, &noRing);                                // FUN_06f576f0
            system->RemoveTradeLaneShip(&message[0], &message[1]);              // FUN_06f78dd0
            break;
        }
        case Message::SHIP_LEFT_SYSTEM:
        {
            // Parms = {ship, target}.
            unsigned int const* message = static_cast<unsigned int const*>(parms);
            CContentPlayerState* state = FindContentPlayerStateByShip(message);   // FUN_06f49bc0
            if (state != nullptr)
                state->m_ShipObject->OnTargetChanged(message + 1);                  // FUN_06f47430
            break;
        }
        case Message::SPACE_ENTER:
            // Player launch. The player id is the second dword, like messages 1 and 0x37.
            OnPlayerLaunch(static_cast<unsigned int const*>(parms) + 1);
            break;
        case Message::REQUEST_BEST_PATH:
            OnBestPathRequest(static_cast<BestPathRequest const*>(parms));
            break;
        default:
            break;
        }
    }
}

namespace
{
    // Retail DAT_06fcf42c (.data, zero at load): the last formation id handed out.
    unsigned int g_LastFormationID = 0;
}

// FUN_06efeb00 (06efeb00-06efeb0b). Declared in ShipFormations.h.
unsigned int __cdecl AllocateFormationID()
{
    return ++g_LastFormationID;
}

// FUN_06efec10 (06efec10-06efec16).
double __cdecl GetContentGameTime()
{
    return g_GameSupportElapsed;
}

// FUN_06efec20 (06efec20-06efec4e): retail tests the -1.0 sentinel by comparing both raw
// dwords (0 / 0xbff00000); -1.0 = DAT_06fb78f0.
double __cdecl GetContentTimeDistance(double const* a, double const* b)
{
    if (*a == -1.0 || *b == -1.0)
        return -1.0;
    return std::fabs(*a - *b);
}

IDLL* CreateGameSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CGameSupport(controllerID);
}
