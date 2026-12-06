// The SpaceSupport controller (the space-side message handler: NPC ship events, GCS, loot,
// docking and gate access).
//
// CreateInstance("SpaceSupport") builds a 4-byte object (FUN_06f5cd10); vtable 06fbbc08 has
// slot 0 HandleMessage (FUN_06f5d560) and slot 1 the deleting dtor (FUN_06f5cd80, which is
// IDLL::~IDLL only). The shared declarations are in SpaceSupport.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "SpaceSupport.h"

#include "NPCs/CombatReputation.h"   // TU56: OnDamageReputation / ApplyKillReputation / OnHeartbeatReputation
#include "Core/ContentInternal.h"
#include "Core/ContentMessageRouter.h"
#include "Core/ContentPlayerState.h"
#include "GateLocks.h"
#include "Core/Sort.h"        // ContentSort (the VC6 std::sort FUN_06f6ab00)
#include "DockQueues.h"
#include "NPCs/FactionProps.h"       // HandleFactionNameTimer (FUN_06f513c0)
#include "Comms/Gcs.h"                // g_GcsHandlers, g_GcsConversations, the category setters
#include "Guides/Guides.h"             // CContentGuide::SetShip (slot +0x20)
#include "Bases/LootProps.h"          // FindLootProps & co., CollectPhantomLoot (TU35)
#include "Missions/MissionObject.h"      // NNPathLeg
#include "NPCs/ContentNpcShip.h"
#include "NpcShipEventList.h"
#include "SpacePaths.h"         // BuildNNPath (FUN_06f5ea40)
#include "SpacePop.h"         // SpacePopExclusionSphere
#include "RandomMissions/RandomMissionDB.h"    // GetShipMissionProperties (TU51 FUN_06f587d0)
#include "Universe/SystemInfo.h"
#include "TradelaneRequests.h"  // HandleTradelaneRequest / Release (TU55, msgs 0x14 / 0x15)
#include "Common/IObjInspectImpl.h"       // BEHAVIOR_FORMATION
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::Destroy, DestroyType
#include "Server/GameObjectEvents.h"  // the records of controller messages 0x0d, 0x13, 0x39
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <vector>

// Retail DAT_06fd1c74: the SpaceSupport controller id (the object itself is
// only a vtable). Declared in ContentInternal.h; the message router sets its
// timers on it.
unsigned int g_SpaceSupportControllerID = 0;

// DAT_06fd1b9c (LAB_06f5cc60 / FUN_06f5cca0). See SpaceSupport.h.
std::list<CContentNpcShip*> g_SpaceSupportGuidedShips;

// Types and helpers local to this file.
namespace
{
    // Retail DAT_06fce770 (.data, only read): heartbeat period.
    float g_SpaceSupportHeartbeat = 1.0f;

    // Retail DAT_06fd1c2c, static init LAB_06f5c960: the next module-wide unique id
    // (DAT_06fce76c post-increment). Only read by the timer case: that timer cancels the
    // player's music. g_ContentNextUniqueID is constant-initialised, so it is
    // ready before this dynamic initialiser runs.
    unsigned int g_SpaceSupportMusicTimerID = g_ContentNextUniqueID++;

    struct CSpaceSupport : IDLL
    {
        explicit CSpaceSupport(unsigned int inControllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // FUN_06f5cda0.
        void InitGcs();
        // The long cases of HandleMessage.
        void OnFormationRequest(pub::Controller::ShipRequestMessage const* request);
        void OnHeartbeat(float const* elapsed);
        void OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter);
        void OnObjectDestroyed(ObjectDestroyedMessage* event);
        void OnSystemExit(pub::Controller::SystemExitMessage const* systemExit);
        void OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter);
        void OnTimerExpired(pub::Controller::TimerExpired const* timer);
        // FUN_06f5cfa0 (RET 0x10; this is not read): the loot of ShipId in Items --
        // duplicates merged, counts scaled by the worth of the players near the ship, a
        // random health, and with bAddPhantomLoot the [PhantomLoot] of its rank.
        void PrepareLoot(CSystemInfo* system, unsigned int shipID, std::vector<EquipDesc>* items,
                         bool addPhantomLoot);
        // FUN_06f68960 (RET 4; this is not read; caller msg 0x36 in multiplayer):
        // every solar of the system takes the launching player's feeling towards its
        // affiliation as its attitude towards him when the two differ by more than 0.01.
        void SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter);
        // FUN_06f5e680 (RET 8; this and System are not read; caller OnObjectDestroyed for a
        // destroyed NPC ship): a destroyed formation leader hands its
        // formation, directives and guide to a new leader (true), or with no NPC wingman
        // left frees the player wingmen (false). False for a wingman or no ship.
        bool PromoteFormationLeader(CSystemInfo* system, CContentNpcShip* ship);
        // FUN_06f5e550 (RET 4; this is not read): the new leader among Ships -- NPC ships
        // only (vtable slot 1), a LARGE_SHIPS member over any other, then the higher
        // reputation rank (the first wins a tie); it is moved to the front of Ships.
        CContentShipBase* PickFormationLeader(std::list<CContentShipBase*>* ships);
    };

    // FUN_06f68960 (06f68960-06f68ab9), on SPACE_ENTER.
    void CSpaceSupport::SyncSolarAttitudes(pub::Controller::SpaceEnterMessage const* spaceEnter)
    {
        unsigned int shipID = 0;
        pub::Player::GetShip(spaceEnter->playerID, shipID);
        if (shipID == 0)
            return;

        // Up to 1000 objects of the system, any distance from the origin (radius FLT_MAX,
        // type mask 0xfdff).
        unsigned int objects[0x3e8];
        unsigned int count = 0;
        Vector origin;
        origin = {0.0f, 0.0f, 0.0f};
        pub::System::ScanObjects(spaceEnter->systemID, objects, 0x3e8, origin, 3.40282347e+38f,
                                 OBJ_SOLAR_NO_WAYPOINT_MASK, count);

        int playerRep = -1;
        if (pub::SpaceObj::GetRep(shipID, playerRep) != 0)
            return;
        if (playerRep == -1 || count == 0)
            return;

        for (unsigned int index = 0; index < count; ++index)
        {
            int solarRep = -1;
            unsigned int affiliation = NO_AFFILIATION;
            if (pub::SpaceObj::GetSolarRep(objects[index], solarRep) != 0)
                continue;
            if (pub::Reputation::GetAffiliation(solarRep, affiliation) != 0)
                continue;

            // Both results ignored.
            float attitude = 0.0f;
            float feeling = 0.0f;
            pub::Reputation::GetAttitude(solarRep, playerRep, attitude);
            pub::Reputation::GetReputation(playerRep, affiliation, feeling);

            // 0.01 = DAT_06fbbb88 (double); unordered skips.
            if (std::fabs((double)attitude - (double)feeling) > 0.01)
                pub::Reputation::SetAttitude(solarRep, playerRep, feeling);
        }
    }

    // Retail DAT_06fd1b98, static init LAB_06f5cf70: the radius of the players whose worth
    // scales a loot drop (FUN_06f5cfa0).
    float g_SpaceSupportLootRadius = 5000.0f;

    // FUN_06f5e550 (06f5e550-06f5e676).
    CContentShipBase* CSpaceSupport::PickFormationLeader(std::list<CContentShipBase*>* ships)
    {
        unsigned int const largeShips = CreateID("LARGE_SHIPS");
        CContentShipBase* best = nullptr;
        std::list<CContentShipBase*>::iterator bestIt = ships->end();
        for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end();
             ++it)
        {
            CContentShipBase* candidate = (*it)->IsNpcShip() ? *it : nullptr;
            if (best == nullptr)
            {
                if (candidate != nullptr)
                {
                    best = candidate;
                    bestIt = it;
                }
                continue;
            }
            if (candidate == nullptr)
                continue;

            // A large ship beats a non-large one; otherwise (both large or neither) the
            // candidate needs a strictly higher rank.
            bool compareRanks = false;
            if (candidate->IsInShipClass(&largeShips))                      // FUN_06f575d0
            {
                if (!best->IsInShipClass(&largeShips))
                {
                    best = candidate;
                    bestIt = it;
                    continue;
                }
                compareRanks = true;
            }
            else if (!best->IsInShipClass(&largeShips))
            {
                compareRanks = true;
            }
            if (!compareRanks)
                continue;

            int const candidateRank = candidate->GetReputationRank();   // FUN_06f33e40
            if (best->GetReputationRank() < candidateRank)
            {
                best = candidate;
                bestIt = it;
            }
        }

        // The leader moves to the front. With no NPC ship retail would unlink the list head
        // itself -- the only caller always has one.
        ships->erase(bestIt);
        ships->push_front(best);
        return best;
    }

    // FUN_06f5e680 (06f5e680-06f5e8ff).
    bool CSpaceSupport::PromoteFormationLeader(CSystemInfo* /*System*/, CContentNpcShip* ship)
    {
        // No ship, or a wingman -> false.
        if (ship == nullptr)
            return false;
        if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
            return false;

        std::vector<CContentShipBase*> members;
        std::list<CContentShipBase*> npcWingmen;
        std::list<CContentShipBase*> playerWingmen;
        CollectFormationMembers(&members, ship->GetFormationID());               // FUN_06f66220

        // The wingmen, split by whether a player flies them.
        for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end();
             ++it)
        {
            CContentShipBase* member = *it;
            if (member->GetFormationSlot() == 0 || member->GetFormationID() == NO_FORMATION_ID)
                continue;
            unsigned int memberID = member->GetSpaceObjID();
            if (FindContentPlayerStateByShip(&memberID) == nullptr)
                npcWingmen.push_back(member);
            else
                playerWingmen.push_back(member);
        }

        if (npcWingmen.empty())
        {
            // No NPC wingman: every player wingman (looked up again in its system) still in
            // a formation stops docking behind the leader and leaves the formation.
            for (std::list<CContentShipBase*>::iterator it = playerWingmen.begin();
                 it != playerWingmen.end(); ++it)
            {
                CContentShipBase* wingman =
                    static_cast<CContentShipBase*>((*it)->GetSystem()->FindShip((*it)->GetSpaceObjID()));
                if (wingman == nullptr || wingman->GetFormationID() == NO_FORMATION_ID)
                    continue;
                CancelDockingBehindLeader(wingman, wingman->GetFormationID());  // FUN_06f6ee40
                wingman->SetFormation(0xffffffff, 0, nullptr);              // FUN_06f576c0
            }
            return false;
        }

        // The player wingmen go after the NPC ones.
        for (std::list<CContentShipBase*>::iterator it = playerWingmen.begin();
             it != playerWingmen.end(); ++it)
            npcWingmen.push_back(*it);

        // The new leader, a new formation of the same layout (FUN_06f66ec0), the old
        // leader's directives (FUN_06f579c0) and its guide (+0x178, FUN_06f34b70).
        CContentShipBase* newLeader = PickFormationLeader(&npcWingmen);
        FormFormation(&npcWingmen, ship->GetFormation(), false);
        newLeader->FollowDirectivesOf(ship);
        static_cast<CContentNpcShip*>(newLeader)->SetGuide(ship->GetGuide(), true, false);

        // To controller 0 (DAT_06fbbb78).
        pub::Controller::FormationLeaderChangedMessage msg;
        msg.newLeader = newLeader;
        msg.oldLeader = ship;
        unsigned int const controllerID = 0;
        pub::Controller::_SendMessage(controllerID, pub::Controller::Message::FORMATION_LEADER_CHANGED,
                                      &msg);
        return true;
    }

    // FUN_06f5cd10 (06f5cd10-06f5cd71).
    CSpaceSupport::CSpaceSupport(unsigned int inControllerID)
    {
        g_SpaceSupportControllerID = inControllerID;
        pub::Controller::SetHeartbeatInterval(g_SpaceSupportControllerID, g_SpaceSupportHeartbeat);
        InitGcs();
    }

    // FUN_06f5cda0 (06f5cda0-06f5cf44): the GCS handlers, category intervals (FUN_06eeba50;
    // 12.0f DAT_06fbbbb0, 30.0f DAT_06fbbbb4, 3.0f DAT_06fbbbb8, 6.0 computed as 3.0 + 3.0),
    // the default interval (FUN_06eeba30, 15.0f DAT_06fbbbbc widened), the chances
    // (FUN_06eebb00) and the speaker / listener categories (FUN_06eebbb0 / FUN_06eebc60).
    void CSpaceSupport::InitGcs()
    {
        int type = GCS_HANDLER_DOCK_HAIL;
        g_GcsHandlers.AddHandler(&type);
        type = GCS_HANDLER_COMBAT;
        g_GcsHandlers.AddHandler(&type);
        type = GCS_HANDLER_FIDGET;
        g_GcsHandlers.AddHandler(&type);

        SetGcsCategoryInterval(GCS_EVENT_DOCK_GRANTED, 12.0f);
        SetGcsCategoryInterval(GCS_EVENT_FIDGET, 30.0f);
        SetGcsDefaultInterval((double)15.0f);
        SetGcsCategoryChance(GCS_EVENT_KILLED, 0.4f);
        SetGcsCategoryChance(GCS_EVENT_DAMAGED, 0.05f);
        SetGcsCategoryInterval(GCS_EVENT_DAMAGED, 3.0f + 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_KILLED, 0.0f);
        SetGcsCategoryInterval(GCS_EVENT_IN_SIGHTS, 3.0f + 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_ENGAGE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_COMBAT_OVER, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_NO_ENGAGE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_DRIFT, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_FLEE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_FRIENDLY_FIRE, 3.0f);
        SetGcsCategoryInterval(GCS_EVENT_LEADER_CHANGED, 3.0f);

        int const categories[] = {
            GCS_EVENT_DAMAGED, GCS_EVENT_KILLED, GCS_EVENT_IN_SIGHTS, GCS_EVENT_COMBAT_OVER,
            GCS_EVENT_NO_ENGAGE, GCS_EVENT_DRIFT, GCS_EVENT_FLEE, GCS_EVENT_FRIENDLY_FIRE,
            GCS_EVENT_LEADER_CHANGED};
        for (int index = 0; index < (int)(sizeof(categories) / sizeof(categories[0]));
             ++index)
        {
            EnableGcsSpeakerCategory(categories[index]);
            EnableGcsListenerCategory(categories[index]);
        }
    }

    // FUN_06f5cfa0 (06f5cfa0-06f5d550). Callers: case 0x13 (one item, no phantom loot) and
    // OnObjectDestroyed (the dropped equipment, phantom loot on).
    void CSpaceSupport::PrepareLoot(CSystemInfo* system, unsigned int shipID,
                                    std::vector<EquipDesc>* items, bool addPhantomLoot)
    {
        // FUN_06f6ab00 = the VC6 std::sort with LAB_06f5cf80 (unsigned ArchId compare).
        ContentSort(items->data(), items->data() + items->size(),
                    [](EquipDesc const& a, EquipDesc const& b) { return a.m_ArchID < b.m_ArchID; });

        // Runs of one arch id fold into their first item.
        std::vector<EquipDesc>::iterator current = items->begin();
        while (current != items->end())
        {
            std::vector<EquipDesc>::iterator next = current + 1;
            while (next != items->end() && next->m_ArchID == current->m_ArchID)
            {
                current->SetCount(current->m_Count + next->m_Count);
                next = items->erase(next);
            }
            current = next;
        }

        // Neither caller tests the FindSystemInfo result.
        CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
        if (ship == nullptr)
            return;

        // The players within DAT_06fd1b98 of the ship.
        std::vector<CContentPlayerState*> players;
        Vector position;
        ship->GetPosition(&position);
        system->FindPlayersNear(&position, &g_SpaceSupportLootRadius, &players);

        // Their worth summed in a float (rounded per player).
        float worth = 0.0f;
        for (std::vector<CContentPlayerState*>::iterator it = players.begin();
             it != players.end(); ++it)
            worth = (float)((*it)->GetWorth() + (double)worth);

        if (!items->empty())
        {
            int const worthValue = (int)worth;

            for (std::vector<EquipDesc>::iterator item = items->begin(); item != items->end();
                 ++item)
            {
                // The loot properties of the item's good, else the default commodity /
                // equipment record (not null-tested).
                // The original keeps the previous item's values when a query fails; here each
                // item starts at good 0, not a commodity.
                unsigned int const archID = item->m_ArchID;
                unsigned int goodID = 0;
                bool commodity = false;
                pub::TranslateArchToGood(archID, goodID);
                pub::IsCommodity(goodID, commodity);
                FLootProps* props = FindLootProps(&goodID);                 // FUN_06f05060
                if (props == nullptr)
                {
                    if (commodity)
                        props = FindDefaultCommodityLootProps();            // FUN_06f05000
                    else
                        props = FindDefaultEquipmentLootProps();            // FUN_06f05030
                }

                int const count = item->m_Count;
                int newCount = 0;
                // Worth below drop_properties[1] (signed) -> 0.
                if (worthValue >= props->minWorth)
                {
                    // The excess worth, per drop_properties[2], capped at the count, rounded
                    // (0.5 = DAT_06fb74e0); a divisor 0 keeps the count; no excess gives 0.
                    int const excess = worthValue - props->minWorth;
                    int scaled = 0;
                    if (excess > 0)
                    {
                        scaled = count;
                        if (props->worthPerUnit != 0)
                        {
                            int capped = excess / props->worthPerUnit;
                            if (capped >= count)
                                capped = count;
                            scaled = (int)floor((double)capped + 0.5);
                        }
                    }

                    // + drop_properties[3], at most drop_properties[4], then at most the count.
                    int bounded = props->maxCandidates;
                    if (props->bonusCount + scaled < props->maxCandidates)
                        bounded = scaled + props->bonusCount;
                    if (bounded >= count)
                        bounded = count;

                    // x = (float)(n * drop chance); floor(x) items, and one more when
                    // rand()/32768 < the float fraction (unordered skips).
                    float const expected = (float)(
                        (double)bounded * (double)props->dropChance);
                    newCount = (int)floor((double)expected);
                    float const fraction = (float)(
                        (double)expected - floor((double)expected));
                    if ((double)rand() * (double)(1.0f / 32768.0f) <
                        (double)fraction)
                        ++newCount;

                    // At most drop_properties[5].
                    if (newCount >= props->maxDrops)
                        newCount = props->maxDrops;
                }

                // Health 0.5 + rand()/32768 * 0.3 (DAT_06fbbc10 is the double of 0.3f,
                // DAT_06fb74e0 0.5).
                float const status = (float)(
                    (double)rand() * (double)(1.0f / 32768.0f) *
                        (double)0.3f +
                    0.5);
                item->SetStatus(status);
                item->SetCount(newCount);
            }
        }

        // Phantom loot only when asked for, for an NPC ship whose affiliation (FUN_06eb7070)
        // is not 0x62e8.
        if (!addPhantomLoot || !ship->IsNpcShip() || ship->GetAffiliation() == 0x62e8)
            return;

        std::vector<PhantomLoot const*> phantoms;
        int const rank = ship->GetReputationRank();
        CollectPhantomLoot(&rank, &phantoms);
        for (std::vector<PhantomLoot const*>::iterator it = phantoms.begin();
             it != phantoms.end(); ++it)
        {
            // Unordered skips.
            float const chance = (*it)->percentChance;
            if (!((double)rand() * (double)(1.0f / 32768.0f) <
                  (double)chance))
                continue;

            // Signed division.
            EquipDesc desc;
            desc.SetArchID((*it)->nickname.m_ID);
            int const range = (*it)->numToDropMax - (*it)->numToDropMin + 1;
            desc.SetCount(rand() * range / 32768 + (*it)->numToDropMin);

            items->push_back(desc);
        }
    }

    // The inline search of g_DockingShips by ship id in cases 0x11, 0x12, 0x27, 0x28, 0x3a.
    std::list<DockQueueEntry>::iterator FindDockingShip(unsigned int shipID)
    {
        return FindDockQueueEntry(&g_DockingShips, shipID);
    }

    // The inline map erase of cases 0x37 / 0x3a (FUN_06f694b0 over begin..end).
    void EraseAllDockLaunchQueues()
    {
        g_DockLaunchQueues.erase(g_DockLaunchQueues.begin(), g_DockLaunchQueues.end());
    }

    // The inline vector erase of case 0x39: the first terminal state of this target.
    void EraseFirstTerminalOf(std::vector<DockTerminal>* terminals, unsigned int dockTargetID)
    {
        for (std::vector<DockTerminal>::iterator it = terminals->begin(); it != terminals->end();
             ++it)
        {
            if (it->dockTargetID == dockTargetID)
            {
                terminals->erase(it);
                return;
            }
        }
    }

    // FUN_06f5d560 (06f5d560-06f5e44b, RET 8). msg reads the payload of SYSTEM_LOADED and
    // SYSTEM_UNLOADED, a single system id.
    // Order: some ids first go to the GCS set DAT_06fd1bf0 (FUN_06ee9900) and to the NPC ship
    // event list (FUN_06f683e0); then the main switch; then a tail run for every id: 0x3c /
    // 0x3d to the GCS set, ApplyDockTerminalStates (FUN_06f6bc20) unless 0x1007, and every
    // non-null ship of g_SpaceSupportGuidedShips forwards (id, parms) to its guide
    // (FUN_06f34c30) before the null entries are erased.
    void CSpaceSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        unsigned int const* msg = static_cast<unsigned int const*>(parms);

        switch (messageID)
        {
        case Message::OBJECT_DAMAGED:
        case Message::HAIL:
        case Message::HEARTBEAT:
        case Message::PHANTOM_ENTER:
        case Message::PHANTOM_EXIT:
        case Message::DEATH_FUSE_LIT:
        case Message::OBJECT_DESTROYED:
        case Message::TIMER_EXPIRED:
        case Message::COMBAT_STATE:
        case Message::COMBAT_DRIFT:
        case Message::NPC_TURNED_HOSTILE:
        case Message::FLEE_REQUEST:
        case Message::DAMAGE_REPUTATION:
        case Message::FORMATION_LEADER_CHANGED:
        case Message::SHIP_IN_SIGHTS:
            g_GcsHandlers.HandleMessage(messageID, parms);                     // FUN_06ee9900
            break;
        default:
            break;
        }

        if (messageID == Message::COMM_COMPLETE || messageID == Message::OBJECT_DESTROYED ||
            messageID == Message::TIMER_EXPIRED)
            g_NpcShipEvents.HandleMessage(messageID, parms);                   // FUN_06f683e0

        switch (messageID)
        {
        case Message::COMM_COMPLETE:
        {
            // A comm line ended.
            pub::Controller::CommCompleteMessage const* done =
                static_cast<pub::Controller::CommCompleteMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&done->systemID);
            if (system != nullptr)
                system->SendPendingComms(done->speakerID, done->listenerID,
                                         done->lastTextID);                     // FUN_06f72980
            g_GcsConversations.OnMessage(done);                                // FUN_06ee8bd0
            break;
        }
        case Message::OBJECT_DAMAGED:
        {
            ObjectDamagedMessage const* event = static_cast<ObjectDamagedMessage const*>(parms);
            OnDamageReputation(event);                                        // FUN_06f70490
            CSystemInfo* system = FindSystemInfo(&event->systemID);           // not null-tested
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(event->objID));
            if (ship != nullptr)
                ship->AddDamage(&event->inflictorID, event->damage);          // FUN_06f57310
            break;
        }
        case Message::DOCK_CANCEL:
        {
            pub::Controller::DockCancelMessage const* const cancel =
                static_cast<pub::Controller::DockCancelMessage const*>(parms);
            CancelShipDocking(cancel->shipID, cancel->targetID, true);        // FUN_06f6e810
            break;
        }
        case Message::DOCK_COMPLETE:
        {
            pub::Controller::DockCompleteMessage const* const docked =
                static_cast<pub::Controller::DockCompleteMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&docked->systemID);
            if (system == nullptr)
                break;
            unsigned int systemID = system->GetSystemID();
            BreakFormationAtDock(&systemID, &docked->shipID, true, false);   // FUN_06f6d920
            SetDockEquipment(docked->shipID, false, false, nullptr);         // FUN_06f6dff0
            std::list<DockQueueEntry>::iterator it = FindDockingShip(docked->shipID);
            if (it == g_DockingShips.end())
                break;
            FinishDocking(&it);                                               // FUN_06f6e9d0
            UpdateDockQueues();                                               // FUN_06f6c250
            break;
        }
        case Message::DOCK_REQUEST:
        {
            pub::Controller::DockRequestMessage const* const request =
                static_cast<pub::Controller::DockRequestMessage const*>(parms);
            std::list<DockQueueEntry>::iterator it = FindDockingShip(request->shipID);
            if (it != g_DockingShips.end())
                FinishDocking(&it);
            // FUN_06f6e110; its DOCK_HOST_RESPONSE is not used here.
            HandleDockRequest(request);
            break;
        }
        case Message::EQUIP_DROP_LOOT:
        {
            // Equipment about to drop as loot (Server copies Desc back and loots that). Not
            // inflicted by a player's ship -> the count becomes 0.
            EquipDropLootMessage* event =
                static_cast<EquipDropLootMessage*>(const_cast<void*>(parms));
            if (FindContentPlayerStateByShip(&event->inflictorID) == nullptr)
            {
                event->desc.SetCount(0);
                break;
            }
            // A one-element copy goes through PrepareLoot and is copied back.
            std::vector<EquipDesc> items;
            items.insert(items.begin(), 1, event->desc);
            PrepareLoot(FindSystemInfo(&event->systemID), event->objID, &items, false);
            event->desc = items[0];
            break;
        }
        case Message::TRADELANE_REQUEST:
            // FUN_06f6fcb0 (this not read).
            HandleTradelaneRequest(static_cast<pub::Controller::TradelaneRequestMessage const*>(parms));
            break;
        case Message::TRADELANE_RELEASE:
            // FUN_06f6fc90.
            HandleTradelaneRelease(static_cast<pub::Controller::ShipRequestMessage const*>(parms));
            break;
        case Message::FORMATION_REQUEST:
            OnFormationRequest(static_cast<pub::Controller::ShipRequestMessage const*>(parms));
            break;
        case Message::FORMATION_LEAVE:
        {
            pub::Controller::ShipRequestMessage const* const request =
                static_cast<pub::Controller::ShipRequestMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&request->systemID);         // not null-tested
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(request->shipID));
            if (ship != nullptr && ship->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(ship, ship->GetFormationID());           // FUN_06f6ee40
                ship->SetFormation(0xffffffff, 0, nullptr);                   // FUN_06f576c0
            }
            ResetFormationState(static_cast<CContentShipBase*>(system->FindShip(request->shipID)));
            if (!pub::SinglePlayer())
                break;
            CContentPlayerState* player = FindContentPlayerStateByShip(&request->shipID);
            if (player != nullptr && player->GetManeuverBehaviorID() == BEHAVIOR_FORMATION)                   // FUN_06f48c10
                player->SetManeuverBehaviorID(0);                                        // FUN_06f48c20
            break;
        }
        case Message::HEARTBEAT:
            OnHeartbeat(static_cast<float const*>(parms));
            break;
        case Message::SHIP_LEFT_SYSTEM:
        {
            // An object of the system's list is destroyed.
            pub::Controller::ShipLeftSystemMessage const* left =
                static_cast<pub::Controller::ShipLeftSystemMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&left->systemID);
            if (system == nullptr || system->FindSpaceObj(left->shipID) == nullptr) // FUN_06f73990
                break;
            pub::SpaceObj::Destroy(left->shipID, DESTROY_VANISH);
            break;
        }
        case Message::Msg0x27:
        {
            // Landed: the ship's docking ends; otherwise its dock terminal is marked.
            pub::Controller::DockEventMessage const* const dock =
                static_cast<pub::Controller::DockEventMessage const*>(parms);
            if (dock->land)
            {
                CancelShipDocking(dock->shipID, 0, false);
                break;
            }
            std::list<DockQueueEntry>::iterator it = FindDockingShip(dock->shipID);
            if (it == g_DockingShips.end())
                break;
            it->finishOnClear = true;
            MarkDockTerminal(it->dockTargetID, it->dockIndex, false);
            UpdateDockQueues();
            break;
        }
        case Message::LAUNCH_COMPLETE:
        {
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(static_cast<pub::Controller::LaunchCompleteMessage const*>(parms)->shipID);
            if (it != g_DockingShips.end())
                FinishDocking(&it);
            break;
        }
        case Message::PLAYER_MANEUVER:
        {
            pub::Controller::PlayerManeuverMessage const* maneuver =
                static_cast<pub::Controller::PlayerManeuverMessage const*>(parms);
            CContentPlayerState* player = FindContentPlayerState(maneuver->playerID);  // FUN_06f49b00
            if (player == nullptr)
                break;
            player->SetManeuverBehaviorID(maneuver->behaviorID);
            player->SetManeuverTargetID(maneuver->targetID);
            break;
        }
        case Message::FREE_TERMINAL_REQUEST:
        {
            // The player's ship arch, its mission properties (TU51 FUN_06f587d0), a terminal for
            // them (index -1 in multiplayer, 0 in single player; no position) ->
            // ReportFreeTerminal on 4.
            pub::Controller::FreeTerminalRequestMessage const* request =
                static_cast<pub::Controller::FreeTerminalRequestMessage const*>(parms);
            unsigned int shipArchID;
            pub::Player::GetShipID(request->playerID, shipArchID);
            std::vector<unsigned int> classIDs;
            if (GetShipMissionProperties(shipArchID, &classIDs))
            {
                int dockIndex = pub::SinglePlayer() ? 0 : -1;
                if (ChooseDockTerminal(&classIDs, &request->dockTargetID, nullptr, &dockIndex) ==
                    DOCK_HOST_RESPONSE_PROCEED)
                    pub::ReportFreeTerminal(request->dockTargetID, dockIndex);
            }
            break;
        }
        case Message::SPACE_ENTER:
            OnSpaceEnter(static_cast<pub::Controller::SpaceEnterMessage const*>(parms));
            break;
        case Message::SPACE_EXIT:
        {
            // No system or an empty one drops every launch queue.
            pub::Controller::SpaceExitMessage const* spaceExit =
                static_cast<pub::Controller::SpaceExitMessage const*>(parms);
            if ((spaceExit->systemID & ID_VALUE_MASK) == 0 ||
                !IsContentSystemOccupied(spaceExit->systemID))
                EraseAllDockLaunchQueues();                                   // FUN_06f694b0
            CSystemInfo* system = FindSystemInfo(&spaceExit->systemID);
            if (system != nullptr)
                system->OnPlayerChanged(
                    FindContentPlayerState(spaceExit->playerID));             // FUN_06f72c90
            break;
        }
        case Message::OBJECT_DESTROYED:
            OnObjectDestroyed(static_cast<ObjectDestroyedMessage*>(const_cast<void*>(parms)));
            break;
        case Message::SYSTEM_EXIT:
            OnSystemExit(static_cast<pub::Controller::SystemExitMessage const*>(parms));
            break;
        case Message::SYSTEM_ENTER:
            OnSystemEnter(static_cast<pub::Controller::SystemEnterMessage const*>(parms));
            break;
        case Message::SYSTEM_LOADED:
            // Not null-tested.
            FindSystemInfo(&msg[0])->LoadFull();                              // FUN_06f75940
            break;
        case Message::SYSTEM_UNLOADED:
            // Every applied terminal state is forgotten.
            FindSystemInfo(&msg[0])->UnloadFull();                            // FUN_06f75bc0
            g_DockTerminalsApplied.clear();
            break;
        case Message::TIMER_EXPIRED:
            OnTimerExpired(static_cast<pub::Controller::TimerExpired const*>(parms));
            break;
        case Message::DAMAGE_REPUTATION:
        {
            // Provoked, and a player's ship sharing its formation group with the other ship
            // -> the ship leaves the formation.
            pub::Controller::DamageReputationMessage const* const reputation =
                static_cast<pub::Controller::DamageReputationMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&reputation->systemID);
            if (system == nullptr || reputation->provoked != 1)
                break;
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(reputation->attackerID));
            CContentShipBase* other = static_cast<CContentShipBase*>(system->FindShip(reputation->victimID));
            if (ship == nullptr || other == nullptr)
                break;
            if (FindContentPlayerStateByShip(&reputation->attackerID) == nullptr)
                break;
            if (ship->GetFormationID() == other->GetFormationID())
                RemoveFromFormation(ship);                                    // FUN_06f67090
            break;
        }
        case Message::NPC_SHIP_CREATED:
            // Parms = &ship.
            ResetFormationState(*static_cast<CContentNpcShip* const*>(parms)); // FUN_06f671a0
            break;
        default:
            break;
        }

        // The tail, for every id.
        if (messageID == Message::SYSTEM_LOADED || messageID == Message::SYSTEM_UNLOADED)
            g_GcsHandlers.HandleMessage(messageID, parms);                     // FUN_06ee9900
        if (messageID != Message::JUMPGATE_ACT)
            ApplyDockTerminalStates();                                        // FUN_06f6bc20

        for (std::list<CContentNpcShip*>::iterator it = g_SpaceSupportGuidedShips.begin();
             it != g_SpaceSupportGuidedShips.end(); ++it)
        {
            if (*it != nullptr)
                (*it)->ForwardToGuide(messageID, parms);                      // FUN_06f34c30
        }
        std::list<CContentNpcShip*>::iterator it = g_SpaceSupportGuidedShips.begin();
        while (it != g_SpaceSupportGuidedShips.end())
        {
            if (*it != nullptr)
                ++it;
            else
                it = g_SpaceSupportGuidedShips.erase(it);
        }
    }

    // Case FORMATION_REQUEST of FUN_06f5d560: a ship asks to join a formation.
    void CSpaceSupport::OnFormationRequest(pub::Controller::ShipRequestMessage const* request)
    {
        CSystemInfo* system = FindSystemInfo(&request->systemID);         // FUN_06f75f30
        int const result =
            HandleFormationRequest(&request->shipID, &request->targetID, system); // FUN_06f66690
        if (result == 0)
        {
            // The ship (not null-tested) leaves its old formation state, is told OK, and
            // follows a docking leader.
            CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(request->shipID));
            ResetFormationState(ship);                                    // FUN_06f671a0
            pub::SpaceObj::FormationResponse(request->shipID, FORMATION_RTYPE_OK);
            FollowLeaderIntoDock(ship);                                   // FUN_06f6ed10
        }
        else
        {
            pub::SpaceObj::FormationResponse(request->shipID, (FormationRtype)result);
        }
    }

    // Case HEARTBEAT of FUN_06f5d560.
    void CSpaceSupport::OnHeartbeat(float const* elapsed)
    {
        // Every system runs its NPC ship lives, then every system drops its flagged
        // objects (both with the heartbeat period DAT_06fce770, not the elapsed time).
        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();  // FUN_06f75f20
        for (std::map<unsigned int, CSystemInfo>::iterator it = systems->begin();
             it != systems->end(); ++it)
        {
            it->second.UpdateNpcShipLives(g_SpaceSupportHeartbeat);        // FUN_06f73fa0
        }
        for (std::map<unsigned int, CSystemInfo>::iterator it = systems->begin();
             it != systems->end(); ++it)
        {
            it->second.DestroyFlaggedObjectsAwayFromPlayers(g_SpaceSupportHeartbeat); // FUN_06f73dd0
        }
        UpdateDockQueues();                                               // FUN_06f6c250
        LaunchQueuedShips();                                              // FUN_06f607e0
        OnHeartbeatReputation(g_SpaceSupportHeartbeat);                    // FUN_06f70480
        float deltaTime = *elapsed;
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
                 players.begin();
             it != players.end(); ++it)
        {
            CContentPlayerShip* ship = it->second->GetShipObject();
            if (ship != nullptr)
                ship->UpdateHostileContacts(deltaTime);                   // FUN_06f47590
        }
        g_GcsConversations.Update(deltaTime);                              // FUN_06ee8c50
    }

    // Case SPACE_ENTER of FUN_06f5d560: a player launched.
    void CSpaceSupport::OnSpaceEnter(pub::Controller::SpaceEnterMessage const* spaceEnter)
    {
        if (!pub::SinglePlayer())
            SyncSolarAttitudes(spaceEnter);
        unsigned int targetType;
        if (pub::SpaceObj::GetType(spaceEnter->launchObjID, targetType) != 0)
            return;
        if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                           OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL |
                           OBJ_MINING)) == 0)   // 0x600de0
            return;
        DockQueueEntry entry;                                            // FUN_06f6bbf0
        entry.systemID = spaceEnter->systemID;
        entry.dockTargetID = spaceEnter->launchObjID;
        entry.dockIndex = spaceEnter->launchIndex;
        pub::Player::GetShip(spaceEnter->playerID, entry.shipID);
        entry.finishOnClear = true;
        g_DockingShips.push_back(entry);
        if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
        {
            // The dock hail handler keeps quiet about the ship for 30 s.
            int const handlerType = GCS_HANDLER_DOCK_HAIL;
            void* const anyPhantom = nullptr;                              // DAT_06fbbb98
            static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType))
                ->SuppressHail(&entry.shipID, &anyPhantom, 0x1e);           // FUN_06ee9b70
        }
        // The type 3 launch event (the player state lookup's result is dropped).
        CGcsLaunchEvent event;
        event.m_System = FindSystemInfo(&spaceEnter->systemID);
        FindContentPlayerState(spaceEnter->playerID);                      // FUN_06f49b00
        pub::SpaceObj::TerminalInfo info;
        pub::SpaceObj::GetTerminalInfo(entry.dockTargetID, entry.dockIndex, info);
        event.m_Speaker = entry.dockTargetID;
        event.m_TerminalType = info.value;
        event.m_Listener = entry.shipID;
        event.m_DockIndex = entry.dockIndex;
        g_GcsConversations.QueueConversation(&event);                      // FUN_06ee8d70
    }

    // Case SYSTEM_EXIT of FUN_06f5d560: a player left a system.
    void CSpaceSupport::OnSystemExit(pub::Controller::SystemExitMessage const* systemExit)
    {
        if ((systemExit->systemID & ID_VALUE_MASK) == 0 ||
            !IsContentSystemOccupied(systemExit->systemID))
            EraseAllDockLaunchQueues();
        CSystemInfo* system = FindSystemInfo(&systemExit->systemID);
        if (system == nullptr)
            return;
        // Not null-tested.
        CContentPlayerState* player = FindContentPlayerState(systemExit->playerID);
        if (player->GetShipObject() != nullptr)
        {
            // The docking entry of the ship is finished unless its system is the one the
            // player goes to.
            std::list<DockQueueEntry>::iterator it =
                FindDockingShip(player->GetShipObject()->GetSpaceObjID());
            if (it != g_DockingShips.end() && it->systemID != systemExit->toSystemID)
                FinishDocking(&it);
        }
        system->RemovePlayer(player);                                     // FUN_06f72c30
    }

    // Case SYSTEM_ENTER of FUN_06f5d560: a player entered a system.
    void CSpaceSupport::OnSystemEnter(pub::Controller::SystemEnterMessage const* systemEnter)
    {
        CSystemInfo* system = FindSystemInfo(&systemEnter->systemID);
        if (system != nullptr)
        {
            CContentPlayerState* player = FindContentPlayerState(systemEnter->playerID);
            system->AddPlayer(player);                                    // FUN_06f72a20
            if (player->GetShipObject() != nullptr)
            {
                player->GetShipObject()->ClearScanTarget();
                player->GetShipObject()->ResetHostileState();                  // FUN_06f47850
            }
        }
        // Arriving through an airlock (type & 0x400): the player's ship enters the docking
        // list as launched.
        if (systemEnter->arrivalObjID == 0)
            return;
        unsigned int arrivalType;
        if (pub::SpaceObj::GetType(systemEnter->arrivalObjID, arrivalType) != 0 ||
            (arrivalType & OBJ_AIRLOCK_GATE) == 0)
            return;
        DockQueueEntry entry;
        entry.systemID = systemEnter->systemID;
        entry.dockTargetID = systemEnter->arrivalObjID;
        entry.dockIndex = 0;
        pub::Player::GetShip(systemEnter->playerID, entry.shipID);
        entry.finishOnClear = true;
        g_DockingShips.push_back(entry);                                   // FUN_06f690a0
    }

    // Case TIMER_EXPIRED of FUN_06f5d560.
    void CSpaceSupport::OnTimerExpired(pub::Controller::TimerExpired const* timer)
    {
        // The music timer cancels the player's music; any other timer goes to the faction
        // name queues (FUN_06f513c0) and the message router.
        if (timer->param1 == g_SpaceSupportMusicTimerID)
        {
            pub::Audio::CancelMusic(timer->param2);
            return;
        }
        HandleFactionNameTimer(timer);
        g_MessageRouter->OnTimerExpired(timer);
    }

    // Case OBJECT_DESTROYED of FUN_06f5d560: an object was destroyed.
    void CSpaceSupport::OnObjectDestroyed(ObjectDestroyedMessage* event)
    {
        unsigned int objectID = event->objID;

        // Players whose +0xe8 holds the object clear it.
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
            GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it =
                 players.begin();
             it != players.end(); ++it)
        {
            if (it->second->GetManeuverTargetID() == objectID)                              // FUN_06f48c30
                it->second->SetManeuverTargetID(0);                                    // FUN_06f48c40
        }

        CSystemInfo* system = FindSystemInfo(&event->systemID);
        CContentShipBase* ship = nullptr;
        if (system != nullptr)
            ship = static_cast<CContentShipBase*>(system->FindShip(objectID));
        if (ship != nullptr)
        {
            if (ship->IsInTradeLane())                                          // FUN_06f57710
            {
                unsigned int id120 = 0;
                unsigned int id124 = 0;
                ship->GetTradeLaneRings(&id120, &id124);                            // FUN_06f57720
                system->RemoveTradeLaneShip(&objectID, &id120);               // FUN_06f78dd0
            }

            CContentNpcShip* npcShip = nullptr;
            bool guideKept = false;
            if (ship->IsNpcShip())
                npcShip = static_cast<CContentNpcShip*>(ship);

            if (event->kind == DESTROY_FUSE)
            {
                unsigned int topPlayer = 0;
                unsigned int topAny = 0;
                ship->GetTopDamagers(&topPlayer, &topAny);                    // FUN_06f57500
                if (topPlayer != 0 && topPlayer == topAny)
                {
                    PrepareLoot(system, ship->GetSpaceObjID(), &event->droppedEquip, true);
                }
                else
                {
                    // Only a kill a player earned drops loot.
                    event->droppedEquip.clear();
                }
                // FUN_06f704a0: the TU56 reputation hit.
                ApplyKillReputation(ship, topPlayer != 0 ? &topPlayer : &event->killerID);
                if (npcShip != nullptr)
                    guideKept = PromoteFormationLeader(system, npcShip);
                CContentPlayerState* killer = FindContentPlayerStateByShip(&event->killerID);
                if (killer != nullptr)
                    killer->CountShipTypeKilled(ship->GetShipArchID());            // FUN_06f48fb0
            }

            // An NPC ship's guide loses its ship unless kept.
            if (npcShip != nullptr && !guideKept && npcShip->GetGuide() != nullptr)
                npcShip->GetGuide()->SetShip(nullptr);                             // FUN_06f34ca0
        }

        // A killed object owned by a player -> "music_death" for him.
        if (event->ownerPlayer != 0 && event->kind == DESTROY_FUSE)
        {
            pub::Audio::Tryptich track;
            track.spaceMusic = 0;
            track.dangerMusic = 0;
            track.battleMusic = 0;
            track.overrideMusic = pub::GetNicknameID("music_death");
            track.playOnce = 1;
            float const fade = -1.0f;
            track.fadeBits = BitCast<unsigned int>(fade);
            pub::Audio::SetMusic(event->ownerPlayer, track);
        }

        g_DockLaunchQueues.erase(objectID);
        RemoveContentNpcGateLock(&objectID);                                  // FUN_06f6d220
        unsigned int const allPlayers = 0;                                    // DAT_06fbbb74
        UnregisterContentGateLock(&allPlayers, &objectID);                    // FUN_06f6d5d0
        if (system != nullptr)
        {
            system->RemoveSpaceObj(objectID, true);                           // FUN_06f74310
            system->RemoveMissionObject(objectID);                            // FUN_06f74620
        }
        CancelShipDocking(objectID, 0, false);                                // FUN_06f6e810
        EraseFirstTerminalOf(&g_DockTerminals, objectID);
        EraseFirstTerminalOf(&g_DockTerminalsApplied, objectID);
    }
} // namespace

// FUN_06f616e0 (06f616e0-06f617f2). Per sphere: the offset and its squared length stay on the
// x87 stack (z*z + y*y + x*x; double here); the length is the square times the 0x5f3759df
// estimate refined once (0.5f DAT_06fb605c, 1.5f DAT_06fb6058) from the square stored as
// float. Strictly below the radius is inside; equal, greater or unordered is outside.
bool __cdecl TestExclusionSpheres(Vector const* position,
                                  std::vector<SpacePopExclusionSphere> const* spheres,
                                  bool const* all, bool const* insideFlag)
{
    if (spheres == nullptr)
        return true;

    int inside = 0;
    int outside = 0;
    for (std::vector<SpacePopExclusionSphere>::const_iterator it = spheres->begin();
         it != spheres->end(); ++it)
    {
        double dx = (double)position->x - it->x;
        double dy = (double)position->y - it->y;
        double dz = (double)position->z - it->z;
        double square = dz * dz + dy * dy + dx * dx;
        float storedSquare = (float)square;
        int const bits = 0x5f3759df - (BitCast<int>(storedSquare) >> 1);
        float const guess = BitCast<float>(bits);
        double distance =
            (1.5f - (double)guess * guess * square * 0.5f) * guess * square;
        if (distance < it->radius)
            ++inside;
        else
            ++outside;
    }

    int count = (int)spheres->size();
    if (*all)
        return *insideFlag ? inside == count : outside == count;
    return *insideFlag ? inside > 0 : outside > 0;
}

// FUN_06f5e910 (06f5e910-06f5ea1b).
bool __cdecl BuildBestPathLegs(unsigned int /*Unused*/, CSystemInfo* system, Vector const* from,
                               Vector const* to, std::list<NNPathLeg>* legs, int flags,
                               float const* range, int unused7)
{
    bool const path = BuildNNPath(system, from, to, legs, flags, range, unused7);
    if (path)
        return path;

    legs->clear();

    NNPathLeg leg;
    leg.kind = NN_PATH_LEG_FLIGHT;
    leg.pointA = *from;
    leg.pointB = *to;
    leg.objectA = 0;
    leg.objectB = 0;
    legs->push_back(leg);
    return path;
}

IDLL* CreateSpaceSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CSpaceSupport(controllerID);
}
