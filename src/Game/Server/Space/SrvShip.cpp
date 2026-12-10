// CSrvShip, the server wrapper for a ship: creation, per-frame update, zone damage, launch and
// jump-in, throttle and strafe input, jettison of cargo, and formation and follow leaders.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\space\ship.cpp, class Ship.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include <cmath>
#include <windows.h>
#include <cstdlib>
#include "RPC/IClient.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"

// Retail: 0x06d00e80
CSrvShip::CSrvShip()
{
    DockedObjID = 0;
    m_DockExitTimer = 0.0f;
    m_DockInUse = 0;
    m_PendingRequest = nullptr;
    m_JettisonTimer = 0.0f;
    m_PendingBayCloses = 0;
    // The original leaves m_EquipStateData unset; here it starts at null.
    m_EquipStateData = nullptr;
    m_LaunchInvincible = 0;
    m_AccumulatedDamage = 0.0f;
    m_AccumulatedDamageTime = 0.0f;
}

// Retail: 0x06d00f70
CSrvShip::~CSrvShip()
{
    // Drops this ship from the dock-exited ship list.
    ShipForgetDockExited(this);

    // Runs this class's own DestroyNotify.
    DestroyNotify();

    // m_Jettison is destroyed after this body and before ~CSrvEqObj.
}

// Retail: 0x06d01040
bool CSrvShip::Create(Archetype::CRootArchetype* arch)
{
    return CreateOfClass(CObject::CLASS_SHIP, arch);
}

// Retail: 0x06d010a0
bool CSrvShip::Find(unsigned int const& id)
{
    return FindOfClass(CObject::CLASS_SHIP, id);
}

// CheckFuses is CSrvEqObj's, called directly.
// Retail: 0x06d010e0
void CSrvShip::SetEquipState(EquipState const& state)
{
    CSrvEqObj::CheckFuses();
    m_EquipIDs = state.EquipIDs;
    m_EquipStateData = state.Data;
}

// Latched once by m_LaunchInvincible.
// Retail: 0x06d01110
void CSrvShip::ApplyLaunchInvincibility()
{
    if (m_LaunchInvincible != 0)
        return;
    m_LaunchInvincible = 1;
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_LAUNCH;
    cmd.Protect = true;
    cmd.FromPlayers = true;
    cmd.MaxHPLoss = 0.0f;
    SetInvincible(cmd);
}

// Uses m_Object with no class or null test.
// Retail: 0x06d01150
void CSrvShip::TickZoneDamage(float dt)
{
    CObject* const raw = m_Object;
    CSimple* const simple = static_cast<CSimple*>(raw);

    if (IsInvincible())
        return;

    // The zone CSimple::UpdateZones cached; GetDamage is the zone's damage rate.
    Universe::IZone* const zone = simple->GetCurrentZone();
    if (zone != nullptr)
    {
        float const rate = zone->GetDamage();
        if (rate > 0.0f)
        {
            m_AccumulatedDamage = rate * simple->GetZoneImmersion() * dt + m_AccumulatedDamage;
        }
    }

    m_AccumulatedDamageTime = dt + m_AccumulatedDamageTime;

    if (m_AccumulatedDamage == 0.0f)
        return;
    if (m_AccumulatedDamageTime <= 1.0f)
        return;

    float const ratio = m_AccumulatedDamage / static_cast<CEqObj*>(raw)->GetTotalMaxHitPts();
    if (ratio <= 0.01f)
        return;

    DamageList damage;
    damage.Cause = DamageCause::ZONE_DAMAGE;

    ApplyDamageRatio(ratio, damage);
    ApplyDamageList(damage);
    m_AccumulatedDamage = 0.0f;
}

// Mostly through m_Object.
// Retail: 0x06d012e0
bool CSrvShip::ApplyDamageRatio(float ratio, DamageList& damage)
{
    CObject* const raw = m_Object;

    if (ratio > 1.0f)
    {
        // Through Ceqobj(); DamageHull's result is ignored.
        DamageHull(Ceqobj()->GetHitPts(), damage);
        damage.Destroyed = true;
        return true;
    }

    bool anyDestroyed = false;

    if (DamageHull(static_cast<CSimple*>(raw)->GetMaxHitPts() * ratio, damage))
        anyDestroyed = true;

    // Equipment pass only while the list does not say destroyed.
    if (!damage.Destroyed)
    {
        EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
        EquipManager& equipment = static_cast<CEqObj*>(raw)->GetEquipManager();
        for (CEquip* equip = equipment.Traverse(walk); equip != nullptr;
             equip = equipment.Traverse(walk))
        {
            if (DamageEquip(equip, equip->GetMaxHitPoints() * ratio, damage))
                anyDestroyed = true;
        }
    }

    // Re-read.
    if (!damage.Destroyed)
    {
        ArchGrpTraverser walk;
        ArchGroupManager& groups = static_cast<CEqObj*>(raw)->GetArchGroups();
        for (ArchGroup* group = groups.Traverse(walk); group != nullptr;
             group = groups.Traverse(walk))
        {
            // The product is formed on the unrounded max and rounded once.
            if (DamageGroup(group, (float)(group->GetMaxHitPoints() * ratio), damage))
                anyDestroyed = true;
        }
    }

    return anyDestroyed;
}

// Retail: 0x06d01450
bool CSrvShip::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))
        return false;

    if (DockedObjID == 0)
    {
        // The owner player is read through the CSimple cast with no null test;
        // CObject::Update itself goes through m_Object.
        CObject* const raw = m_Object;
        CSimple* simple = ObjectCast<CSimple>(raw, CObject::CLASS_SIMPLE);

        if (simple->GetOwnerPlayer() == 0)
        {
            raw->Update(dt, CObject::NO_SCANNER);
        }
        else if (SinglePlayer() == 0)
        {
            m_Object->Update(dt, CObject::UPDATE_DUMB);
        }
        // else: owned + single player skips CObject::Update.

        TickJettison(dt);
        TickZoneDamage(dt);
        return true;
    }

    // Dock-exit arm: m_Object, no class or null test.
    CObject* const dockedObj = m_Object;
    if (SinglePlayer() != 0)
    {
        if (!static_cast<CShip*>(dockedObj)->HasJumpedOut())
            return true;
        ShipQueueDockExited(this);
        DockedObjID = 0;
        return true;
    }

    // Multiplayer: nothing to do while the CShip is a player's.
    if (static_cast<CShip*>(dockedObj)->IsPlayer())
        return true;

    // Leave unless <= 0.
    m_DockExitTimer -= dt;
    if (!(m_DockExitTimer <= 0.0f))
        return true;

    dockedObj->EnableCollisionsR(true);
    ShipQueueDockExited(this);
    m_DockExitTimer = 0.0f;
    DockedObjID = 0;
    return true;
}

// Retail: 0x06d01550
void CSrvShip::TickJettison(float dt)
{
    if (m_Jettison.Count() == 0)
    {
        if (m_JettisonTimer == 0.0f)
            return;
        // Return while it is still > 0 (or unordered).
        m_JettisonTimer = m_JettisonTimer - dt;
        if (!(m_JettisonTimer <= 0.0f))
            return;
        // The owed bay closes on the raw CShip (CloseBay's float result is
        // dropped).
        while (m_PendingBayCloses > 0)
        {
            static_cast<CShip*>(m_Object)->CloseBay();
            --m_PendingBayCloses;
        }
        m_JettisonTimer = 0.0f;
        return;
    }

    // Only a running timer counts down; clamped to 0 once it is <= 0.
    if (m_JettisonTimer != 0.0f)
    {
        m_JettisonTimer = m_JettisonTimer - dt;
        if (m_JettisonTimer <= 0.0f)
            m_JettisonTimer = 0.0f;
    }
    if (m_JettisonTimer != 0.0f)
        return;
    if (static_cast<CShip*>(m_Object)->GetBayState() != BAY_OPEN)
        return;

    EquipDesc& desc = m_Jettison.Front();

    FLootRecord record;
    record.ID = 0;
    record.Arch = nullptr;
    record.HitPts = 0.0f;
    record.ContentsArch = nullptr;
    record.ContentsHitPts = 0.0f;
    record.Count = 0;
    record.MarkForPlayer = 0;
    record.NameID = 0;
    record.CanAITractor = 1;
    record.Mission = 0;

    record.ID = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc.ArchID);
    record.ContentsArch = contents;
    record.ContentsHitPts = desc.Health * contents->HitPts;
    Archetype::CEquipmentArchetype* const lootArch = contents->GetLootAppearance();
    record.Arch = lootArch;
    // Same nickname -> the contents' hit points, else the loot archetype's own.
    if (lootArch->Nickname.ID == contents->Nickname.ID)
        record.HitPts = record.ContentsHitPts;
    else
        record.HitPts = lootArch->HitPts;

    int const count = desc.Count;
    record.Count = count;

    ComputeJettisonLaunch(&record.Position, &record.Orientation, &record.Velocity);

    // The spin: two rand() draws, each rand() * 2^-15 * 0.8 - 0.4 in double with
    // the float constants widened, stored as a float; the first scales the
    // orientation's column 0, the second its column 2.
    Matrix const& m = record.Orientation;
    float const a = (float)(
        (double)((float)rand() * 3.0517578125e-05f) *
        (double)0.8f - (double)0.4f);
    float const ax = m.e[0][0] * a;
    float const ay = m.e[1][0] * a;
    float const az = m.e[2][0] * a;
    float const b = (float)(
        (double)((float)rand() * 3.0517578125e-05f) *
        (double)0.8f - (double)0.4f);
    record.AngularVelocity = {m.e[0][2] * b + ax, m.e[1][2] * b + ay, m.e[2][2] * b + az};

    GetOwnerSystem()->CreateLoot(GetID(), 1, &record, 1);

    desc.SetCount(count - record.Count);

    // An emptied stack is dropped, and one more bay close is owed.
    if (desc.Count == 0)
    {
        ++m_PendingBayCloses;
        m_Jettison.Erase(m_Jettison.begin());
    }

    m_JettisonTimer = CShip::JETTISON_CLEARANCE_TIME;
}

// m_Object's archetype is read as a CShipArchetype with no test.
// Retail: 0x06d01860
void CSrvShip::ComputeJettisonLaunch(Vector* outPos, Matrix* outOrient, Vector* outVel)
{
    Archetype::CShipArchetype const* const arch =
        static_cast<Archetype::CShipArchetype const*>(m_Object->GetArchetype());

    // Both bay hardpoints (HPBaySurface, HPBayExternal) must exist on the engine
    // instance.
    long surface = 0;
    long external = 0;
    Vector dir;
    if (FindHardpoint(GetIndex(), arch->HPBaySurface.Value, surface) &&
        FindHardpoint(GetIndex(), arch->HPBayExternal.Value, external))
    {
        HardpointPosition(surface, arch->HPBaySurface.Value, outPos, outOrient);
        Vector externalPos;
        HardpointPosition(external, arch->HPBayExternal.Value, &externalPos, nullptr);
        // Exterior minus surface.
        dir.x = externalPos.x - outPos->x;
        dir.y = externalPos.y - outPos->y;
        dir.z = externalPos.z - outPos->z;
    }
    else
    {
        // The raw object's position and orientation; minus column 1.
        *outPos = m_Object->GetPosition();
        *outOrient = m_Object->GetOrientation();
        dir = {-outOrient->e[0][1], -outOrient->e[1][1], -outOrient->e[2][1]};
    }

    *outVel = dir;

    // 0.75 to 1.25 times g_JettisonedCargoVelocity, in double.
    double const speed =
        ((double)((float)rand() * 3.0517578125e-05f) * 0.5 + 0.75) *
        (double)g_JettisonedCargoVelocity;
    // The scale speed / |outVel| is stored as a float.
    double const length = sqrt(
        ((double)outVel->x * outVel->x + (double)outVel->y * outVel->y) +
        (double)outVel->z * outVel->z);
    float const scale = (float)(speed / length);
    outVel->x = scale * outVel->x;
    outVel->y = scale * outVel->y;
    outVel->z = scale * outVel->z;

    Vector const velocity = GetVelocity();
    outVel->x = velocity.x + outVel->x;
    outVel->y = velocity.y + outVel->y;
    outVel->z = velocity.z + outVel->z;
}

// Retail: 0x06d01c30
unsigned short CSrvShip::AllocateEquipID()
{
    // No null test on the CSimple, as in the original.
    if (Csimple()->GetOwnerPlayer() != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\ship.cpp", 0x1e5,
              "Ship::allocate_equip_id (): Player tried to allocate id!");
        return SUBOBJ_ID_NONE;
    }
    return m_EquipIDs.CreateEquipID();
}

// ---------------------------------------------------------------------------
// CSrvShip's CSrvGameObject / CSrvEqObj overrides and its IObjAffect methods.
// ---------------------------------------------------------------------------

// CSrvGameObject's body is called directly.
// Retail: 0x06d01a60
void CSrvShip::EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms)
{
    CSrvGameObject::EnterSystem(sys, parms);
    DockedObjID = 0;
}

// The owner player is read unguarded; CSrvEqObj's body is called directly.
// Retail: 0x06d01a10
void CSrvShip::ApplyDamageList(DamageList& damage)
{
    if (damage.Cause == DamageCause::CRUISE_DISRUPTER && Csimple()->GetOwnerPlayer() == 0)
        ToggleCruise(false, true, 0);
    CSrvEqObj::ApplyDamageList(damage);
}

// CSrvEqObj's body is called directly and its result returned on every path.
// When g_DeathCommFuse is lit, every follower in CShip's formation and follow
// lists that is not a player gets EVENT_OBJECT_DYING with this ship's id: "my
// leader's death fuse is lit". The CEqObj cast of the follower is not tested
// before GetBehaviorInterface.
// Retail: 0x06d01a90
bool CSrvShip::LightFuse(unsigned int sourceID, IDString const& fuseID,
                      unsigned short subObjID, float atT, float lifetime)
{
    bool const lit = CSrvEqObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID.ID != g_DeathCommFuse.ID)
        return lit;

    // m_Object as CShip, no test.
    CShip* const raw = static_cast<CShip*>(m_Object);

    // The entry is read again for the Cobject() call, and the ship's own id is
    // fetched per follower.
    auto notifyFollower = [this](ObjRWWatcher const& entry)
    {
        IObjRW* const follower = entry.Get();
        if (follower == nullptr)
            return;
        if (follower->IsPlayer())
            return;
        IObjRW* const followerAgain = entry.Get();
        CObject* const followerObj = const_cast<CObject*>(followerAgain->Cobject());
        CEqObj* const followerEqObj = ObjectCast<CEqObj>(followerObj, CObject::CLASS_SHIP);
        IBehaviorManager* const behavior = followerEqObj->GetBehaviorInterface();
        if (behavior == nullptr)
            return;
        unsigned int leaderID = GetID();
        BehaviorManagerEvent fuseEvent;
        fuseEvent.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        fuseEvent.Data = &leaderID;
        behavior->OnEvent(&fuseEvent);
    };

    // The end of each vector is re-read after every entry.
    for (std::vector<ObjRWWatcher>::const_iterator entry = raw->GetFormationFollowerSlots().begin();
         entry != raw->GetFormationFollowerSlots().end(); ++entry)
        notifyFollower(*entry);
    for (std::vector<ObjRWWatcher>::const_iterator entry = raw->GetFollowFollowerSlots().begin();
         entry != raw->GetFollowFollowerSlots().end(); ++entry)
        notifyFollower(*entry);
    return lit;
}

// CSrvEqObj's body directly, then every queued jettison item appended.
// Retail: 0x06d01c90
void CSrvShip::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    CSrvEqObj::CollectDroppableEquip(out);
    for (std::list<EquipDesc>::const_iterator it = m_Jettison.begin();
         it != m_Jettison.end(); ++it)
        out.push_back(*it);
}

// A m_PendingRequest hears the result first and is dropped when it answers
// false; with none, the client is told (owner player read unguarded) and
// m_DockInUse becomes
// (requestType == REQUEST_EVENT_DOCK && response == DOCK_HOST_RESPONSE_BUSY).
// Retail: 0x06d01e80
void CSrvShip::RequestReturned(int requestType, int response, int extra)
{
    if (m_PendingRequest != nullptr)
    {
        if (!m_PendingRequest->OnResult(requestType, response, extra))
        {
            m_PendingRequest = nullptr;
            m_DockInUse = 0;
        }
        return;
    }
    unsigned int ownerPlayer = Csimple()->GetOwnerPlayer();
    unsigned int const id = GetID();
    g_ClientInterface->SendServerRequestReturned(ownerPlayer, id, requestType, response, extra);
    m_DockInUse = 0;
    if (requestType == REQUEST_EVENT_DOCK && response == DOCK_HOST_RESPONSE_BUSY)
        m_DockInUse = 1;
}

// Retail: 0x06d01f30
int CSrvShip::SetThrottle(float throttle)
{
    static_cast<CShip*>(m_Object)->SetThrottle(throttle);
    return 0;
}

// Retail: 0x06d01f50
int CSrvShip::SetAxisThrottle(Vector const& axisThrottle)
{
    static_cast<CShip*>(m_Object)->SetAxisThrottle(axisThrottle);
    return 0;
}

// Retail: 0x06d01f70
int CSrvShip::SetNudgeVec(Vector const& nudgeVec)
{
    static_cast<CShip*>(m_Object)->SetNudgeVec(nudgeVec);
    return 0;
}

// Strafing switches an inactive engine on first. Always returns 0.
// Retail: 0x06d01f90
int CSrvShip::SetStrafeDir(StrafeDir dir)
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    if (raw->GetStrafeDir() == dir)
        return 0;
    CEquip* const engine = raw->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
    // The original switches the engine on without a null test; here a ship without one
    // skips the switch.
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short const engineID = engine->GetID();
        ToggleItem(&engineID, true, 0);
    }
    static_cast<CShip*>(m_Object)->SetStrafeDir(dir);
    return 0;
}

// Lifts the launch grant ApplyLaunchInvincibility made and
// sends LAUNCH_COMPLETE to the controller.
// Retail: 0x06d02000
int CSrvShip::LaunchComplete(unsigned baseObjID)
{
    if (m_LaunchInvincible == 0)
        return 0;

    m_LaunchInvincible = 0;
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_LAUNCH;
    cmd.Protect = false;
    cmd.FromPlayers = false;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    pub::Controller::LaunchCompleteMessage msg;
    msg.BaseObjID = baseObjID;
    msg.ShipID = GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::LAUNCH_COMPLETE, &msg);
    return 0;
}

// Sends JUMP_IN_COMPLETE to the controller, then lifts the
// INVINCIBILITY_DOCKING grant.
// Retail: 0x06d02070
int CSrvShip::JumpInComplete(unsigned systemID)
{
    pub::Controller::JumpInCompleteMessage msg;
    msg.SystemID = systemID;
    msg.ShipID = GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::JUMP_IN_COMPLETE, &msg);
    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_DOCKING;
    cmd.Protect = false;
    cmd.FromPlayers = false;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// The jettison request. CARGO_JETTISONED goes to the controller first; a stack
// in a cargo pod is dropped by destroying the pod (LOOT fate,
// CARGO_POD_JETTISON cause); otherwise the desc is queued for the bay, the bay
// opened (its float result dropped), and the system told.
// Retail: 0x06d020d0
int CSrvShip::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    (void)sourceClient;   // retail never reads the third argument
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    CECargo* const cargo =
        CECargo::Cast(static_cast<CEqObj*>(m_Object)->GetEquipManager().FindByID(equipID));
    if (cargo == nullptr)
        return -2;

    // Unsigned min.
    unsigned int amount = (unsigned int)count;
    if (!(amount < cargo->GetCount()))
        amount = cargo->GetCount();

    pub::Controller::CargoJettisonedMessage msg;
    msg.ShipID = GetID();
    msg.EquipID = equipID;
    msg.Field_0x06 = 0;
    msg.GoodID = Arch2Good(cargo->EquipArch()->GetID());
    msg.Count = amount;
    Server_ControllerDispatch(0, pub::Controller::Message::CARGO_JETTISONED, &msg);

    CEquip* const pod = cargo->GetCargoPod();
    if (pod != nullptr)
    {
        // InflictorOwner is read through the unguarded CSimple cast.
        DamageList damage;
        damage.Destroyed = false;
        damage.Cause = DamageCause::CARGO_POD_JETTISON;
        damage.InflictorID = GetID();
        damage.InflictorOwner = Csimple()->GetOwnerPlayer();
        DestroyEquip(pod, DamageEntry::SubObjFate::LOOT, damage);
        ApplyDamageList(damage);
        return 0;
    }

    EquipDesc desc;
    if (!cargo->GetEquipDesc(desc))
        return -5;
    desc.SetCount((int)amount);

    m_Jettison.Add(desc);

    static_cast<CShip*>(m_Object)->OpenBay();
    if (!SinglePlayer())
        cargo->RemoveFromStack(amount);
    GetOwnerSystem()->NotifyJettison(this, equipID, (int)amount);
    return 0;
}

// Single player with a source client goes straight to the notification
// (NotifySetTarget with SUBOBJ_ID_NONE as the equip); the server's own
// unchanged request is not announced.
// Retail: 0x06d02340
int CSrvShip::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!(SinglePlayer() && sourceClient != 0))
    {
        bool changed = false;
        CShip* const raw = static_cast<CShip*>(m_Object);
        if (raw->GetTarget() != target || raw->GetSubTarget() != subTarget)
        {
            changed = true;
            raw->SetTarget(target);
            raw->SetSubTarget(subTarget);
        }
        if (sourceClient == 0 && !changed)
            return 0;
    }

    unsigned int const id = GetID();
    GetOwnerSystem()->NotifySetTarget(id, SUBOBJ_ID_NONE, target, subTarget, sourceClient);
    return 0;
}

// Engaging cruise from the server switches the thrusters off first. Announced
// through NotifyCruise.
// Retail: 0x06d02410
int CSrvShip::ToggleCruise(bool engage, bool instant, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!(SinglePlayer() && sourceClient != 0))
    {
        bool changed = false;
        CEEngine* const engine =
            CEEngine::Cast(static_cast<CEqObj*>(m_Object)->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        // The original uses the engine without a null test; here a ship without one is
        // refused.
        if (engine == nullptr)
            return -5;
        if (engine->GetCruiseActive() != (unsigned char)engage)
        {
            changed = true;
            if (engage && sourceClient == 0)
                ToggleThrusters(false, 0);
            engine->EngageCruise(engage, instant);
        }
        if (sourceClient == 0 && !changed)
            return 0;
    }

    unsigned int const id = GetID();
    GetOwnerSystem()->NotifyCruise(id, engage, instant, sourceClient);
    return 0;
}

// The server's own request to activate is refused (-5) under cruise and
// switches an inactive engine on. Announced through NotifyThrusters.
// Retail: 0x06d02500
int CSrvShip::ToggleThrusters(bool activate, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;
    int const result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!(SinglePlayer() && sourceClient != 0))
    {
        bool changed = false;
        CEqObj* const raw = static_cast<CEqObj*>(m_Object);
        CEquip* const engine = raw->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
        // The original uses the engine without a null test; here a ship without one is
        // refused.
        if (engine == nullptr)
            return -5;
        unsigned char const cruiseActive = static_cast<CEEngine*>(engine)->GetCruiseActive();
        bool const engineActive = engine->IsActive();
        if (sourceClient == 0 && activate)
        {
            if (cruiseActive != 0)
                return -5;
            if (!engineActive)
            {
                unsigned short const engineID = engine->GetID();
                ToggleItem(&engineID, true, 0);
            }
        }

        EquipTraverser walk(EQUIP_TYPE_THRUSTER);
        for (CEquip* thruster = raw->GetEquipManager().Traverse(walk); thruster != nullptr;
             thruster = raw->GetEquipManager().Traverse(walk))
        {
            if (thruster->IsActive() != activate)
            {
                changed = true;
                thruster->Activate(activate);
            }
        }
        if (sourceClient == 0 && !changed)
            return result;
    }

    unsigned int const id = GetID();
    GetOwnerSystem()->NotifyThrusters(id, activate, sourceClient);
    return result;
}

// m_PendingRequest and m_DockInUse are set before the type is looked at; an
// unknown type clears m_DockInUse but m_PendingRequest keeps the callback. For
// a dock request the original leaves the padding after NoTimeout unset; here it
// is zeroed. Every path returns 0.
// Retail: 0x06d02670
int CSrvShip::RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                  int flag, CRequestCB* callback)
{
    if (m_DockInUse != 0)
        return 0;
    m_PendingRequest = callback;
    m_DockInUse = 1;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        // Value-initialised, so that the padding after NoTimeout is zero as well.
        pub::Controller::DockRequestMessage msg = pub::Controller::DockRequestMessage();
        msg.ShipID = GetID();
        msg.DockTargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        msg.NoTimeout = (flag == 1);
        Server_ControllerDispatch(0, pub::Controller::Message::DOCK_REQUEST, &msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_FORMATION)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        Server_ControllerDispatch(0, pub::Controller::Message::FORMATION_REQUEST, &msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_TRADELANE)
    {
        pub::Controller::TradelaneRequestMessage msg;
        msg.ShipID = GetID();
        msg.RingID = *targetID;
        msg.EndRingID = *secondID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_REQUEST, &msg);
        return 0;
    }
    m_DockInUse = 0;
    return 0;
}

// Every path ends by lifting the INVINCIBILITY_DOCKING grant.
// Retail: 0x06d027a0
int CSrvShip::RequestCancel(int requestType, unsigned const* targetID, int arg3)
{
    m_PendingRequest = nullptr;
    m_DockInUse = 0;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        pub::Controller::DockCancelMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        msg.Field_0x08 = (unsigned int)arg3;
        Server_ControllerDispatch(0, pub::Controller::Message::DOCK_CANCEL, &msg);
    }
    else if (requestType == REQUEST_EVENT_FORMATION)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::FORMATION_LEAVE, &msg);
    }
    else if (requestType == REQUEST_EVENT_TRADELANE)
    {
        pub::Controller::ShipRequestMessage msg;
        msg.ShipID = GetID();
        msg.TargetID = *targetID;
        msg.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_RELEASE, &msg);
    }

    Invincibility cmd = {};
    cmd.Type = INVINCIBILITY_DOCKING;
    cmd.Protect = false;
    cmd.FromPlayers = false;
    cmd.MaxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// entranceRing is not null-tested; announced through NotifyGoTradelane.
// Retail: 0x06d028c0
int CSrvShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                       bool fastExit, float speed)
{
    if (static_cast<CShip*>(m_Object)->GoTradelane(entranceRing, exitRing, this, fastExit, speed) != 0)
        return -5;
    unsigned int const exitID = (exitRing != nullptr) ? exitRing->GetID() : 0;
    unsigned int const entranceID = entranceRing->GetID();
    unsigned int const shipID = GetID();
    GetOwnerSystem()->NotifyGoTradelane(shipID, entranceID, exitID, fastExit, speed);
    return 0;
}

// The exit ring is read before the entrance ring; announced through
// NotifyStopTradelane.
// Retail: 0x06d02880
int CSrvShip::StopTradelane()
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->StopTradelane();
    unsigned int const exitID = raw->GetTradelaneExitRing();
    unsigned int const entranceID = static_cast<CShip*>(m_Object)->GetTradelaneEntranceRing();
    unsigned int const shipID = GetID();
    GetOwnerSystem()->NotifyStopTradelane(shipID, entranceID, exitID);
    return 0;
}

// Written into the raw CShip, untested; then the same client update as
// SetFormationLeader.
// Retail: 0x06d02940
int CSrvShip::SetFormationOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->FormationOffset = offset;
    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (owner == 0)
        return 0;

    IObjRW* leader = nullptr;
    GetFormationLeader(leader);
    unsigned int const leaderID = (leader != nullptr) ? leader->GetID() : 0;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return 0;
}

// A player's ship (owner player read unguarded) then tells its client the new
// leader and offset.
// Retail: 0x06d029c0
int CSrvShip::SetFormationLeader(IObjRW* leader)
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->SetFormationLeader(leader);

    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (owner == 0)
        return 0;

    Vector offset;
    GetFormationOffset(offset);
    unsigned int const leaderID = (leader != nullptr) ? leader->GetID() : 0;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return 0;
}

// This and the formation and follow forwarders below return the CShip method's
// FormationRtype (or count).
// Retail: 0x06d02a50
int CSrvShip::AddFormationFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->AddFormationFollower(follower);
}

// Retail: 0x06d02a80
int CSrvShip::SetFollowOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->SetFollowOffset(offset);
    return 0;
}

// Retail: 0x06d02a60
int CSrvShip::RemoveFormationFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->RemoveFormationFollower(follower);
}

// Retail: 0x06d02a70
int CSrvShip::GetFormationFollowerCount()
{
    return static_cast<CShip*>(m_Object)->GetFormationFollowerCount();
}

// Retail: 0x06d02ac0
int CSrvShip::AddFollowFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->AddFollowFollower(follower);
}

// Retail: 0x06d02ad0
int CSrvShip::RemoveFollowFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->RemoveFollowFollower(follower);
}

// Retail: 0x06d02aa0
int CSrvShip::SetFollowLeader(IObjRW* leader)
{
    static_cast<CShip*>(m_Object)->SetFollowLeader(leader);
    return 0;
}

// Retail: 0x06d02ae0
int CSrvShip::GetData(void const*& outData) const
{
    outData = m_EquipStateData;
    return 0;
}
