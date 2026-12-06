// StarSystem's event members: docking and launching, ships leaving and entering the system,
// the dock queue, the notifications to the clients (mine explosions, object activation, comms,
// tradelanes, weapons, equipment, targets, fuses, tractors, groups) and cargo.
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem (within 06d09270..06d0f1e7).

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/Equip.h" // CECargo, EquipTraverser
#include "Server/PlayerData.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "DALib/DALib.h"          // DALib::g_Engine (AddShip)
#include "EngBase/EngBase.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // PayloadServerSystemSwitchIn, PayloadServerActivateObject
#include "../ServerInternal.h"
#include <vector>
#include <list>
#include <set>
#include <new>          // placement new: the dock entry is constructed into a raw queue node
#include "Server/Controller.h"
#include "Common/Loot.h"

// StarSystem::SendMineExplosion -- retail FUN_06d09270, on a local copy of the record.
void CStarSystem::SendMineExplosion(MineExplosion const& rec)
{
    MineExplosion local = rec;
    SystemPlayerNode* node = m_PlayerListHead->next;
    while (node != m_PlayerListHead) {
        node->view.SendMineExplosion(&local);
        node = node->next;
    }
}

// FUN_06d0b110 (thiscall on the StarSystem): every player but the owner (OwnerPlayer read
// with no null test on the narrowing).
void CStarSystem::SendRemoteCargoUpdate(CSrvGameObject* obj)
{
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (obj->Csimple()->GetOwnerPlayer() != node->view.GetPlayerID())
            node->view.SendRemoteCargoUpdate(obj);
    }
}

// FUN_06d0c6d0: solars only.
void CStarSystem::AddDockingSolar(CSrvGameObject* obj)
{
    if ((obj->GetTypeBits() & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return;
    m_DockingSolars.Append(obj);
}

// FUN_06d0c730: the first match only.
void CStarSystem::RemoveDockingSolar(CSrvGameObject* obj)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_DockingSolars.Traverse(node, true))
    {
        if (node->data == obj)
        {
            m_DockingSolars.Remove(node);
            return;
        }
    }
}

// FUN_06d0c970. See StarSystem.h.
void CStarSystem::CompleteDock(CSrvGameObject* shipObj, CSrvGameObject* dock)
{
    ::CSrvShip* const dockingShip = static_cast< ::CSrvShip*>(shipObj);
    if (dockingShip->GetDockedObjID() != 0)
        return;

    // Every unowned ship's behavior manager hears of the dock (OwnerPlayer read unguarded,
    // no test on the 0x503 narrowing).
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        CObject* const raw = (obj != nullptr) ? obj->GetCObject() : nullptr;
        CEqObj* const other = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = other->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // Event 3, {dock id, dock type, ship id}; the calls in retail order.
        unsigned int leftBlock[3];
        leftBlock[2] = shipObj->GetID();
        leftBlock[0] = dock->GetID();
        unsigned int dockType;
        dock->GetType(dockType);
        leftBlock[1] = dockType;
        BehaviorManagerEvent leftEvent;
        leftEvent.type = BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM;
        leftEvent.data = leftBlock;
        behavior->OnEvent(&leftEvent);
    }

    pub::Controller::DockCompleteMessage msg;
    msg.shipID = shipObj->GetID();
    msg.dockID = dock->GetID();
    msg.systemID = m_SystemInfo->m_NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::DOCK_COMPLETE, &msg);

    // Every player view hears that the ship left for the dock; both ids fetched per player.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        unsigned int const dockID = dock->GetID();
        unsigned int const shipID = shipObj->GetID();
        player->view.OnObjectLeftSystem(&shipID, &dockID);
    }

    dockingShip->SetDockedObjID(dock->GetID());

    if (shipObj->Csimple()->GetOwnerPlayer() != 0)
    {
        // A jump gate / jump hole protects the player's ship while it goes through.
        if ((dock->GetTypeBits() & OBJ_JUMP_GATE) == 0 && (dock->GetTypeBits() & OBJ_JUMP_HOLE) == 0)
            return;

        Invincibility cmd;
        cmd.type = INVINCIBILITY_DOCKING;
        cmd.protect = true;
        cmd.fromPlayers = true;
        cmd.maxHPLoss = 0.0f;
        shipObj->SetInvincible(cmd);
        return;
    }

    // An AI ship's CShip (not null-tested after the narrowing).
    CObject* const raw = shipObj->GetCObject();
    CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

    if (SinglePlayer())
    {
        cs->SetJumpedOut(false);
        return;
    }

    // A gate or hole gives the ship 12 seconds to go through.
    cs->EnableCollisionsR(false);
    if ((dock->GetTypeBits() & OBJ_JUMP_GATE) != 0 || (dock->GetTypeBits() & OBJ_JUMP_HOLE) != 0)
        dockingShip->SetDockExitTimer(12.0f);                // .rdata:06d67cc0
    else
        dockingShip->SetDockExitTimer(0.0f);
}

// FUN_06d0cc00. See StarSystem.h.
void CStarSystem::ArriveShip(CSrvGameObject* obj, CSrvGameObject* jumpObj, Vector const& pos, Matrix const& orient)
{
    unsigned int bits = 0;
    if (jumpObj != nullptr)
        bits = jumpObj->GetTypeBits();

    // OwnerPlayer read unguarded.
    if (obj->Csimple()->GetOwnerPlayer() == 0)
    {
        // Handed on without a null test.
        CObject* const raw = (obj != nullptr) ? obj->GetCObject() : nullptr;
        CShip* const cs = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);

        if ((bits & OBJ_JUMP_GATE) != 0 || (bits & OBJ_JUMP_HOLE) != 0)
        {
            // Retail passes Obj itself as the jump object.
            cs->JumpIn(static_cast<IObjRW*>(obj), pos, orient, 0.5f);
        }
        else if ((bits & OBJ_AIRLOCK_GATE) != 0)
        {
            cs->AirlockIn(pos, orient);
        }
    }

    PayloadServerSystemSwitchIn record;
    record.shipID = obj->GetID();
    record.jumpObjTypeBits = bits;
    record.position = pos;
    Server_MatrixToQuat(record.orientation, orient);

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerSystemSwitchIn(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0cd60: solars docking at BaseId (any base when 0), plus, for BaseId 0, baseless
// solars whose type bits lie within 0xc40 (jump gate / airlock / jump hole).
void CStarSystem::CollectDockableSolars(std::list<CSrvGameObject*>& out, unsigned int baseID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Solars.Traverse(node, true))
    {
        CSrvGameObject* const obj = node->data;
        CObject* const cobj = obj->Cobj();
        CEqObj* eq = ObjectCast<CEqObj>(cobj, CObject::CLASS_SOLAR);
        // Retail reads +0x164 through the narrowed pointer without testing it.
        unsigned int const base = eq->GetDockTarget();
        if (base != 0)
        {
            if (baseID != 0 && base != baseID)
                continue;
            out.push_back(obj);
            continue;
        }
        unsigned int const bits = eq->GetType();
        if ((bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != bits)
            continue;
        if (baseID != 0)
            continue;
        out.push_back(obj);
    }
}

// FUN_06d0cee0. See StarSystem.h.
void CStarSystem::Launch(CSrvGameObject* shipObj, CSrvGameObject* dock, int dockPortIndex)
{
    if (shipObj->Csimple()->GetOwnerPlayer() != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0x9f2,
              "StarSystem::launch() called on a player!");
        return;
    }

    CObject* const dockRaw = (dock != nullptr) ? dock->GetCObject() : nullptr;
    CEqObj* const dockEq = ObjectCast<CEqObj>(dockRaw, CObject::CLASS_EQ_OBJ);

    // Not tested afterwards.
    CObject* const shipRaw = (shipObj != nullptr) ? shipObj->GetCObject() : nullptr;
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    cs->Launch(static_cast<IObjRW*>(shipObj), dockEq, dockPortIndex);
    static_cast< ::CSrvShip*>(shipObj)->ApplyLaunchInvincibility();  // FUN_06d01110
}

// Four StarSystem members GameObject / EqObj reach through m_OwnerSystem; see StarSystem.h.

// FUN_06d0cfa0: ships first, then solars.
void CStarSystem::NotifyObjectLeft(unsigned int objID)
{
    MetaNode<CSrvGameObject>* node = nullptr;
    while (m_Ships.Traverse(node, true))
        node->data->OnObjectLeftSystem(objID);
    node = nullptr;
    while (m_Solars.Traverse(node, true))
        node->data->OnObjectLeftSystem(objID);
}

// FUN_06d0d000. See StarSystem.h.
void CStarSystem::RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms)
{
    // Read unguarded.
    unsigned int const owner = obj->Csimple()->GetOwnerPlayer();

    // Every view but the owner's.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.GetPlayerID() == owner)
            continue;
        player->view.OnObjectDestroyed(obj, 0);
    }

    unsigned int const objID = obj->GetID();
    Server_LookupCacheForget(objID);

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        if (node->data == obj)
        {
            m_Ships.Remove(node);
            break;
        }
    }

    // On both paths.
    obj->LeaveSystem(outParms);
}

// FUN_06d0d100. See StarSystem.h.
void CStarSystem::AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, Vector const& pos, Matrix const& orient)
{
    parms->systemID = m_SystemInfo->m_NicknameID;

    // The (& 1) narrowing; the writes below do not test the result.
    CObject* const raw =
        (obj != nullptr && obj->GetCObject() != nullptr && IsObjectClass(obj->GetCObject(), CObject::CLASS_OBJECT))
            ? obj->GetCObject() : nullptr;
    raw->SetPosition(pos);
    raw->SetOrientation(orient);

    DALib::g_Engine->UpdateInstance(raw->GetIndex(), 0, nullptr);

    obj->EnterSystem(this, parms);

    m_Ships.Append(obj);

    CObject* const shipRaw = (obj != nullptr) ? obj->GetCObject() : nullptr;
    CShip* const cs = ObjectCast<CShip>(shipRaw, CObject::CLASS_SHIP);

    // Filled only when the object is a CShip.
    CShipCreateInfo info;
    if (cs != nullptr)
        CShipCreateInfoFill(&info, cs);                            // FUN_06d07690

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        info.m_MarkedBy = obj->IsMarkedBy(player->view.GetPlayerID()) ? 1 : 0;
        player->view.CreateShipForPlayer(&info, obj);
    }
}

// ===========================================================================
// The dock queue at StarSystem+0x14 (StarSystem.h, SystemDockNode).
// ===========================================================================

// Retail's `[watcher] - 8` back to the wrapper, with its null test. The Watchable is a
// non-virtual base of IObjRW, so the downcast is a static one.
CSrvGameObject* SystemDockEntry::WatchedObject(BaseWatcher const& watcher)
{
    CWatchable const* const target = watcher.Target();
    if (target == nullptr)
        return nullptr;
    return static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(target)));
}

// FUN_06d0d370. See StarSystem.h.
void CStarSystem::QueueDock(CSrvGameObject* object, CSrvGameObject* target,
                            unsigned int const* baseID, bool const* land)
{
    // BaseWatcher::set is retail's compare-then-set_pointer.
    SystemDockEntry element;
    element.m_Object.Set(object != nullptr ? static_cast<CWatchable const*>(object) : nullptr);
    element.m_Target.Set(target != nullptr ? static_cast<CWatchable const*>(target) : nullptr);
    element.m_BaseID = *baseID;
    element.m_Land = *land;

    // A push_back, with MSVC6 _Buynode's null-Prev fallback.
    SystemDockNode* const sentinel = m_DockQueueHead;
    SystemDockNode* const node =
        static_cast<SystemDockNode*>(::operator new(sizeof(SystemDockNode)));
    node->next = sentinel;
    node->prev = sentinel->prev != nullptr ? sentinel->prev : node;
    sentinel->prev = node;
    node->prev->next = node;

    new (&node->entry) SystemDockEntry(element);                   // FUN_06d0f830

    ++m_DockQueueSize;
}

// FUN_06d0d8a0. See StarSystem.h for the map.
bool CStarSystem::ActivateObject(CSrvGameObject* obj, bool on, unsigned int index)
{
    CSrvEqObj* const eq = dynamic_cast<CSrvEqObj*>(obj);
    if (eq == nullptr)
        return false;

    // FUN_06ce7850: the (& 0x103) narrowing of the raw object (not null-tested), then
    // CEqObj::activate.
    ObjActivateResult const result = eq->Activate(on, index);

    // Only an actual change is announced.
    if (result == OBJ_ACTIVATE_FAILED)
        return false;
    if (result != OBJ_ACTIVATE_CHANGED)
        return true;

    // A solar is announced to every player, anything else only where seen.
    CObject const* solar = obj->Cobject();
    if (solar != nullptr && !IsObjectClass(solar, CObject::CLASS_SOLAR))
        solar = nullptr;

    // The pad bytes are never written.
    PayloadServerActivateObject rec;
    rec.objectID = obj->GetID();
    rec.activate = (unsigned char)on;
    rec.activateParam = index;

    SystemPlayerNode* const sentinel = m_PlayerListHead;
    for (SystemPlayerNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (solar == nullptr && !node->view.IsObjectVisible(obj))
            continue;
        g_ClientInterface->SendServerActivateObject(node->view.GetPlayerID(), rec);
    }

    return true;
}

// StarSystem::SendComm -- FUN_06d0db30. With no sender (id & 0x3fffffff == 0) every valid
// player gets it in single player, when addressed, or on a broadcast. Otherwise the
// addressee gets it (and a non-broadcast stops there), and a broadcast reaches every
// player within 10000 of the sender (an unordered compare sends). x87: the squared
// distance (dz^2 + dx^2) + dy^2 is taken in double, as at MSVC's default precision.
void CStarSystem::SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                           Costume const& cost, unsigned int captionIDs, unsigned int* textIDs,
                           int textCount, unsigned int permutationIDs, float duration, bool broadcast)
{
    bool noSender = false;
    Vector senderPos = {};
    if ((senderID & 0x3fffffff) == 0) {
        noSender = true;
    } else {
        CSrvGameObject* const sender = FindObject(senderID);
        if (sender == nullptr)
            return;
        senderPos = sender->GetPosition();
    }

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        unsigned int const playerID = node->view.GetPlayerID();
        if (!g_Players.IsValid(playerID))
            continue;
        unsigned int const shipID = g_Players[playerID].GetShipObjectID();

        if (noSender) {
            if (SinglePlayer() || receiverID == shipID || broadcast)
                node->view.SendComm(senderID, receiverID, voiceID, cost,
                                     captionIDs, textIDs, textCount, permutationIDs, duration);
            continue;
        }

        if (receiverID == shipID) {
            node->view.SendComm(senderID, receiverID, voiceID, cost,
                                 captionIDs, textIDs, textCount, permutationIDs, duration);
            if (!broadcast)
                return;
            continue;
        }

        if (!broadcast)
            continue;
        CSrvGameObject* const ship = FindObject(shipID);
        if (ship == nullptr)
            continue;
        Vector const& pos = ship->GetPosition();
        double const dx = (double)pos.x - (double)senderPos.x;
        double const dy = (double)pos.y - (double)senderPos.y;
        double const dz = (double)pos.z - (double)senderPos.z;
        double const distSq = (dz * dz + dx * dx) + dy * dy;
        if (distSq > (double)1.0e8f)
            continue;
        node->view.SendComm(senderID, receiverID, voiceID, cost,
                             captionIDs, textIDs, textCount, permutationIDs, duration);
    }
}

// FUN_06d0df40. Callers: IServerImpl::GoTradelane and Ship go_tradelane.
// Pass 1 over the ships: the lane ship itself fires controller event 0x16 and
// use_tradelane(true), and moves on; every other unowned ship's behavior manager gets a
// type-4 "entered a lane" event (get_behavior_interface called with no test on the
// narrowing). Pass 2 sends GOTRADELANE to every player but the owner who can see the ship.
void CStarSystem::NotifyGoTradelane(unsigned int shipID, unsigned int entranceID,
                                     unsigned int exitID, bool fastExit, float speed)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->GetOwnerPlayer();
            pub::Controller::TradelaneMessage msg;
            msg.shipID = shipID;
            msg.entranceRingID = entranceID;
            msg.exitRingID = exitID;
            msg.systemID = m_SystemInfo->m_NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_ENTER, &msg);
            CObject* const raw = obj->GetCObject();
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(true);
            continue;
        }

        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        CObject* const raw = obj->GetCObject();
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // Byte +3 is never written.
        BehaviorTradelaneEvent payload;
        payload.entranceID = entranceID;
        payload.fastExit = (unsigned char)fastExit;
        payload.speed = speed;
        payload.exitRequested = 0;
        payload.enteringLane = 1;
        payload.Field_0x08 = 0;
        payload.exitID = exitID;
        payload.shipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.type = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    GoTradelaneInfo record = {};
    record.objectID = shipID;
    record.tradelaneRing1 = entranceID;
    record.tradelaneRing2 = exitID;
    record.midLane = fastExit;
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (skipPlayer == player->view.GetPlayerID())
            continue;
        if (!player->view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonGoTradeLane(player->view.GetPlayerID(), record);
    }
}

// FUN_06d0e120. Callers: IServerImpl::StopTradelane and Ship stop_tradelane. NOT the same
// shape as NotifyGoTradelane: after event 0x17 and use_tradelane(false) the lane ship
// FALLS THROUGH into the second test, so every live unowned ship, the matched one
// included, gets the type-4 "left the lane" event.
void CStarSystem::NotifyStopTradelane(unsigned int shipID, unsigned int entranceID,
                                       unsigned int exitID)
{
    unsigned int skipPlayer = 0;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->data;
        if (obj->GetID() == shipID)
        {
            skipPlayer = obj->Csimple()->GetOwnerPlayer();
            pub::Controller::TradelaneMessage msg;
            msg.shipID = shipID;
            msg.entranceRingID = entranceID;
            msg.exitRingID = exitID;
            msg.systemID = m_SystemInfo->m_NicknameID;
            Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_EXIT, &msg);
            CObject* const raw = obj->GetCObject();
            if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SHIP))
                static_cast<CShip*>(raw)->UseTradelane(false);
        }

        if (obj->Csimple()->GetOwnerPlayer() != 0)
            continue;
        if (obj->IsDestroyed())
            continue;
        CObject* const raw = obj->GetCObject();
        CEqObj* const ship = ObjectCast<CEqObj>(raw, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            continue;
        // The "left the lane" form; byte +3 is never written.
        BehaviorTradelaneEvent payload;
        payload.entranceID = entranceID;
        payload.fastExit = 0;
        payload.speed = 0.0f;
        payload.exitID = 0;
        payload.enteringLane = 0;
        payload.exitRequested = 0;
        payload.Field_0x08 = 0;
        payload.shipID = shipID;
        BehaviorManagerEvent laneEvent;
        laneEvent.type = BehaviorManagerEvent::EVENT_TRADELANE;
        laneEvent.data = &payload;
        behavior->OnEvent(&laneEvent);
    }

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (skipPlayer == player->view.GetPlayerID())
            continue;
        if (!player->view.IsObjectIDVisible(shipID))
            continue;
        g_ClientInterface->SendCommonStopTradeLane(player->view.GetPlayerID(), shipID, entranceID, exitID);
    }
}

// StarSystem::NotifyFireWeapon -- retail FUN_06d0e2e0, from SrvGun::FireForward.
void CStarSystem::NotifyFireWeapon(unsigned int const& objID, std::vector<unsigned short> const& equipIDs,
                                    Vector const& target, int sourceClient)
{
    FireWeaponInfo info;
    info.objectID = objID;
    info.targetPos = target;

    // VC6's operator= into an empty vector, as std::vector's.
    info.hardpoints = equipIDs;

    // Every player but SourceClient that can see the shooter.
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* player = head->next; player != head; player = player->next)
    {
        if (player->view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!player->view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonFireWeapon(player->view.GetPlayerID(), info);
    }
}

// ===========================================================================
// The IObjAffect notifiers. Each walks the player list with no null test on the head and
// calls g_ClientInterface unguarded. The player-skip forms compare the view's player with
// *SourceClient, the client that asked for the change, so it is not told of its own action.
// ===========================================================================

// FUN_06d0e500; only caller EqObj slot_4c. The record's pad byte is uninitialised in
// retail, zero here.
void CStarSystem::NotifyActivateEquip(unsigned int const& objID, unsigned short const& equipID,
                                       bool activate, int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateEquipInfo record = {};
        record.objectID = objID;
        record.equipID = equipID;
        record.activate = activate;
        g_ClientInterface->SendCommonActivateEquip(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0e580; only caller Ship slot_50.
void CStarSystem::NotifyCruise(unsigned int const& objID, bool engage, bool arg2,
                               int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateCruiseInfo record = {};
        record.objectID = objID;
        record.activate = engage;
        record.disruptCruise = arg2 ? 1u : 0u;
        g_ClientInterface->SendCommonActivateCruise(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0e600; only caller Ship slot_54.
void CStarSystem::NotifyThrusters(unsigned int const& objID, bool activate, int const& sourceClient)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        ActivateThrustersInfo record = {};
        record.objectID = objID;
        record.activate = activate;
        g_ClientInterface->SendCommonActivateThrusters(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0e670. Callers: Ship set_target, EqObj slot_44, Guided set_target. A missing
// object is tested per node, not once. A solar type (& 0xfdff) is sent without the
// visibility test; anything else must be visible.
void CStarSystem::NotifySetTarget(unsigned int const& objID, unsigned short const& subObjID,
                                   IObjRW* target, unsigned short const& subTarget,
                                   int const& sourceClient)
{
    CSrvGameObject* const obj = Server_LookupGameObject(objID);
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (node->view.GetPlayerID() == (unsigned int)sourceClient)
            continue;
        if (obj == nullptr)
            continue;
        unsigned int type = 0;
        obj->GetType(type);
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0 && !node->view.IsObjectVisible(obj))
            continue;
        SetTargetInfo record = {};
        record.objectID = objID;
        record.subObjID = subObjID;
        record.targetObjectID = (target != nullptr) ? target->GetID() : 0;
        record.targetSubObjID = subTarget;
        g_ClientInterface->SendCommonSetTarget(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0e750.
void CStarSystem::BroadcastFuse(ServerBurnFuseInfo const& info)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(info.objectID))
            continue;
        g_ClientInterface->SendServerBurnFuse(node->view.GetPlayerID(), info);
    }
}

// FUN_06d0e7a0. See StarSystem.h for the map.
void CStarSystem::SendTractorObjects(unsigned int const& skipPlayerID, TractorObjectsInfo const& info)
{
    // Every player but SkipPlayerId that sees the tractoring object gets the target ids it
    // can see (sent even when none survive). The pad word +0x06 is never written.
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (node->view.GetPlayerID() == skipPlayerID)
            continue;

        if (!node->view.IsObjectIDVisible(info.objectID))
            continue;

        TractorObjectsInfo msg;
        msg.objectID = info.objectID;
        msg.tractorEquipID = info.tractorEquipID;

        int const count = (int)info.targetIDs.size();
        for (int index = 0; index < count; ++index)
        {
            if (node->view.IsObjectIDVisible(info.targetIDs[index]))
                msg.targetIDs.push_back(info.targetIDs[index]);
        }

        g_ClientInterface->SendCommonTractorObjects(node->view.GetPlayerID(), msg);
    }
}

// StarSystem::AddCargo -- retail FUN_06d0e8d0.
unsigned short CStarSystem::AddCargo(CSrvGameObject* obj, unsigned int archID,
                                     unsigned int count, float health, bool mission)
{
    // No null test on Obj.
    CECargo* stack = nullptr;
    bool combined = false;

    // The mission flag SUPPRESSES the combine, so such an item always becomes its own entry.
    if (ArchIsCombinable(archID) && !mission)
    {
        // No test of the narrowing.
        CEqObj* const eqObj = obj->Ceqobj();
        {
            EquipTraverser walk(EQUIP_TYPE_CARGO);
            EquipManager& mgr = eqObj->GetMutableEquipManager();
            for (CEquip* item = mgr.Traverse(walk); item != nullptr;
                 item = mgr.Traverse(walk))
            {
                // No test of Arch.
                if (item->EquipArch()->GetID() != archID)
                    continue;

                // Retail trusts the traverser's cargo mask and reads Count with no cast;
                // CECargo::cast cannot disagree for that mask.
                CECargo* const cargo = CECargo::Cast(item);
                if (cargo != nullptr && cargo->GetCount() != 0)
                {
                    cargo->AddToStack(count, health);
                    stack = cargo;
                    combined = true;
                }
                else
                {
                    // Then fall through to the "make a new one" path below.
                    mgr.CleanUp();
                }
                break;
            }
        }
    }

    // The owning player's slot, resolved the same way on both paths: a live client whose
    // ship is this object. OwnerPlayer read unguarded.
    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    PlayerSlot* slot = (sessionID != 0) ? PlayerDB_GetPlayer(sessionID) : nullptr;
    if (slot != nullptr && (slot->GetClientID() == 0 || slot->GetShipObjectID() != objID))
        slot = nullptr;

    if (combined)
    {
        // FUN_06d4f230: AddEquipment with the cargo-bay hardpoint baked in. The combine
        // path forces bMission and bNotify both to zero.
        if (slot != nullptr)
        {
            slot->AddEquipment(archID, EquipDesc::CARGO_BAY_HP_NAME,
                                (int)count, health, /*m_Equipped*/false,
                                /*bMission*/false, /*bNotify*/false);
        }
    }
    else
    {
        // Here the mission flag DOES travel on.
        unsigned short equipID = SUBOBJ_ID_NONE;
        if (slot != nullptr)
        {
            equipID = slot->AddEquipment(archID,
                                          EquipDesc::CARGO_BAY_HP_NAME,
                                          (int)count, health, /*m_Equipped*/false,
                                          mission, /*bNotify*/false);
        }
        else
        {
            // No class test: retail assumes anything reaching here without a player slot
            // is a Ship (FUN_06d01c30).
            equipID = static_cast<CSrvShip*>(obj)->AllocateEquipID();
        }

        // Built in retail's own order.
        EquipDesc desc;
        desc.SetID(equipID);
        desc.SetArchID(archID);
        desc.SetCount((int)count);
        desc.SetStatus(health);
        desc.SetEquipped(false);
        // A direct byte store in retail (no setter import), so the in-space path DOES put
        // AddCargo's mission flag into EquipDesc::bMission.
        desc.m_Mission = mission;
        desc.MakeInternal();

        // No test of the narrowing.
        CEqObj* const eqObj = obj->Ceqobj();
        if (eqObj->AddItem(desc))
        {
            stack = CECargo::Cast(eqObj->GetMutableEquipManager().FindByID(equipID));
        }
    }

    // The broadcast, from a SECOND EquipDesc filled by the cargo's own GetEquipDesc; with
    // no cargo or no description retail FDUMPs and sends nothing.
    EquipDesc wire;
    bool const haveDesc = (stack != nullptr) && stack->GetEquipDesc(wire);
    if (haveDesc)
    {
        // Every player that can see the object; no null tests.
        SystemPlayerNode* const sentinel = m_PlayerListHead;
        {
            for (SystemPlayerNode* node = sentinel->next;
                 node != sentinel; node = node->next) {
                if (!node->view.IsObjectVisible(obj))
                    continue;
                // The first argument goes by ADDRESS.
                g_ClientInterface->SendServerObjectCargoUpdate(node->view.GetPlayerID(),
                                                                obj->GetID(), wire);
            }
        }
    } else {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\StarSys.cpp", 0xd8e,
              "StarSys::add_cargo().  Failed to get client cargo description.");
    }

    return (stack != nullptr) ? stack->GetID() : SUBOBJ_ID_NONE;
}

// StarSystem::RemoveCargo -- retail FUN_06d0ebf0.
void CStarSystem::RemoveCargo(CSrvGameObject* obj, unsigned short equipID, int count)
{
    // No test on the narrowing; only FindByID's result is tested.
    CEqObj* const eqObj = obj->Ceqobj();
    CEquip* const item = eqObj->GetMutableEquipManager().FindByID(equipID);
    if (item == nullptr)
        return;

    // Unlike AddCargo, the remove path really casts: FindByID is not filtered by type.
    CECargo* const cargo = CECargo::Cast(item);
    if (cargo == nullptr)
        return;
    // An empty stack is left alone entirely.
    if (cargo->GetCount() == 0)
        return;

    // Filled from the cargo first...
    EquipDesc wire;
    cargo->GetEquipDesc(wire);

    // The count is the THIRD argument (see StarSystem.h, RemoveCargo).
    cargo->RemoveFromStack((unsigned)count);

    // ...then patched with what is left.
    wire.SetCount((int)cargo->GetCount());
    wire.SetStatus((float)cargo->GetRelativeHealth());

    // OwnerPlayer read unguarded; the player's copy loses the items without the notify.
    unsigned int const sessionID = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    if (sessionID != 0 && g_Players.IsValidShipOwner(sessionID, objID))
        g_Players[sessionID].RemoveEquipment(equipID, count, /*bNotify*/false);

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next) {
        if (!node->view.IsObjectVisible(obj))
            continue;
        // The player id goes by ADDRESS.
        g_ClientInterface->SendServerObjectCargoUpdate(node->view.GetPlayerID(), obj->GetID(), wire);
    }
}

// FUN_06d0ed40. See StarSystem.h for the map.
void CStarSystem::TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID)
{
    // Not null-tested before use.
    CLoot* const cl = (lootObj != nullptr) ? lootObj->Cloot() : nullptr;

    // Take = min(Space, Units), unsigned.
    Archetype::CEquipmentArchetype const* const contents = cl->ContentsArch();
    unsigned int const units = cl->GetUnits();
    unsigned int const contentsArchID = contents->GetID();
    unsigned int take = space;
    if (take > units)
        take = units;

    float health = 1.0f;

    // The carried health.
    if (!ArchIsCombinable(contentsArchID))
    {
        health = cl->GetContentsHitPts() / contents->m_HitPts;
    }
    else if (contents->GetClassType() == Archetype::A_CLASS_COMMODITY)
    {
        // Only a strictly positive decay, and only when the whole stack is taken.
        Archetype::CCommodityArchetype const* const commodityArch =
            static_cast<Archetype::CCommodityArchetype const*>(contents);
        if (commodityArch->GetDecayPerSecond() > 0.0f && take == units)
        {
            // x87: the difference stays at extended precision until the final float store.
            double remaining = (double)cl->GetContentsHitPts() -
                               (double)lootObj->GetDecayAccum();
            if (!(remaining > 0.0))
                remaining = 0.0;
            health = (float)(remaining / (double)contents->m_HitPts);
        }
    }

    // The CLoot's bTemporary is the mission flag.
    unsigned short const subObjID = AddCargo(ship, contentsArchID, take, health, cl->IsLootTemporary());

    // Controller event 0x18. The word at +0x0a is never written.
    LootAcquiredMessage msg18;
    msg18.lootID = lootObj->GetID();
    msg18.shipID = ship->GetID();
    msg18.goodID = Arch2Good(contentsArchID);
    msg18.subObjID = subObjID;
    msg18.count = take;
    Server_ControllerDispatch(0, pub::Controller::Message::LOOT_ACQUIRED, &msg18);

    // The inlined constructor's defaults, then overwritten field by field.
    PayloadServerItemTractored tractored;
    tractored.lootID = 0;
    tractored.shipID = 0;
    tractored.tractorEquipID = SUBOBJ_ID_NONE;
    tractored.unitsTaken = 0;
    tractored.lootID = lootObj->GetID();
    tractored.shipID = ship->GetID();
    tractored.tractorEquipID = tractorID;
    tractored.unitsTaken = (unsigned short)take;

    // Every player that sees the ship.
    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(tractored.shipID))
            continue;
        g_ClientInterface->SendServerItemTractored(node->view.GetPlayerID(), tractored);
    }

    // Part of the stack: the rest stays in space.
    if (take != units)
    {
        cl->SetUnits(units - take);
        return;
    }

    // A player's ship in single player keeps its tractor target (CSimple not null-tested).
    if (!(ship->Csimple()->GetOwnerPlayer() != 0 && SinglePlayer()))
    {
        // The CShip narrowing is not null-tested before its m_EquipManager is used.
        CObject* const raw = ship->GetCObject();
        CShip* const shipCobj = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
        CETractor* const tractor = CETractor::Cast(shipCobj->GetMutableEquipManager().FindByID(tractorID));
        if (tractor != nullptr)
            tractor->RemoveTarget(lootObj->GetID());
    }

    unsigned int const shipID = ship->GetID();
    lootObj->Destroy(DESTROY_TRACTORED, shipID);

    cl->SetUnits(0);
}

// FUN_06d0efe0. See StarSystem.h for the map.
void CStarSystem::UseItem(CSrvGameObject* obj, unsigned short equipID, int count)
{
    // The (& 3) narrowing is not null-tested.
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();

    if (ownerPlayer != 0 && g_Players.IsValidShipOwner(ownerPlayer, objID))
        g_Players[ownerPlayer].RemoveEquipment(equipID, count, false);

    // get_id() is called again here.
    PayloadServerUseItem rec;
    rec.objectID = obj->GetID();
    rec.equipID = equipID;
    rec.count = (unsigned short)count;

    for (SystemPlayerNode* node = m_PlayerListHead->next;
         node != m_PlayerListHead; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(rec.objectID))
            continue;
        g_ClientInterface->SendServerUseItem(node->view.GetPlayerID(), rec);
    }
}

// FUN_06d0f0c0; only caller Ship slot_38 (the jettison). OwnerPlayer is read unguarded;
// a player's ship loses the items without the notify. No player skip here.
void CStarSystem::NotifyJettison(CSrvGameObject* obj, unsigned short equipID, int count)
{
    unsigned int const owner = obj->Csimple()->GetOwnerPlayer();
    unsigned int const objID = obj->GetID();
    if (g_Players.IsValidShipOwner(owner, objID))
        g_Players[owner].RemoveEquipment(equipID, count, false);

    JettisonCargoInfo record = {};
    record.objectID = objID;
    record.itemID = equipID;
    record.count = (unsigned int)count;

    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next)
    {
        if (!node->view.IsObjectIDVisible(objID))
            continue;
        g_ClientInterface->SendCommonJettisonCargo(node->view.GetPlayerID(), record);
    }
}

// FUN_06d0f190 (thiscall on the StarSystem).
void CStarSystem::CollectCreatedOwners(unsigned int playerID, std::set<unsigned int>* owners)
{
    SystemPlayerNode* const head = m_PlayerListHead;
    for (SystemPlayerNode* node = head->next; node != head; node = node->next) {
        if (node->view.GetPlayerID() == playerID) {
            node->view.CollectCreatedOwners(owners);
            return;
        }
    }
}

// FUN_06d0f1c0 (thiscall on the StarSystem). Callers CPlayerGroup::AddMember and DelMember.
void CStarSystem::SendGroupChange(unsigned int objID)
{
    SystemPlayerNode* const sentinel = m_PlayerListHead;
    for (SystemPlayerNode* node = sentinel->next; node != sentinel; node = node->next)
        node->view.SendGroupChange(objID);
}
