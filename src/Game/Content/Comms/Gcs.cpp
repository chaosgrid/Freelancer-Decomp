// Implementation of the GCS events, conversation manager, handler set and admission tables
// declared in Gcs.h. The voice line names and the line classes are in GcsLines.cpp, the
// conversations in GcsConversations.cpp.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30).

// The std::map / std::list / std::vector instantiations retail emits for these members
// (map find FUN_06eeca70 / FUN_06f7b0f0, insert
// FUN_06f931c0 / FUN_06f21210 / FUN_06f7c9e0, operator[] FUN_06eec550 / FUN_06eec720,
// erase FUN_06f20e00 / FUN_06eecae0 / FUN_06eecec0, list erase FUN_06ecfe80, list insert
// FUN_06f1e440, vector insert FUN_06eedcc0 / FUN_06eee010 / FUN_06eee050, ctors
// FUN_06eec4e0 / FUN_06eec680 / FUN_06eec860) are the std containers of Gcs.h.

#include "Gcs.h"
#include "GcsInternal.h"     // the conversation classes QueueConversation builds

#include "Bases/BaseDB.h"             // FindContentBaseInfo (FUN_06eac0c0)
#include "NPCs/ContentShipBase.h"       // CContentShipBase
#include "Core/ContentInternal.h"    // g_ContentNextUniqueID, g_SpaceSupportControllerID, game time
#include "Core/ContentPlayerState.h" // FindContentPlayerStateByShip (FUN_06f49bc0)
#include "SpaceSupport/DockQueues.h"         // CollectFormationMembers (FUN_06f66220)
#include "Core/StaticIDs.h"   // TU25's 16 static ids (06ed5a70-06ed5c50)
#include "Core/RandomIndex.h"
#include "NPCs/ContentNpcShip.h"            // CContentNpcShip
#include "RandomMissions/RandomMissionOffer.h" // CRmConversationBase (FUN_06ee9140's argument)
#include "Universe/SystemInfo.h"         // FindSystemInfo (FUN_06f75f30), CSystemInfo
#include "Server/Pub.h"
#include "Server/Controller.h"   // pub::SetTimer, pub::Controller
#include "Server/GameObjectEvents.h" // the records of controller messages 0x0d, 0x38, 0x39

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

// TU25's static initializers run in this order after the 16 ids of StaticIDs.h
// (06ed5a70-06ed5c50); the atexit destructors run in reverse.
// Helpers local to this file.
namespace
{
    // 06ed5c70: DAT_06fcf158, recent comms per category (ctor FUN_06eec6b0, atexit 06ed5ca0:
    // guard bit 1 of DAT_06fcf154, _Tidy with the node lists destroyed).
    std::map<int, std::list<GcsRecentComm>> g_GcsRecentComms;
    // 06ed5d90: DAT_06fcf140, minimum interval per category (ctor FUN_06eec860, atexit
    // 06ed5dc0: guard bit 1 of DAT_06fcf13c, _Tidy FUN_06ed5de0).
    std::map<int, float> g_GcsCategoryIntervals;
    // 06ed5ea0: DAT_06fcf128, chance per category (ctor FUN_06eec860, atexit 06ed5ed0: bit 1
    // of DAT_06fcf124, FUN_06ed5de0).
    std::map<int, float> g_GcsCategoryChances;
    // 06ed5ef0: DAT_06fcf110, categories open to non-SpacePop listeners (ctor FUN_06eec860,
    // atexit 06ed5f20: bit 2 of DAT_06fcf124, _Tidy FUN_06ed5f40).
    std::map<int, bool> g_GcsListenerCategories;
    // 06ed6000: DAT_06fcf0fc, the same for speakers (ctor FUN_06eec860, atexit 06ed6030: bit 1
    // of DAT_06fcf0f8, FUN_06ed5f40).
    std::map<int, bool> g_GcsSpeakerCategories;

    // 06ed6050: the recent-hail timer id, DAT_06fce76c++.
    unsigned int const GCS_DOCK_HAIL_TIMER_ID = g_ContentNextUniqueID++;

    // 06ed6070: DAT_06fcf0e0 (ctor FUN_06eec860, atexit FUN_06ed60a0 frees the nodes only;
    // the handlers belong to g_GcsHandlers).
    std::map<int, CGcsHandler*> g_GcsHandlerMap;

    // DAT_06fce360 (.data bytes 00 00 00 00 00 00 28 40): 12.0; FUN_06eeba30 sets it.
    double g_GcsDefaultInterval = 12.0;
} // namespace

// TU53's static initializers (they run after TU25's in retail).
// 06f5c980: FUN_06ee8a70 + atexit 06f5c9a0 (FUN_06ee8af0).
CGcsConversationManager g_GcsConversations;
CGcsConversationManager* g_GcsConversationManager = nullptr;
// 06f5c9c0: FUN_06f5ca00 + atexit 06f5c9e0 (FUN_06ee9690).
CGcsHandlerSet g_GcsHandlers;

// =======================================================================================
// Events
// =======================================================================================

int CGcsDockHailEvent::GetType() const
{
    // LAB_06ee9e10.
    return GCS_EVENT_DOCK_HAIL;
}

int CGcsDockGrantedEvent::GetType() const
{
    // LAB_06ee9660 (ICF-shared).
    return GCS_EVENT_DOCK_GRANTED;
}

int CGcsLaunchEvent::GetType() const
{
    // LAB_06f5e540.
    return GCS_EVENT_LAUNCH;
}

int CGcsPlayerObjectEvent::GetType() const
{
    // LAB_06ee99a0.
    return GCS_EVENT_PLAYER_HAIL;
}

int CGcsCombatEvent::GetType() const
{
    // FUN_06eea860 (ICF-shared, slot 0 of 06fb74c4..06fb74d4).
    return m_Type;
}

int CGcsScanEvent::GetType() const
{
    // FUN_06f33f80 (ICF-shared, slot 0 of 06fb857c).
    return m_Type;
}

int CGcsFidgetEvent::GetType() const
{
    // LAB_06eea870.
    return GCS_EVENT_FIDGET;
}

// =======================================================================================
// Conversation manager
// =======================================================================================

CGcsConversationManagerInstance::CGcsConversationManagerInstance()
{
    // Inlined at 06ee8a8b: DAT_06fcf1b0 = the derived this.
    g_GcsConversationManager = static_cast<CGcsConversationManager*>(this);
}

CGcsConversationManagerInstance::~CGcsConversationManagerInstance()
{
    // FUN_06eec4d0 (inlined at 06ee8bbe).
    g_GcsConversationManager = nullptr;
}

CGcsConversationManager::CGcsConversationManager()
{
    // FUN_06ee8a70: base first, then the members (in-class initialisers).
}

CGcsConversationManager::~CGcsConversationManager()
{
    // FUN_06ee8af0.
    std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
    while (it != m_Conversations.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Conversations.erase(it);
    }
    // Then m_DelayedMessages, Conversations and the base (clears DAT_06fcf1b0), in that order.
}

void CGcsConversationManager::QueueMessage(unsigned int const* a, unsigned int const* b,
                                           unsigned int const* c, unsigned int const* d,
                                           float const* delay)
{
    // LAB_06ee91b0.
    GcsDelayedMessage entry;
    entry.systemID = *a;
    entry.speaker = *b;
    entry.listener = *c;
    entry.lastTextID = *d;
    entry.elapsed = 0.0f;
    entry.delay = *delay;
    m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry);
}

bool CGcsConversationManager::Add(CRmConversationBase* conversation)
{
    // FUN_06ee9140. The clone is not null-tested.
    if (!m_Enabled)
        return false;
    CRmConversationBase* const clone = conversation->Clone();
    if (!clone->IsValid())
    {
        delete clone;
        return false;
    }
    clone->Start();
    m_Conversations.push_back(clone);
    return true;
}

void CGcsConversationManager::OnMessage(pub::Controller::CommCompleteMessage const* done)
{
    // FUN_06ee8bd0.
    if (!m_Enabled)
        return;
    for (std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
         it != m_Conversations.end(); ++it)
    {
        if (!(*it)->OnMessage(done))
            continue;
        if ((*it)->IsFinished())
        {
            if (*it != nullptr)
                delete *it;
            m_Conversations.erase(it);
        }
        return;
    }
}

void CGcsConversationManager::Update(float deltaTime)
{
    // FUN_06ee8c50.
    if (pub::SinglePlayer())
        return;

    std::vector<pub::Controller::CommCompleteMessage> due;
    std::vector<GcsDelayedMessage>::iterator it = m_DelayedMessages.begin();
    while (it != m_DelayedMessages.end())
    {
        // Retail compares the unrounded double sum, not the stored float.
        double const sum = (double)deltaTime + (double)it->elapsed;
        it->elapsed = (float)sum;
        if (sum < (double)it->delay)
        {
            ++it;
            continue;
        }
        // Retail leaves the result unwritten; the port zeroes it.
        pub::Controller::CommCompleteMessage message;
        message.listenerID = it->listener;
        message.systemID = it->systemID;
        message.speakerID = it->speaker;
        message.lastTextID = it->lastTextID;
        message.result = 0;
        due.insert(due.end(), 1, message);
        it = m_DelayedMessages.erase(it);
    }

    for (std::vector<pub::Controller::CommCompleteMessage>::iterator send = due.begin();
         send != due.end(); ++send)
        pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMM_COMPLETE,
                                      &*send);
}

float CGcsConversationManager::QueueConversation(CGcsEvent const* event)
{
    // FUN_06ee8d70. The result is 0.0f (DAT_06fb444c) whenever no conversation is queued.
    if (!m_Enabled)
        return 0.0f;

    int const type = event->GetType();
    CGcsConversation* conversation = nullptr;
    switch (type)
    {
    case GCS_EVENT_DOCK_HAIL:
    case GCS_EVENT_DOCK_GRANTED:
    case GCS_EVENT_LAUNCH:
    {
        // Type 2 records both objects, types 1 and 3 the speaker only.
        CGcsObjectEvent const* objectEvent = static_cast<CGcsObjectEvent const*>(event);
        if (!IsGcsCommAllowed(type, objectEvent->m_System, objectEvent->m_Speaker,
                              objectEvent->m_Listener))
            return 0.0f;
        RecordGcsComm(type, objectEvent->m_System, objectEvent->m_Speaker,
                      type == GCS_EVENT_DOCK_GRANTED ? objectEvent->m_Listener : 0);
        if (type == GCS_EVENT_LAUNCH)
        {
            conversation =
                new CGcsLaunchConversation(static_cast<CGcsLaunchEvent const*>(event));
        }
        else if (type == GCS_EVENT_DOCK_GRANTED)
        {
            conversation =
                new CGcsDockConversation(static_cast<CGcsDockGrantedEvent const*>(event));
        }
        else
        {
            conversation = new CGcsDockHailConversation(objectEvent);
        }
        break;
    }
    case GCS_EVENT_PLAYER_HAIL:
        // No admission test.
        conversation = new CGcsPlayerHailConversation(
            static_cast<CGcsPlayerObjectEvent const*>(event));
        break;
    case GCS_EVENT_DAMAGED:
    case GCS_EVENT_KILLED:
    case GCS_EVENT_IN_SIGHTS:
    case GCS_EVENT_ENGAGE:
    case GCS_EVENT_COMBAT_OVER:
    case GCS_EVENT_NO_ENGAGE:
    case GCS_EVENT_HELP:
    case GCS_EVENT_DRIFT:
    case GCS_EVENT_FLEE:
    case GCS_EVENT_FRIENDLY_FIRE:
    case GCS_EVENT_LEADER_CHANGED:
        // No admission test here (CGcsCombatHandler tests and records before queueing).
        conversation =
            new CGcsCombatConversation(static_cast<CGcsCombatEvent const*>(event));
        break;
    case GCS_EVENT_SCAN_ANNOUNCE:
    case GCS_EVENT_SCAN_NOTHING_FOUND:
    case GCS_EVENT_SCAN_CONTRABAND:
    case GCS_EVENT_SCAN_JETTISONED:
    case GCS_EVENT_SCAN_RESPONSE:
    case GCS_EVENT_SCAN_HOSTILE:
    case GCS_EVENT_SCAN_UNUSED_17:
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        conversation = new CGcsScanConversation(static_cast<CGcsScanEvent const*>(event));
        break;
    case GCS_EVENT_FIDGET:
        conversation = new CGcsFidgetConversation(static_cast<CGcsFidgetEvent const*>(event));
        break;
    default:
        // Type 4 and anything outside 1..0x19.
        return 0.0f;
    }

    if (!conversation->IsValid())
    {
        delete conversation;
        return 0.0f;
    }
    conversation->Start();
    m_Conversations.push_back(conversation);
    if (type == GCS_EVENT_KILLED)
    {
        // The first line's duration (slot +0x10) is the result instead of 1.0.
        return m_Conversations.back()->GetLines().front()->GetDuration();
    }
    return 1.0f;
}

// =======================================================================================
// Handlers
// =======================================================================================

CGcsHandler* __cdecl GetGcsHandler(int const* type)
{
    // FUN_06ee93f0: find, else create and insert. Retail reads the value back through a
    // second insert of {*Type, 0}, which returns the existing node.
    switch (*type)
    {
    case GCS_HANDLER_DOCK_HAIL:
    case GCS_HANDLER_COMBAT:
    case GCS_HANDLER_FIDGET:
        break;
    default:
        return nullptr;
    }

    std::map<int, CGcsHandler*>::iterator it = g_GcsHandlerMap.find(*type);
    if (it != g_GcsHandlerMap.end())
        return it->second;

    CGcsHandler* handler = nullptr;
    if (*type == GCS_HANDLER_FIDGET)
        handler = new CGcsFidgetHandler();
    else if (*type == GCS_HANDLER_COMBAT)
        handler = new CGcsCombatHandler();
    else
        handler = new CGcsDockHailHandler();
    g_GcsHandlerMap.insert(std::make_pair(*type, static_cast<CGcsHandler*>(nullptr)))
        .first->second = handler;
    return handler;
}

CGcsHandlerSet::~CGcsHandlerSet()
{
    // FUN_06ee9690.
    while (!m_Handlers.empty())
    {
        if (m_Handlers.front() != nullptr)
            delete m_Handlers.front();
        m_Handlers.erase(m_Handlers.begin());
    }
}

void CGcsHandlerSet::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    // FUN_06ee9900.
    if (messageID != pub::Controller::Message::HAIL)
    {
        for (std::vector<CGcsHandler*>::iterator it = m_Handlers.begin(); it != m_Handlers.end();
             ++it)
        {
            (*it)->HandleMessage(messageID, parms);
        }
        return;
    }

    pub::Controller::HailMessage const* hail =
        static_cast<pub::Controller::HailMessage const*>(parms);
    CGcsPlayerObjectEvent event;
    event.m_System = FindSystemInfo(&hail->systemID);
    event.m_Player = FindContentPlayerStateByShip(&hail->shipID);
    // Retail calls FindSpaceObj on the record without a test (06ee996b); the system id comes
    // from the client, so the port drops a hail for a system without a record.
    if (event.m_System == nullptr)
        return;
    event.m_Object = event.m_System->FindSpaceObj(hail->targetID);
    if (event.m_Player != nullptr && event.m_Object != nullptr)
        g_GcsConversations.QueueConversation(&event);
}

void CGcsHandlerSet::AddHandler(int const* type)
{
    // FUN_06ee9740.
    CGcsHandler* const handler = GetGcsHandler(type);
    m_Handlers.insert(m_Handlers.end(), 1, handler);
}

// ---------------------------------------------------------------------------------------
// Dock hail handler
// ---------------------------------------------------------------------------------------

CGcsDockHailHandler::~CGcsDockHailHandler()
{
    // FUN_06ee9aa0: OnSystemUnloaded(&DAT_06fb6210 (0)).
    unsigned int const allSystems = 0;
    OnSystemUnloaded(&allSystems);
}

int CGcsDockHailHandler::GetType() const
{
    // LAB_06ea1450.
    return GCS_HANDLER_DOCK_HAIL;
}

void CGcsDockHailHandler::SuppressHail(unsigned int const* ship, void* const* phantom,
                                       int delay)
{
    // FUN_06ee9b70.
    m_RecentHails.push_back(std::make_pair(*phantom, *ship));
    pub::Controller::TimerExpired timer;
    timer.param1 = GCS_DOCK_HAIL_TIMER_ID;
    timer.param2 = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, (float)delay);
}

void CGcsDockHailHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    // LAB_06ee9c10.
    switch (messageID)
    {
    case Message::TIMER_EXPIRED:
    {
        // Our timer drops the oldest recent hail (not the entry its param2 points to).
        pub::Controller::TimerExpired const* timer =
            static_cast<pub::Controller::TimerExpired const*>(parms);
        if (timer->param1 == GCS_DOCK_HAIL_TIMER_ID)
            m_RecentHails.erase(m_RecentHails.begin());
        return;
    }
    case Message::SYSTEM_LOADED:
        OnSystemLoaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::SYSTEM_UNLOADED:
        OnSystemUnloaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::PHANTOM_ENTER:
        break;
    default:
        return;
    }

    // A ship touched a phantom.
    pub::Controller::PhantomMessage const* touch =
        static_cast<pub::Controller::PhantomMessage const*>(parms);
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
        m_Phantoms.find(touch->systemID);
    if (systemIt == m_Phantoms.end())
        return;

    // A recent hail of this ship by this phantom (or by any) wins.
    for (std::list<std::pair<void*, unsigned int>>::iterator it = m_RecentHails.begin();
         it != m_RecentHails.end(); ++it)
    {
        if ((it->first == touch->phantom || it->first == nullptr) && it->second == touch->objectID)
            return;
    }

    std::map<void*, unsigned int>::iterator phantomIt = systemIt->second.find(touch->phantom);
    if (phantomIt == systemIt->second.end())
        return;

    // Remembered for 30 s.
    m_RecentHails.push_back(std::make_pair(touch->phantom, touch->objectID));
    pub::Controller::TimerExpired timer;
    timer.param1 = GCS_DOCK_HAIL_TIMER_ID;
    timer.param2 = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);

    // Only a SpacePop NPC ship outside a formation group is hailed (the system record is
    // not null-tested).
    CGcsDockHailEvent event;
    event.m_System = FindSystemInfo(&touch->systemID);
    CContentSpaceObj* const object = event.m_System->FindSpaceObj(touch->objectID);
    if (object == nullptr)
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
    if (ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
        return;
    if (!ship->IsSpacePopShip())
        return;
    event.m_Speaker = phantomIt->second;
    event.m_Listener = touch->objectID;
    g_GcsConversations.QueueConversation(&event);
}

void CGcsDockHailHandler::OnSystemLoaded(unsigned int const* systemID)
{
    // FUN_06ee9e20: every station / docking object of the system (pub::System::ScanObjects,
    // 0x40 at most, radius -1, mask 0x200100).
    unsigned int objects[0x40];
    unsigned int count = 0;
    Vector center;
    center = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(*systemID, objects, 0x40, center, -1.0f, OBJ_STATION | OBJ_CAPITAL, count);
    FindSystemInfo(systemID);   // result unused

    for (unsigned int index = 0; index < count; ++index)
    {
        // The docking target's base record must have voice data (CommReferrable slot 0).
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        if ((type & (OBJ_STATION | OBJ_CAPITAL)) == 0 || (type & OBJ_PLANET) != 0)
            continue;
        unsigned int baseID = 0;
        pub::SpaceObj::GetDockingTarget(objects[index], baseID);
        CContentBase* const base = FindContentBaseInfo(&baseID);
        if (base == nullptr || !base->HasVoiceInfo())
            continue;

        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objects[index], position, orientation);
        void* phantom = nullptr;
        pub::Phantom::Create(*systemID, 2500.0f, position, OBJ_SHIP_MASK, phantom);
        pub::Phantom::SetActive(phantom, true);

        // An existing key gets the new object.
        m_Phantoms[*systemID].insert(std::make_pair(phantom, 0u)).first->second = objects[index];
    }
}

void CGcsDockHailHandler::OnSystemUnloaded(unsigned int const* systemID)
{
    // FUN_06eea080.
    if (*systemID != 0)
    {
        // The system's (empty) entry stays.
        std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
            m_Phantoms.find(*systemID);
        if (systemIt == m_Phantoms.end())
            return;
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        return;
    }

    // Every system.
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt = m_Phantoms.begin();
    while (systemIt != m_Phantoms.end())
    {
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        systemIt = m_Phantoms.erase(systemIt);
    }
}

// ---------------------------------------------------------------------------------------
// Handlers 1 and 2
// ---------------------------------------------------------------------------------------

void CGcsCombatHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    // LAB_06eea160. Every other message id does nothing.
    switch (messageID)
    {
    case Message::DEATH_FUSE_LIT:
    {
        // A ship died: the victim's side speaks (type 7, A = 0); the conversation's length
        // goes back to the sender as the fuse lifetime.
        DeathFuseLitMessage* const fuse =
            static_cast<DeathFuseLitMessage*>(const_cast<void*>(parms));
        CSystemInfo* const system = FindSystemInfo(&fuse->systemID);
        if (system->FindShip(fuse->objID) == nullptr)
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_KILLED, system, 0, fuse->objID))
            return;
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = 0;
        event.m_ObjectB = fuse->objID;
        event.m_Type = GCS_EVENT_KILLED;
        float const duration = g_GcsConversations.QueueConversation(&event);
        fuse->lifetime = duration;
        RecordGcsComm(GCS_EVENT_KILLED, system, 0, fuse->objID);
        return;
    }
    case Message::OBJECT_DAMAGED:
    {
        // Only an amount above 0 (ordered).
        ObjectDamagedMessage const* const damaged =
            static_cast<ObjectDamagedMessage const*>(parms);
        float const amount = damaged->damage;
        if (!(amount > 0.0f))
            return;
        DamageCause const kind = damaged->cause;
        if (kind < DamageCause::GUN || (kind > DamageCause::MISSILE_TORPEDO && kind != DamageCause::MINE))
            return;
        CSystemInfo* const system = FindSystemInfo(&damaged->systemID);
        unsigned int victimType = 0;
        if (pub::SpaceObj::GetType(damaged->objID, victimType) != 0)
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_DAMAGED, system, damaged->inflictorID, damaged->objID))
            return;
        // Relative health (status not tested; a failure gives 0) below DAT_06fb5810 (1.0);
        // unordered fails.
        float health = 0.0f;
        pub::SpaceObj::GetRelativeHealth(damaged->objID, health);
        if (!(health < 1.0f))
            return;
        RecordGcsComm(GCS_EVENT_DAMAGED, system, damaged->inflictorID, damaged->objID);
        CGcsCombatDamageEvent event;
        event.m_System = system;
        event.m_ObjectA = damaged->inflictorID;
        event.m_ObjectB = damaged->objID;
        event.m_Type = GCS_EVENT_DAMAGED;
        event.m_Health = health;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::OBJECT_DESTROYED:
    {
        // Only a kill (DESTROY_FUSE): the killer brags (type 7, B = 0) -- unless it is a
        // player whose group feelings towards the NPC victim's faction are at least -0.2
        // (DAT_06fb6218).
        ObjectDestroyedMessage const* const destroyed =
            static_cast<ObjectDestroyedMessage const*>(parms);
        if (destroyed->kind != DESTROY_FUSE)
            return;
        CSystemInfo* const system = FindSystemInfo(&destroyed->systemID);
        CContentSpaceObj* const killer = system->FindShip(destroyed->killerID);
        CContentSpaceObj* const victim = system->FindShip(destroyed->objID);
        if (killer == nullptr)
            return;
        if (victim != nullptr)
        {
            unsigned int killerID = killer->GetSpaceObjID();
            unsigned int victimID = victim->GetSpaceObjID();
            if (FindContentPlayerStateByShip(&killerID) != nullptr &&
                FindContentPlayerStateByShip(&victimID) == nullptr)
            {
                float feelings = 0.0f;
                unsigned int const victimGroup = victim->GetReputationHandle()->GetAffiliation();
                int const killerRep = killer->GetReputationHandle()->GetReputation();
                pub::Reputation::GetGroupFeelingsTowards(killerRep, victimGroup, feelings);
                if (feelings >= -0.2f)
                    return;
            }
        }
        if (!IsGcsCommAllowed(GCS_EVENT_KILLED, system, destroyed->killerID, destroyed->objID))
            return;
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = destroyed->killerID;
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_KILLED;
        g_GcsConversations.QueueConversation(&event);
        RecordGcsComm(GCS_EVENT_KILLED, system, destroyed->killerID, destroyed->objID);
        return;
    }
    case Message::COMBAT_STATE:
    {
        // 0 engage (9), 1 / 2 no engage (0xb), 3 / 4 combat over (0xa); anything else
        // nothing.
        pub::Controller::CombatStateMessage const* const msg =
            static_cast<pub::Controller::CombatStateMessage const*>(parms);
        CSystemInfo* const system = FindSystemInfo(&msg->systemID);
        switch (msg->type)
        {
        case pub::AI::CContentCallback::CSN_ENGAGE:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_ENGAGE, system, msg->objectID, msg->targetID))
                return;
            RecordGcsComm(GCS_EVENT_ENGAGE, system, msg->objectID, msg->targetID);
            CGcsCombatEvent event;
            event.m_System = system;
            event.m_ObjectA = msg->objectID;
            event.m_ObjectB = msg->targetID;
            event.m_Type = GCS_EVENT_ENGAGE;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case 1:
        case pub::AI::CContentCallback::CSN_NO_ENGAGE:
        {
            // Only a ship (type & 0x7f0000; GetType's status not tested, a failure gives 0).
            if (!IsGcsCommAllowed(GCS_EVENT_NO_ENGAGE, system, msg->objectID, msg->targetID))
                return;
            unsigned int type = 0;
            pub::SpaceObj::GetType(msg->objectID, type);
            if ((type & OBJ_SHIP_MASK) == 0)
                return;
            RecordGcsComm(GCS_EVENT_NO_ENGAGE, system, msg->objectID, msg->targetID);
            CGcsCombatNoEngageEvent event;
            event.m_System = system;
            event.m_ObjectA = msg->objectID;
            event.m_ObjectB = msg->targetID;
            event.m_Type = GCS_EVENT_NO_ENGAGE;
            event.m_Reason = (int)msg->type;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case 3:
        case pub::AI::CContentCallback::CSN_COMBAT_OVER:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_COMBAT_OVER, system, msg->objectID, msg->targetID))
                return;
            RecordGcsComm(GCS_EVENT_COMBAT_OVER, system, msg->objectID, msg->targetID);
            CGcsCombatOverEvent event;
            event.m_System = system;
            event.m_ObjectA = msg->objectID;
            event.m_ObjectB = msg->targetID;
            event.m_Type = GCS_EVENT_COMBAT_OVER;
            event.m_Reason = (int)msg->type;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        default:
            return;
        }
    }
    case Message::COMBAT_DRIFT:
    {
        // Combat drift (0xd).
        pub::Controller::NpcShipSystemMessage const* const msg =
            static_cast<pub::Controller::NpcShipSystemMessage const*>(parms);
        CSystemInfo* const system = FindSystemInfo(&msg->systemID);
        if (!IsGcsCommAllowed(GCS_EVENT_DRIFT, system, msg->shipID, 0))
            return;
        RecordGcsComm(GCS_EVENT_DRIFT, system, msg->shipID, 0);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = msg->shipID;
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_DRIFT;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::NPC_TURNED_HOSTILE:
    case Message::SHIP_IN_SIGHTS:
    {
        // 0x1003 help (0xc, sender FUN_06f70580) / 0x100e in sights (8,
        // ship_in_sights_event 06f34000).
        pub::Controller::ObjectPairMessage const* const msg =
            static_cast<pub::Controller::ObjectPairMessage const*>(parms);
        int const type =
            messageID == Message::NPC_TURNED_HOSTILE ? GCS_EVENT_HELP : GCS_EVENT_IN_SIGHTS;
        CSystemInfo* const system = FindSystemInfo(&msg->systemID);
        if (!IsGcsCommAllowed(type, system, msg->objectID, msg->otherID))
            return;
        RecordGcsComm(type, system, msg->objectID, msg->otherID);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = msg->objectID;
        event.m_ObjectB = msg->otherID;
        event.m_Type = type;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FLEE_REQUEST:
    {
        // Flight (0xe), sender request_flee_destination 06f34ce0.
        pub::Controller::FleeRequestMessage const* const msg =
            static_cast<pub::Controller::FleeRequestMessage const*>(parms);
        CSystemInfo* const system = FindSystemInfo(&msg->systemID);
        if (!IsGcsCommAllowed(GCS_EVENT_FLEE, system, msg->shipID, 0))
            return;
        RecordGcsComm(GCS_EVENT_FLEE, system, msg->shipID, 0);
        CGcsCombatFleeEvent event;
        event.m_System = system;
        event.m_ObjectA = msg->shipID;
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_FLEE;
        event.m_Reason = (int)msg->reason;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::DAMAGE_REPUTATION:
    {
        // Friendly fire (0xf), sender FUN_06f6ff90; a provoked hit does nothing.
        pub::Controller::DamageReputationMessage const* const msg =
            static_cast<pub::Controller::DamageReputationMessage const*>(parms);
        if (msg->provoked != 0)
            return;
        CSystemInfo* const system = FindSystemInfo(&msg->systemID);
        if (!IsGcsCommAllowed(GCS_EVENT_FRIENDLY_FIRE, system, msg->attackerID, msg->victimID))
            return;
        RecordGcsComm(GCS_EVENT_FRIENDLY_FIRE, system, msg->attackerID, msg->victimID);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = msg->attackerID;
        event.m_ObjectB = msg->victimID;
        event.m_Type = GCS_EVENT_FRIENDLY_FIRE;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FORMATION_LEADER_CHANGED:
    {
        // Sender 06f5e7eb: a SpacePop ship with wingmen takes the lead (0x10).
        pub::Controller::FormationLeaderChangedMessage const* const msg =
            static_cast<pub::Controller::FormationLeaderChangedMessage const*>(parms);
        CSystemInfo* const system = msg->newLeader->GetSystem();
        if (!static_cast<CContentNpcShip*>(msg->newLeader)->IsSpacePopShip())
            return;
        if (!HasFormationWingmen(msg->newLeader))
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_LEADER_CHANGED, system, msg->newLeader->GetSpaceObjID(), msg->oldLeader->GetSpaceObjID()))
            return;
        RecordGcsComm(GCS_EVENT_LEADER_CHANGED, system, msg->newLeader->GetSpaceObjID(), msg->oldLeader->GetSpaceObjID());
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = msg->newLeader->GetSpaceObjID();
        event.m_ObjectB = msg->oldLeader->GetSpaceObjID();
        event.m_Type = GCS_EVENT_LEADER_CHANGED;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    default:
        return;
    }
}

int CGcsCombatHandler::GetType() const
{
    // LAB_06ee9e10.
    return GCS_HANDLER_COMBAT;
}

// Helpers local to this file.
namespace
{
    // The squared length the fidget handler sums on the x87 stack: z*z + y*y + x*x of a
    // float difference, in double and in that order.
    double FidgetLengthSquared(Vector const& difference)
    {
        return (double)difference.z * difference.z +
               (double)difference.y * difference.y +
               (double)difference.x * difference.x;
    }

    // rand() * DAT_06fb4448 (2^-15) in double, compared below the float Chance.
    bool IsRandBelow(float chance)
    {
        double const roll = (double)rand() * (1.0 / 32768.0);
        return roll < (double)chance;
    }
} // namespace

// DAT_06fcf0dc (static initializer 06eea880: 0x4abebc20).
float g_GcsFidgetRangeSquared = 6250000.0f;

void CGcsFidgetHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    // LAB_06eea890. Parms is never read.
    (void)parms;
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;

    // The players handled this tick.
    std::vector<CContentPlayerState*> handled;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
        GetContentPlayerStates();
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
             players.begin();
         playerIt != players.end(); ++playerIt)
    {
        CContentPlayerState* const player = playerIt->second.get();
        if (player->GetShipObject() == nullptr)
            continue;
        if (std::find(handled.begin(), handled.end(), player) != handled.end())
            continue;
        if (!IsRandBelow(0.0083333338f)) // DAT_06fb6230 (1/120)
            continue;
        CContentPlayerShip* const playerShip = player->GetShipObject();
        if (!IsGcsCommAllowed(GCS_EVENT_FIDGET, playerShip->GetSystem(), 0, playerShip->GetSpaceObjID()))
            continue;

        // A local copy of the system's space objects.
        CSystemInfo* const system = playerShip->GetSystem();
        std::list<CContentSpaceObj*> objects;
        objects = system->GetSpaceObjs();

        // The candidates: SpacePop ships that lead their formation (+0x14c == 0) or fly
        // without one (+0x154 == -1) and are not busy.
        std::vector<CContentShipBase*> candidates;
        candidates.reserve(objects.size());
        for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            if (!static_cast<CContentNpcShip*>(*objIt)->IsSpacePopShip())
                continue;
            CContentShipBase* const candidate = static_cast<CContentShipBase*>(*objIt);
            if (candidate->GetFormationSlot() != 0 && candidate->GetFormationID() != NO_FORMATION_ID)
                continue;
            if (candidate->IsInCombat())
                continue;
            candidates.insert(candidates.end(), 1, candidate);
        }

        Vector playerPosition;
        playerShip->GetPosition(&playerPosition);
        CContentShipBase* speaker = nullptr;
        // Random candidates until one speaks or none is left.
        while (!candidates.empty())
        {
            int const count = (int)candidates.size();
            int const index = RandomIndex(count);
            std::vector<CContentShipBase*>::iterator pick = candidates.begin() + index;
            Vector pickPosition;
            (*pick)->GetPosition(&pickPosition);
            // Within 2500 m of the player; the difference is FUN_06eeaee0 (SubtractVectors).
            if (FidgetLengthSquared(SubtractVectors(playerPosition, pickPosition)) <
                (double)g_GcsFidgetRangeSquared)
            {
                // No member of its formation is busy. The members are freed before the flag
                // is tested and before the players walk below.
                bool busy = false;
                {
                    std::vector<CContentShipBase*> members;
                    CollectFormationMembers(&members, (*pick)->GetFormationID());
                    for (std::vector<CContentShipBase*>::iterator member = members.begin();
                         member != members.end(); ++member)
                    {
                        if ((*member)->IsInCombat())
                        {
                            busy = true;
                            break;
                        }
                    }
                }
                if (!busy)
                {
                    // It speaks; every player whose ship is within 2500 m of it counts as
                    // handled (retail's redundant second find at 06eeace8 is not reproduced).
                    speaker = *pick;
                    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator
                             otherIt = players.begin();
                         otherIt != players.end(); ++otherIt)
                    {
                        CContentPlayerState* const other = otherIt->second.get();
                        if (std::find(handled.begin(), handled.end(), other) != handled.end())
                            continue;
                        if (other->GetShipObject() == nullptr)
                            continue;
                        Vector otherPosition;
                        other->GetShipObject()->GetPosition(&otherPosition);
                        // Here retail inlines the difference, rounding each component to
                        // float.
                        Vector difference;
                        difference.x = otherPosition.x - pickPosition.x;
                        difference.y = otherPosition.y - pickPosition.y;
                        difference.z = otherPosition.z - pickPosition.z;
                        if (!(FidgetLengthSquared(difference) <
                              (double)g_GcsFidgetRangeSquared))
                            continue;
                        handled.insert(handled.end(), 1, other);
                    }
                    break;
                }
            }
            // Too far or busy: the pick is erased.
            candidates.erase(pick);
        }

        if (speaker == nullptr)
            continue;

        RecordGcsComm(GCS_EVENT_FIDGET, playerShip->GetSystem(), speaker->GetSpaceObjID(), playerShip->GetSpaceObjID());
        // Kind 2 below DAT_06fb6234 (1/30), else 1 below DAT_06fb6238 (0.2) of a second roll,
        // else 0. The result is dropped.
        CGcsFidgetEvent event;
        event.m_System = system;
        event.m_Ship = speaker;
        event.m_Kind = GCS_FIDGET_SIMPLE;
        if (IsRandBelow(0.033333335f))
        {
            event.m_Kind = GCS_FIDGET_RUMOR;
        }
        else
        {
            event.m_Kind = GCS_FIDGET_FORMATION_STATUS;
            if (!IsRandBelow(0.2f))
                event.m_Kind = GCS_FIDGET_SIMPLE;
        }
        g_GcsConversations.QueueConversation(&event);
    }
}

int CGcsFidgetHandler::GetType() const
{
    // LAB_06ee9660.
    return GCS_HANDLER_FIDGET;
}

// =======================================================================================
// Admission
// =======================================================================================

void __cdecl SetGcsDefaultInterval(double interval)
{
    // FUN_06eeba30.
    g_GcsDefaultInterval = interval;
}

void __cdecl SetGcsCategoryInterval(int category, float interval)
{
    // FUN_06eeba50: an existing key is kept.
    g_GcsCategoryIntervals.insert(std::make_pair(category, interval));
}

void __cdecl SetGcsCategoryChance(int category, float chance)
{
    // FUN_06eebb00.
    g_GcsCategoryChances.insert(std::make_pair(category, chance));
}

void __cdecl EnableGcsSpeakerCategory(int category)
{
    // FUN_06eebbb0.
    g_GcsSpeakerCategories.insert(std::make_pair(category, true));
}

void __cdecl EnableGcsListenerCategory(int category)
{
    // FUN_06eebc60.
    g_GcsListenerCategories.insert(std::make_pair(category, true));
}

bool __cdecl IsGcsCommAllowed(int category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener)
{
    // FUN_06eebd10. DAT_06fce368 == 0 (gcs_clamp on) refuses everything.
    if (ContentIsGcsClampEnabled())
        return false;

    // A speaker / listener that is not a SpacePop ship needs its category opened by
    // EnableGcsSpeakerCategory / EnableGcsListenerCategory.
    CContentSpaceObj* object = system->FindSpaceObj(speaker);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        g_GcsSpeakerCategories.find(category) == g_GcsSpeakerCategories.end())
    {
        return false;
    }
    object = system->FindSpaceObj(listener);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        g_GcsListenerCategories.find(category) == g_GcsListenerCategories.end())
    {
        return false;
    }

    // Categories 1..4 need the speaker (ship or solar NPC) with slot 1 false; a player
    // listener is then always allowed.
    if (category > 0 && category <= 4)
    {
        CContentSpaceObj* const speakerObject = system->FindShipOrSolar(speaker);
        if (speakerObject == nullptr)
            return false;
        if (CSolarNpc* const solarSpeaker = dynamic_cast<CSolarNpc*>(speakerObject))
        {
            if (solarSpeaker->IsInCombat())
                return false;
        }
        else if (static_cast<CContentShipBase*>(speakerObject)->IsNpcShip())
            return false;
        if (FindContentPlayerStateByShip(&listener) != nullptr)
            return true;
    }

    double const now = GetContentGameTime();
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, position, orientation) != 0)
        return false;

    // The newest remembered comm of the category within 10 km (squared distance below
    // DAT_06fb622c = 1e8).
    std::list<GcsRecentComm>& recent = g_GcsRecentComms[category];
    std::list<GcsRecentComm>::iterator nearObject = recent.begin();
    for (; nearObject != recent.end(); ++nearObject)
    {
        float const deltaX = nearObject->position.x - position.x;
        float const deltaY = nearObject->position.y - position.y;
        float const deltaZ = nearObject->position.z - position.z;
        double const lengthSquared = (double)deltaZ * deltaZ +
                                     (double)deltaY * deltaY +
                                     (double)deltaX * deltaX;
        if (lengthSquared < 100000000.0)
            break;
    }

    float chance = 1.0f;
    if (nearObject != recent.end())
    {
        // Too soon after it (interval strictly above the time since) refuses.
        double const recentTime = (double)nearObject->time;
        std::map<int, float>::iterator interval = g_GcsCategoryIntervals.find(category);
        float const minInterval = interval != g_GcsCategoryIntervals.end()
                                      ? interval->second
                                      : (float)g_GcsDefaultInterval;
        double const since = GetContentTimeDistance(&now, &recentTime);
        if ((double)minInterval > since)
            return false;
    }
    else
    {
        // An interval of exactly -1 (DAT_06fb6220) turns the category off.
        std::map<int, float>::iterator interval = g_GcsCategoryIntervals.find(category);
        double const minInterval = interval != g_GcsCategoryIntervals.end()
                                       ? (double)interval->second
                                       : g_GcsDefaultInterval;
        if (minInterval == -1.0)
            return false;
    }

    // rand() * 2^-15 below the category's chance (default 1.0).
    std::map<int, float>::iterator chanceIt = g_GcsCategoryChances.find(category);
    if (chanceIt != g_GcsCategoryChances.end())
        chance = chanceIt->second;
    double const roll = (double)rand() * (double)(1.0f / 32768.0f);
    return roll < (double)chance;
}

void __cdecl RecordGcsComm(int category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener)
{
    // FUN_06eeb920. The position starts at -0.1 (0xbdcccccd) and keeps it when GetLocation
    // fails (the result is not tested).
    GcsRecentComm comm;
    comm.system = system;
    comm.time = (float)GetContentGameTime();
    comm.position = {-0.1f, -0.1f, -0.1f};
    comm.speaker = speaker;
    comm.listener = listener;
    comm.Field_0x1c = -1;
    Matrix orientation;
    pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, comm.position, orientation);

    // At most 10 per category, newest at the front.
    std::list<GcsRecentComm>& recent = g_GcsRecentComms[category];
    if (recent.size() == 10)
        recent.pop_back();
    recent.push_front(comm);
}
