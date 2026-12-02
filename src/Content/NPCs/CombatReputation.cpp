// Implementation of the combat reputation reactions declared in CombatReputation.h.
//
// Retail: Content.dll, TU56 (06f6fd90-06f70dd0).

#include "NPCs/CombatReputation.h"
#include "Core/ContentStaticIds.h"     // TU56's 16 static-init thunks 06f6fd90-06f6ff70
#include "NPCs/ShipBase.h"         // CContentShipBase (m_FormationID, HasField120, Slot08)
#include "Core/ContentInternal.h"      // g_SpaceSupportControllerID (DAT_06fd1c74)
#include "Core/ContentPlayerState.h"   // FindContentPlayerStateByShip (FUN_06f49bc0), ...
#include "NPCs/FactionProps.h"         // ApplyFactionReputationChange (FUN_06f50c50), GetFactionEventRate
#include "NPCs/NpcBase.h"              // CContentSpaceObj, SpaceObjAttacker (TU20)
#include "NPCs/NpcShip.h"              // CContentNpcShip::m_CreationKind (+0x1b4)
#include "SpaceSupport/SpacePop.h"           // g_SpacePopAttackClamp (DAT_06fd1c78)
#include "SpaceSupport/SpacePaths.h"           // FastLength (the 0x5f3759df length)
#include "Universe/SystemInfo.h"           // CSystemInfo (TU58), GetSystemInfos, FindSystemInfo
#include "Common/INIReader.h"           // Vector
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/GameObjectEvents.h"    // SubObjDamageEvent

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <vector>

namespace
{
    // One entry of the heartbeat's scan table (0xe4 bytes in retail): one object found
    // around a player. +0x20..+0x5f of the retail entry are never referenced and are not kept.
    struct NpcReputationScanEntry
    {
        unsigned char valid;          // +0x00 (ctor 1)
        unsigned int spaceObjID;       // +0x04 (ctor 0)
        Vector position;               // +0x08 pub::SpaceObj::GetLocation (not initialised)
        unsigned int type;             // +0x14 (ctor 0) pub::SpaceObj::GetType
        unsigned int affiliation;      // +0x18 (ctor -1)
        int reputation;                // +0x1c (ctor -1)
        unsigned char player;         // +0x60 (ctor 0) the ship of a player of the system
        float attitudes[32];           // +0x64 (ctor 0) towards the entry of the same index

        // FUN_06f70530 (a _initterm entry).
        NpcReputationScanEntry()
            : valid(1)
            , spaceObjID(0)
            , type(0)
            , affiliation(NO_AFFILIATION)
            , reputation(-1)
            , player(0)
        {
            for (int index = 0; index < 32; ++index)
                attitudes[index] = 0.0f;
        }
    };

    // DAT_06fd1d58: 32 entries, filled per player by FUN_06f70580.
    NpcReputationScanEntry g_NpcReputationScan[32];

    // DAT_06fd1d50: the attitude FUN_06f70580 sets, copied from DAT_06fbbd7c by the _initterm
    // entry LAB_06f70570.
    float g_NpcAllyHostileAttitude = -0.6f;

    // Message 0x1005 sent to controller 0 by FUN_06f6ff90.
    struct DamageReputationMsg
    {
        unsigned int provoked;        // +0x00 1 at hostility 50 / damage causes 5 and 6, 0 at 25
        unsigned int attackerID;       // +0x04 the event's InflictorId
        unsigned int victimID;         // +0x08 the event's ObjId (or its solar parent)
        unsigned int systemID;         // +0x0c the system's +0x48
    };

    // Message 0x1003 sent to the SpaceSupport controller by FUN_06f70580.
    struct NpcHostilityMsg
    {
        unsigned int objectID;         // +0x00 the object whose attitude changed
        unsigned int otherID;          // +0x04
        unsigned int systemID;         // +0x08
    };

    void SendDamageReputation(unsigned int provoked, SubObjDamageEvent const& event,
                              CSystemInfo const* system)
    {
        DamageReputationMsg msg;
        msg.provoked = provoked;
        msg.attackerID = event.inflictorID;
        msg.victimID = event.objID;
        msg.systemID = system->m_SystemID;
        unsigned int const controller = 0;
        pub::Controller::_SendMessage(controller, pub::Controller::Message::DAMAGE_REPUTATION, &msg);
    }

    // Inlined twice in FUN_06f70580; x87 sum order (dz*dz + dy*dy) + dx*dx.
    double ScanDistance(Vector const& from, Vector const& to)
    {
        double const dx = (double)from.x - to.x;
        double const dy = (double)from.y - to.y;
        double const dz = (double)from.z - to.z;
        return FastLength((dz * dz + dy * dy) + dx * dx);
    }
}

// FUN_06f6ff90.
void __cdecl HandleDamageReputation(SubObjDamageEvent const* inEvent)
{
    SubObjDamageEvent event = *inEvent;

    // Causes Gun..Mine only.
    DamageCause const cause = event.cause;
    bool causeFlag = false;
    if (cause == DamageCause::GUN)
        causeFlag = true;
    if (cause == DamageCause::GUIDED_HIT)
        causeFlag = true;
    if (cause == DamageCause::EXPLOSION)
        causeFlag = true;
    if (cause == DamageCause::MISSILE_TORPEDO)
        causeFlag = true;
    if (cause == DamageCause::CRUISE_DISRUPTER)
        causeFlag = true;
    if (cause != DamageCause::MINE && !causeFlag)
        return;

    // The attacker is a player's ship and not the victim itself.
    if (FindContentPlayerStateByShip(&event.inflictorID) == nullptr)
        return;
    if (event.inflictorID == event.objID)
        return;

    // A solar part stands for its parent.
    unsigned int parent = 0;
    if (pub::SpaceObj::GetSolarParent(event.objID, parent) == 0)
        event.objID = parent;
    unsigned int victimType = 0;
    if (event.objID != 0)
    {
        pub::SpaceObj::GetType(event.objID, victimType);
        if ((victimType & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_DESTROYABLE_DEPOT |
                           OBJ_WEAPONS_PLATFORM | OBJ_STATION | OBJ_SATELLITE)) == 0)   // 0x7fb110
            return;
    }

    int attackerRep = -1;
    pub::SpaceObj::GetRep(event.inflictorID, attackerRep);
    unsigned int attackerAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(attackerRep, attackerAffiliation);
    int victimRep = -1;
    pub::SpaceObj::GetRep(event.objID, victimRep);
    unsigned int victimAffiliation = NO_AFFILIATION;
    pub::Reputation::GetAffiliation(victimRep, victimAffiliation);

    // A destroyable depot's cargo pod at no health: -0.1 with empathy (x87: unordered skips).
    if (victimType == OBJ_DESTROYABLE_DEPOT && event.relativeHealth <= 0.0f && event.equipType == EQUIP_TYPE_CARGO_POD)
        ApplyFactionReputationChange(attackerRep, -0.1f, victimAffiliation, true);

    if (attackerRep == -1)
        return;
    if (victimRep == -1)
        return;
    if (attackerAffiliation == NO_AFFILIATION && victimAffiliation == NO_AFFILIATION)
        return;

    // Both attitudes above -0.6, the victim's below 1.0 (x87: unordered goes on at the 1.0
    // test).
    float attackerAttitude = 0.0f;
    pub::Reputation::GetAttitude(attackerRep, victimRep, attackerAttitude);
    float victimAttitude = 0.0f;
    pub::Reputation::GetAttitude(victimRep, attackerRep, victimAttitude);
    if (attackerAttitude <= -0.6f)
        return;
    if (victimAttitude <= -0.6f)
        return;
    if (victimAttitude >= 1.0f)
        return;

    // The system is not null-tested (as retail).
    double now = 0.0;
    pub::GetRwTime(now);
    CSystemInfo* system = FindSystemInfo(&event.systemID);
    CContentSpaceObj* attackerShip = system->FindShipOrSolar(event.inflictorID);
    if (attackerShip == nullptr)
        return;

    // In single player nothing while the player runs a mission and its ship is in combat.
    if (pub::SinglePlayer())
    {
        CContentPlayerState* first = GetFirstContentPlayerState();
        if (first != nullptr && first->GetLiveMission() != 0 && first->m_ShipObject != nullptr
            && first->m_ShipObject->IsInCombat())
        {
            return;
        }
    }

    // The attacker ship's slot for this victim.
    SpaceObjAttacker* slot = nullptr;
    if (!attackerShip->FindOrAllocAttacker(event.objID, &slot))
        return;

    // Missiles and cruise disruptors provoke at once.
    if (cause == DamageCause::MISSILE_TORPEDO || cause == DamageCause::CRUISE_DISRUPTER)
    {
        SendDamageReputation(1, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, -1.0f);
        return;
    }

    // A new victim restarts the slot.
    double elapsed = now - slot->lastTime;
    slot->lastTime = (float)now;
    if (slot->victimID != event.objID)
    {
        slot->victimID = event.objID;
        slot->firstTime = (float)now;
        slot->hostilityTime = (float)now;
        elapsed = 0.0;
    }
    if (elapsed > 1.0)
        slot->hostilityTime = (float)now;

    // +10 at most once a second, plus 50 times the relative damage.
    if (now - slot->hostilityTime > 1.0)
    {
        slot->hostilityTime = (float)now;
        slot->hostility += 10.0f;
    }
    slot->hostility =
        (float)((double)event.relativeDamage * 50.0 + slot->hostility);

    // 50 provokes the victim and its formation (x87: unordered goes to the 25 test).
    if (slot->hostility >= 50.0f && slot->provoked == 0)
    {
        slot->provoked = 1;
        SendDamageReputation(1, event, system);
        pub::Reputation::SetAttitude(victimRep, attackerRep, -1.0f);
        CContentSpaceObj* victim = system->FindSpaceObj(event.objID);
        if (victim == nullptr)
            return;
        unsigned int const group = static_cast<CContentShipBase*>(victim)->m_FormationID;
        if (group == 0xffffffff)
            return;
        for (std::list<CContentSpaceObj*>::iterator it = system->m_SpaceObjs.begin();
             it != system->m_SpaceObjs.end(); ++it)
        {
            if (static_cast<CContentShipBase*>(*it)->m_FormationID != group)
                continue;
            int memberRep = -1;
            pub::SpaceObj::GetRep((*it)->m_SpaceObjID, memberRep);
            pub::Reputation::SetAttitude(memberRep, attackerRep, -1.0f);
        }
        return;
    }

    // Above 25 warns once.
    if (!(slot->hostility > 25.0f))
        return;
    if (slot->warned != 0)
        return;
    slot->warned = 1;
    SendDamageReputation(0, event, system);
}

// FUN_06f70490.
void __cdecl OnDamageReputation(SubObjDamageEvent const* event)
{
    HandleDamageReputation(event);
}

// FUN_06f704a0.
void __cdecl ApplyKillReputation(CContentSpaceObj const* ship, unsigned int const* killerID)
{
    // The random-population attack clamp.
    if (g_SpacePopAttackClamp == 1)
        return;
    CContentPlayerState* killer = FindContentPlayerStateByShip(killerID);
    if (killer == nullptr)
        return;
    // Retail passes uninitialised slots; both calls always write them.
    int shipRep;
    pub::SpaceObj::GetRep(ship->m_SpaceObjID, shipRep);
    unsigned int affiliation;
    pub::Reputation::GetAffiliation(shipRep, affiliation);
    // Event 0. x87: unordered does not return.
    float const rate = GetFactionEventRate(affiliation, 0);
    if (rate == 0.0f)
        return;
    // With empathy.
    ApplyFactionReputationChange(killer->GetReputation(), rate, affiliation, true);
}

// FUN_06f70580.
void __cdecl UpdateNpcReputations(float /*Unused*/)
{
    bool const multiplayer = !pub::SinglePlayer();
    unsigned int found[32];
    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
         systemIt != systems->end(); ++systemIt)
    {
        CSystemInfo* system = &systemIt->second;
        std::vector<CContentPlayerState*>* players = system->GetPlayers();
        if (players->empty())
            continue;
        // Once per system.
        unsigned int count = 0;
        for (std::vector<CContentPlayerState*>::iterator playerIt = players->begin();
             playerIt != players->end(); ++playerIt)
        {
            CContentPlayerShip* playerShip = (*playerIt)->m_ShipObject;
            if (playerShip == nullptr)
                continue;

            // Up to 32 objects (type mask 0x7f31e0) within 5000.
            Vector position;
            playerShip->GetPosition(&position);
            unsigned int const systemID = system->m_SystemID;
            pub::System::ScanObjects(systemID, found, 0x20, position, 5000.0f,
                                     OBJ_SHIP_MASK | OBJ_DESTROYABLE_DEPOT | OBJ_WEAPONS_PLATFORM | OBJ_STATION |
                                     OBJ_TRADELANE_RING | OBJ_JUMP_GATE | OBJ_DOCKING_RING, count);   // 0x7f31e0
            std::vector<unsigned int>* missionObjects = system->GetMissionObjects();

            // Fill the table.
            for (unsigned int index = 0; index < count; ++index)
            {
                NpcReputationScanEntry& entry = g_NpcReputationScan[index];
                entry.type = 0;
                entry.affiliation = NO_AFFILIATION;
                entry.reputation = -1;
                entry.valid = 1;
                entry.player = 0;
                for (int slot = 0; slot < 32; ++slot)
                    entry.attitudes[slot] = 0.0f;
                entry.spaceObjID = found[index];
                for (std::vector<CContentPlayerState*>::iterator it = players->begin();
                     it != players->end(); ++it)
                {
                    CContentPlayerShip* ship = (*it)->m_ShipObject;
                    if (ship != nullptr && ship->m_SpaceObjID == entry.spaceObjID)
                        entry.player = 1;
                }
                if (entry.spaceObjID == 0)
                    continue;

                // NPC ships in creation kinds 0 / 1 (single player) or in a trade lane are left
                // out.
                bool excluded = false;
                CContentSpaceObj* object = system->FindSpaceObj(entry.spaceObjID);
                if (object != nullptr)
                {
                    CContentNpcShip* npc = static_cast<CContentNpcShip*>(object);
                    if (!multiplayer && (npc->m_CreationKind == 0 || npc->m_CreationKind == 1))
                        excluded = true;
                    if (npc->IsInTradeLane())
                        excluded = true;
                }
                // In single player the mission objects too.
                if (!multiplayer
                    && std::find(missionObjects->begin(), missionObjects->end(), found[index])
                           != missionObjects->end())
                {
                    entry.valid = 0;
                    continue;
                }
                if (excluded)
                {
                    entry.valid = 0;
                    continue;
                }

                // Place, type, reputation (a solar's first), affiliation.
                Matrix orientation;
                int const locationResult =
                    pub::SpaceObj::GetLocation(entry.spaceObjID, entry.position, orientation);
                entry.type = 0;
                pub::SpaceObj::GetType(entry.spaceObjID, entry.type);
                int repResult = 0;
                if ((entry.type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                {
                    repResult = pub::SpaceObj::GetSolarRep(entry.spaceObjID, entry.reputation);
                    if (repResult != 0)
                        repResult = pub::SpaceObj::GetRep(entry.spaceObjID, entry.reputation);
                }
                else
                {
                    repResult = pub::SpaceObj::GetRep(entry.spaceObjID, entry.reputation);
                }
                int const affiliationResult =
                    pub::Reputation::GetAffiliation(entry.reputation, entry.affiliation);
                if (locationResult != 0 || repResult != 0 || affiliationResult != 0)
                {
                    entry.spaceObjID = 0;
                    entry.valid = 0;
                }
            }

            // Every valid entry's attitude towards every other one.
            for (unsigned int a = 0; a < count; ++a)
            {
                NpcReputationScanEntry& entryA = g_NpcReputationScan[a];
                if (entryA.valid == 0 || entryA.spaceObjID == 0)
                    continue;
                for (unsigned int b = 0; b < count; ++b)
                {
                    NpcReputationScanEntry& entryB = g_NpcReputationScan[b];
                    if (entryB.valid == 0 || entryB.spaceObjID == 0)
                        continue;
                    if (a == b)
                        entryA.attitudes[b] = 0.0f;
                    else
                        pub::Reputation::GetAttitude(entryA.reputation, entryB.reputation,
                                                     entryA.attitudes[b]);
                }
            }

            // A, liking B within 5000, turns hostile when B (or C) is hostile to C (or B) within
            // 5000 of B. The attitude tests below keep x87 unordered behaviour.
            for (unsigned int a = 0; a < count; ++a)
            {
                NpcReputationScanEntry& entryA = g_NpcReputationScan[a];
                if (entryA.valid == 0 || entryA.spaceObjID == 0
                    || entryA.affiliation == NO_AFFILIATION)
                {
                    continue;
                }
                for (unsigned int b = 0; b < count; ++b)
                {
                    if (a == b)
                        continue;
                    NpcReputationScanEntry& entryB = g_NpcReputationScan[b];
                    if (entryB.valid == 0 || entryB.spaceObjID == 0)
                        continue;
                    if (ScanDistance(entryA.position, entryB.position) > 5000.0)
                        continue;
                    float const attitudeAB = entryA.attitudes[b];
                    if (attitudeAB < 0.6f)
                        continue;
                    for (unsigned int c = 0; c < count; ++c)
                    {
                        if (b == c)
                            continue;
                        NpcReputationScanEntry& entryC = g_NpcReputationScan[c];
                        if (entryC.valid == 0 || entryC.spaceObjID == 0)
                            continue;
                        if (entryB.player != 0 && entryC.player != 0)
                            continue;
                        if (entryB.affiliation == NO_AFFILIATION && entryC.affiliation == NO_AFFILIATION)
                            continue;
                        if ((entryA.type & OBJ_TRADELANE_RING) != 0)
                        {
                            if ((entryB.type & OBJ_TRADELANE_RING) != 0)
                                continue;
                            if ((entryC.type & OBJ_TRADELANE_RING) != 0)
                                continue;
                        }
                        if (ScanDistance(entryB.position, entryC.position) > 5000.0)
                            continue;
                        float const attitudeAC = entryA.attitudes[c];
                        if (attitudeAC < -0.6f)
                            continue;
                        // C hostile to B (B to C when C has no affiliation).
                        float const attitudeBC = entryB.attitudes[c];
                        float const attitudeCB = entryC.attitudes[b];
                        bool const hostileCB = attitudeCB <= -0.6f;
                        if (entryC.affiliation == NO_AFFILIATION)
                        {
                            if (!(attitudeBC <= -0.6f))
                                continue;
                        }
                        else if (!hostileCB)
                        {
                            continue;
                        }
                        bool const likesB = attitudeAB >= 0.6f;
                        bool const likesC = attitudeAC >= 0.6f;

                        NpcHostilityMsg msg;
                        if (entryB.affiliation == NO_AFFILIATION)
                        {
                            if (!likesC)
                                continue;
                            float bReputation = 0.0f;
                            pub::Reputation::GetReputation(entryB.reputation, entryC.affiliation,
                                                           bReputation);
                            // Retail compares against 0.01 doubled (x87).
                            double const gap =
                                std::fabs((double)bReputation - attitudeCB);
                            bool const matches = 0.01 + 0.01 > gap;
                            if (matches)
                            {
                                if (attitudeAC >= 1.0f)
                                    continue;
                                pub::Reputation::SetAttitude(entryA.reputation, entryC.reputation,
                                                             g_NpcAllyHostileAttitude);
                                msg.objectID = entryA.spaceObjID;
                                msg.otherID = entryB.spaceObjID;
                            }
                            else
                            {
                                if (attitudeAB >= 1.0f)
                                    continue;
                                pub::Reputation::SetAttitude(entryA.reputation, entryB.reputation,
                                                             g_NpcAllyHostileAttitude);
                                msg.objectID = entryA.spaceObjID;
                                msg.otherID = entryC.spaceObjID;
                            }
                        }
                        else if (likesB)
                        {
                            if (likesC)
                                continue;
                            if (attitudeAC >= 1.0f)
                                continue;
                            if (!(attitudeAC <= -0.6f))
                                continue;
                            pub::Reputation::SetAttitude(entryA.reputation, entryC.reputation,
                                                         g_NpcAllyHostileAttitude);
                            msg.objectID = entryA.spaceObjID;
                            msg.otherID = entryB.spaceObjID;
                        }
                        else
                        {
                            if (attitudeAB >= 1.0f)
                                continue;
                            if (!(attitudeAB <= -0.6f))
                                continue;
                            pub::Reputation::SetAttitude(entryA.reputation, entryB.reputation,
                                                         g_NpcAllyHostileAttitude);
                            msg.objectID = entryA.spaceObjID;
                            msg.otherID = entryB.spaceObjID;
                        }
                        msg.systemID = system->m_SystemID;
                        pub::Controller::_SendMessage(g_SpaceSupportControllerID,
                                                      pub::Controller::Message::NPC_TURNED_HOSTILE, &msg);
                    }
                }
            }
        }
    }
}

// FUN_06f70480.
void __cdecl OnHeartbeatReputation(float heartbeatPeriod)
{
    UpdateNpcReputations(heartbeatPeriod);
}
