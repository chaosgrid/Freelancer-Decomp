// Ship, the server wrapper for a ship: creation, per-frame update, zone damage, launch and
// jump-in, throttle and strafe input, jettison of cargo, and formation and follow leaders.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\space\ship.cpp, class Ship.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "Server/Controller.h"
#include "Common/CmnMisc.h"    // SUBOBJ_ID_NONE (Ship::AllocateEquipID)
#include "DACOM/DACOM.h"          // FDUMP (Ship::AllocateEquipID)
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"      // CFLIDMaker (Ship::TickJettison)
#include "Common/Universe.h" // Universe::IZone (CSimple::m_CurrentZone)
#include <cmath>
#include <windows.h>
#include <cstdlib>   // rand (Ship::TickJettison / ComputeJettisonLaunch)
#include "RPC/IClient.h"   // IClient (Ship::RequestReturned / set_formation_*)
#include "Common/INIReader.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "Server/Pub.h"           // Players, Server_BroadcastGroupControl (EqObj::destroy)
#include "../ServerInternal.h"

// ---------------------------------------------------------------------------
// Ship -- .text:06d00e80 / create .text:06d01040
// ---------------------------------------------------------------------------

// .text:06d00e80. The Jettison EquipDescList (+0xA0..+0xA8) is built before
// this body and the EquipIdMaker at +0xC4 last. See SrvGameObject.h for the
// layout.
CSrvShip::CSrvShip()
{
    m_DockedObjID = 0;
    m_DockExitTimer = 0.0f;
    m_DockInUse = 0;
    m_PendingRequest = nullptr;
    m_JettisonTimer = 0.0f;
    m_PendingBayCloses = 0;
    // Deviation: retail's constructor never writes +0xB4; zeroed here anyway.
    m_EquipStateData = nullptr;
    m_LaunchInvincible = 0;
    m_AccumulatedDamage = 0.0f;
    m_AccumulatedDamageTime = 0.0f;
}

// .text:06d00f70. When reading that listing: it is reached through the CBase
// vtable at Ship+0x0C, so its ECX is `object + 0x0C` and every offset in it is
// 0x0C LOW ([ESI+0x98] / [ESI+0x9c] are Ship+0xA4 / +0xA8, the jettison list's
// sentinel and size -- not m_DockInUse and m_PendingRequest).
CSrvShip::~CSrvShip()
{
    // FUN_06d00180: drop this ship from the dock-exited ship list.
    ShipForgetDockExited(this);

    // Through the just re-stamped Ship vtable, i.e. this class's own.
    DestroyNotify();

    // The Jettison member's destructor (the inlined EquipDescList one) runs
    // after this body and before ~EqObj.
}

// .text:06d01040.
bool CSrvShip::Create(Archetype::CRootArchetype* arch)
{
    return CreateOfClass(CObject::CLASS_SHIP, arch);
}

// .text:06d010a0.
bool CSrvShip::Find(unsigned int const& id)
{
    return FindOfClass(CObject::CLASS_SHIP, id);
}

CShip* CSrvShip::Cship() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SHIP))
        return nullptr;
    return static_cast<CShip*>(obj);
}

// FUN_06d010e0. CheckFuses is the EqObj body FUN_06ce7d00, called directly.
void CSrvShip::SetEquipState(EquipState const& state)
{
    CSrvEqObj::CheckFuses();
    m_EquipIDs = state.equipIDs;
    m_EquipStateData = state.data;
}

// FUN_06d01110. Latched once by +0xb8.
void CSrvShip::ApplyLaunchInvincibility()
{
    if (m_LaunchInvincible != 0)
        return;
    m_LaunchInvincible = 1;
    Invincibility cmd = {};
    cmd.type = 1;
    cmd.protect = true;
    cmd.fromPlayers = true;
    cmd.maxHPLoss = 0.0f;
    SetInvincible(cmd);
}

// FUN_06d01150. Uses the raw CBase::Object with no class or null test.
void CSrvShip::TickZoneDamage(float dt)
{
    CObject* const raw = m_Object;
    CSimple* const simple = static_cast<CSimple*>(raw);

    if (IsInvincible())
        return;

    // The zone CSimple::update_zones cached (+0xa4); GetDamage is Common
    // .text:0633ad80, the zone's damage rate (+0x60).
    Universe::IZone* const zone = simple->m_CurrentZone;
    if (zone != nullptr)
    {
        float const rate = zone->GetDamage();
        if (rate > 0.0f)
        {
            m_AccumulatedDamage = rate * simple->m_ZoneImmersion * dt + m_AccumulatedDamage;
        }
    }

    m_AccumulatedDamageTime = dt + m_AccumulatedDamageTime;

    if (m_AccumulatedDamage == 0.0f)
        return;
    if (m_AccumulatedDamageTime <= 1.0f)                 // .rdata:06d67088
        return;

    // CEqObj::get_total_max_hit_pts (Common CShip vt +0xd4) on the raw object.
    float const ratio = m_AccumulatedDamage / static_cast<CEqObj*>(raw)->GetTotalMaxHitPts();
    if (ratio <= 0.01f)                                // .rdata:06d6708c
        return;

    // Retail builds the list inline and stores the cause directly. Cause 8 has
    // no name in DamageCause (DamageList.h names 0..5 only).
    DamageList damage;
    damage.m_Cause = DamageCause::ZONE_DAMAGE;

    ApplyDamageRatio(ratio, damage);             // FUN_06d012e0
    ApplyDamageList(damage);                     // vt +0x188
    m_AccumulatedDamage = 0.0f;
}

// FUN_06d012e0. Mostly through the raw CBase::Object.
bool CSrvShip::ApplyDamageRatio(float ratio, DamageList& damage)
{
    CObject* const raw = m_Object;

    if (ratio > 1.0f)                              // .rdata:06d65520
    {
        // Through ceqobj() (FUN_06ce6870); DamageHull's result is ignored.
        DamageHull(Ceqobj()->GetHitPts(), damage);
        damage.m_Destroyed = true;
        return true;
    }

    bool anyDestroyed = false;

    if (DamageHull(static_cast<CSimple*>(raw)->GetMaxHitPts() * ratio, damage))
        anyDestroyed = true;

    // Equipment pass only while the list does not say destroyed.
    if (!damage.m_Destroyed)
    {
        EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
        EquipManager& equipment = static_cast<CEqObj*>(raw)->m_EquipManager;
        for (CEquip* equip = equipment.Traverse(walk); equip != nullptr;
             equip = equipment.Traverse(walk))
        {
            if (DamageEquip(equip, equip->GetMaxHitPoints() * ratio, damage))
                anyDestroyed = true;
        }
    }

    // Re-read.
    if (!damage.m_Destroyed)
    {
        ArchGrpTraverser walk;
        ArchGroupManager& groups = static_cast<CEqObj*>(raw)->m_ArchGroups;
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

// LAB_06d01450 -- Ship vtable +0x16c.
bool CSrvShip::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))                                     // FUN_06ce7e20
        return false;

    if (m_DockedObjID == 0)
    {
        // OwnerPlayer is read through the (& 3) narrowing with NO null test;
        // CObject::update itself goes through the raw Object.
        CObject* const raw = m_Object;
        CSimple* simple = ObjectCast<CSimple>(raw, CObject::CLASS_SIMPLE);

        if (simple->m_OwnerPlayer == 0)
        {
            raw->Update(dt, CObject::NO_SCANNER);
        }
        else if (SinglePlayer() == 0)
        {
            m_Object->Update(dt, CObject::UPDATE_DUMB);
        }
        // else: owned + single player skips CObject::update.

        TickJettison(dt);
        TickZoneDamage(dt);
        return true;
    }

    // Dock-exit arm: the raw CBase::Object, no class or null test.
    CObject* const dockedObj = m_Object;
    if (SinglePlayer() != 0)
    {
        // CShip::m_JumpedOut (+0x214).
        if (!static_cast<CShip*>(dockedObj)->HasJumpedOut())
            return true;
        ShipQueueDockExited(this);                                 // FUN_06d00130
        m_DockedObjID = 0;
        return true;
    }

    // MP: bail while retail CShip+0x2bd (m_IsPlayer) is set.
    if (static_cast<CShip*>(dockedObj)->IsPlayer())
        return true;

    // Leave unless <= 0.
    m_DockExitTimer -= dt;
    if (!(m_DockExitTimer <= 0.0f))
        return true;

    dockedObj->EnableCollisionsR(true);
    ShipQueueDockExited(this);
    m_DockExitTimer = 0.0f;
    m_DockedObjID = 0;
    return true;
}

// FUN_06d01550.
void CSrvShip::TickJettison(float dt)
{
    if (m_Jettison.m_Items.size() == 0)
    {
        if (m_JettisonTimer == 0.0f)
            return;
        // Return while it is still > 0 (or unordered).
        m_JettisonTimer = m_JettisonTimer - dt;
        if (!(m_JettisonTimer <= 0.0f))
            return;
        // The owed bay closes on the raw CShip (close_bay's float result is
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
    // The raw CShip's BayState (+0x2ac) must be 2.
    if (static_cast<CShip*>(m_Object)->GetBayState() != BAY_OPEN)
        return;

    EquipDesc& desc = m_Jettison.m_Items.front();

    FLootRecord record;
    record.id = 0;
    record.arch = nullptr;
    record.hitPts = 0.0f;
    record.contentsArch = nullptr;
    record.contentsHitPts = 0.0f;
    record.count = 0;
    record.markForPlayer = 0;
    record.nameID = 0;
    record.canAITractor = 1;
    record.mission = 0;

    // AllocateObjectID is inlined in retail.
    record.id = FLIDMaker::GetInstance()->AllocateObjectID();

    Archetype::CEquipmentArchetype* const contents = Archetype::GetEquipment(desc.m_ArchID);
    record.contentsArch = contents;
    record.contentsHitPts = desc.m_Health * contents->m_HitPts;
    Archetype::CEquipmentArchetype* const lootArch = contents->GetLootAppearance();
    record.arch = lootArch;
    // Same nickname -> the contents' hit points, else the loot archetype's own.
    if (lootArch->m_Nickname.m_ID == contents->m_Nickname.m_ID)
        record.hitPts = record.contentsHitPts;
    else
        record.hitPts = lootArch->m_HitPts;

    int const count = desc.m_Count;
    record.count = count;

    ComputeJettisonLaunch(&record.position, &record.orientation, &record.velocity);   // FUN_06d01860

    // The spin: two rand() draws, each rand() * 2^-15 (.rdata:06d656b8) *
    // (double)0.8f (.rdata:06d656b0) - (double)0.4f (.rdata:06d656a8), stored
    // as a float; the first scales the orientation's column 0, the second its
    // column 2.
    Matrix const& m = record.orientation;
    float const a = (float)(
        (double)((float)rand() * 3.0517578125e-05f) *
        (double)0.8f - (double)0.4f);
    float const ax = m.e[0][0] * a;
    float const ay = m.e[1][0] * a;
    float const az = m.e[2][0] * a;
    float const b = (float)(
        (double)((float)rand() * 3.0517578125e-05f) *
        (double)0.8f - (double)0.4f);
    record.angularVelocity = {m.e[0][2] * b + ax, m.e[1][2] * b + ay, m.e[2][2] * b + az};

    m_OwnerSystem->CreateLoot(GetID(), 1, &record, 1);   // FUN_06d08a40

    desc.SetCount(count - record.count);

    // An emptied stack is dropped, and one more bay close is owed.
    if (desc.m_Count == 0)
    {
        ++m_PendingBayCloses;
        m_Jettison.m_Items.erase(m_Jettison.m_Items.begin());
    }

    m_JettisonTimer = CShip::JETTISON_CLEARANCE_TIME;
}

// FUN_06d01860. The raw CBase::Object's archetype (+0x88) is read as
// Archetype::Ship with no test.
void CSrvShip::ComputeJettisonLaunch(Vector* outPos, Matrix* outOrient, Vector* outVel)
{
    Archetype::CShipArchetype const* const arch =
        static_cast<Archetype::CShipArchetype const*>(m_Object->m_Archetype);

    // Both bay hardpoints (m_HPBaySurface +0xe0, m_HPBayExternal +0xe4) must exist
    // on the engine instance.
    long surface = 0;
    long external = 0;
    Vector dir;
    if (FindHardpoint(GetIndex(), arch->m_HPBaySurface.m_Value, surface) &&
        FindHardpoint(GetIndex(), arch->m_HPBayExternal.m_Value, external))
    {
        HardpointPosition(surface, arch->m_HPBaySurface.m_Value, outPos, outOrient);
        Vector externalPos;
        HardpointPosition(external, arch->m_HPBayExternal.m_Value, &externalPos, nullptr);
        // Exterior minus surface.
        dir.x = externalPos.x - outPos->x;
        dir.y = externalPos.y - outPos->y;
        dir.z = externalPos.z - outPos->z;
    }
    else
    {
        // The raw object's position and orientation; minus column 1.
        *outPos = m_Object->m_WorldPosition;
        *outOrient = m_Object->m_Orientation;
        dir = {-outOrient->e[0][1], -outOrient->e[1][1], -outOrient->e[2][1]};
    }

    *outVel = dir;

    // Doubles .rdata:06d656d8 / .rdata:06d656d0.
    double const speed =
        ((double)((float)rand() * 3.0517578125e-05f) * 0.5 + 0.75) *
        (double)g_JettisonedCargoVelocity;
    // The scale Speed / |OutVel| is stored as a float.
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

// .text:06d01c30.
unsigned short CSrvShip::AllocateEquipID()
{
    // No null test on the guarded CSimple in retail.
    if (Csimple()->m_OwnerPlayer != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\space\\ship.cpp", 0x1e5,
              "Ship::allocate_equip_id (): Player tried to allocate id!");
        return SUBOBJ_ID_NONE;
    }
    // A tail jump into EquipIdMaker::CreateEquipID on this + 0xc4.
    return m_EquipIDs.CreateEquipID();
}

// ---------------------------------------------------------------------------
// Ship's GameObject / EqObj overrides and its IObjAffect table. In every
// IObjAffect body retail runs with ECX = the IObjAffect sub-object (this + 4),
// so `[ECX+0xc]` is the raw CBase::Object (+0x10), `[ECX+0x24]` is m_OwnerSystem
// (+0x28) and `ECX - 4` is the wrapper; the port's `this` is the wrapper itself.
// ---------------------------------------------------------------------------

// .text:06d01a60. GameObject's body (FUN_06cee6e0) is called directly.
void CSrvShip::EnterSystem(CStarSystem* sys, PhySys::CreateParms const* parms)
{
    CSrvGameObject::EnterSystem(sys, parms);
    m_DockedObjID = 0;
}

// .text:06d01a10. OwnerPlayer is read unguarded; the EqObj body (FUN_06ceb330)
// is called directly.
void CSrvShip::ApplyDamageList(DamageList& damage)
{
    if (damage.m_Cause == DamageCause::CRUISE_DISRUPTER && Csimple()->m_OwnerPlayer == 0)
        ToggleCruise(false, true, 0);
    CSrvEqObj::ApplyDamageList(damage);
}

// .text:06d01a90. The EqObj body (FUN_06cec4d0) is called directly and its
// result returned on every path. When DEATH_COMM_FUSE is lit, every follower
// in CShip's formation (+0x1d4) and follow (+0x1f8) lists that is not a player
// gets behavior event 7 with this ship's id: "my leader's death fuse is lit".
// The (& 0x503) narrowing of the follower is NOT tested before
// get_behavior_interface.
bool CSrvShip::LightFuse(unsigned int sourceID, IDString const& fuseID,
                      unsigned short subObjID, float atT, float lifetime)
{
    bool const lit = CSrvEqObj::LightFuse(sourceID, fuseID, subObjID, atT, lifetime);
    if (!lit)
        return lit;
    if (fuseID.m_ID != g_DeathCommFuse.m_ID)
        return lit;

    // Raw CBase::Object as CShip, no test.
    CShip* const raw = static_cast<CShip*>(m_Object);

    // Retail repeats this body for both loops. *Entry is read again for the
    // cobject() call, and the ship's own id is fetched per follower.
    auto notifyFollower = [this](ObjRWWatcher const& entry)
    {
        // W != 0 -> W - 8, tested for 0 (CShip's typed watcher, Ship.h).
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
        // IBehaviorManager slot 0 (Common LAB_062d3f90).
        unsigned int leaderID = GetID();
        BehaviorManagerEvent fuseEvent;
        fuseEvent.type = BehaviorManagerEvent::EVENT_OBJECT_DYING;
        fuseEvent.data = &leaderID;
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

// .text:06d01c90: the EqObj body (FUN_06ce8510) directly, then every queued
// jettison item appended.
void CSrvShip::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    CSrvEqObj::CollectDroppableEquip(out);
    for (std::list<EquipDesc>::const_iterator it = m_Jettison.m_Items.begin();
         it != m_Jettison.m_Items.end(); ++it)
        out.push_back(*it);
}

// FUN_06d01e80. A m_PendingRequest (+0x9c) hears the result first (vtable slot
// 0) and is dropped when it answers false; with none, the client is told
// (IClient +0x14c, OwnerPlayer read unguarded) and m_DockInUse (+0x98) becomes
// (RequestType == 0 && Response == 3).
void CSrvShip::RequestReturned(int requestType, int response, int arg3)
{
    if (m_PendingRequest != nullptr)
    {
        if (!m_PendingRequest->OnResult(requestType, response, arg3))
        {
            m_PendingRequest = nullptr;
            m_DockInUse = 0;
        }
        return;
    }
    unsigned int ownerPlayer = Csimple()->m_OwnerPlayer;
    unsigned int const id = GetID();
    g_ClientInterface->SendServerRequestReturned(ownerPlayer, id, requestType, response, arg3);
    m_DockInUse = 0;
    if (requestType == REQUEST_EVENT_DOCK && response == DOCK_HOST_RESPONSE_BUSY)
        m_DockInUse = 1;
}

// .text:06d01f30.
int CSrvShip::SetThrottle(float throttle)
{
    static_cast<CShip*>(m_Object)->SetThrottle(throttle);
    return 0;
}

// .text:06d01f50: retail CShip+0x230 is the CSteering.
int CSrvShip::SetAxisThrottle(Vector const& axisThrottle)
{
    static_cast<CShip*>(m_Object)->SetAxisThrottle(axisThrottle);
    return 0;
}

// .text:06d01f70.
int CSrvShip::SetNudgeVec(Vector const& nudgeVec)
{
    static_cast<CShip*>(m_Object)->SetNudgeVec(nudgeVec);
    return 0;
}

// FUN_06d01f90. Strafing switches an inactive engine (type 0x20000, used
// untested in retail) on first. Always returns 0.
int CSrvShip::SetStrafeDir(StrafeDir dir)
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    if (raw->GetStrafeDir() == dir)
        return 0;
    CEquip* const engine = raw->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE);
    // Retail switches the engine on without testing it (06d01f90); the port has nothing to
    // switch on for a ship without one.
    if (engine != nullptr && !engine->IsActive())
    {
        unsigned short const engineID = engine->GetID();
        ToggleItem(&engineID, true, 0);
    }
    static_cast<CShip*>(m_Object)->SetStrafeDir(dir);
    return 0;
}

// .text:06d02000. Lifts the launch grant ApplyLaunchInvincibility made and
// sends controller event 0x28 (LaunchComplete).
int CSrvShip::LaunchComplete(unsigned baseObjID)
{
    if (m_LaunchInvincible == 0)
        return 0;

    m_LaunchInvincible = 0;
    Invincibility cmd = {};
    cmd.type = 1;
    cmd.protect = false;
    cmd.fromPlayers = false;
    cmd.maxHPLoss = 1.0f;
    SetInvincible(cmd);
    unsigned int msg[2];
    msg[0] = baseObjID;
    msg[1] = GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::LAUNCH_COMPLETE, msg);
    return 0;
}

// .text:06d02070. Controller event 0x26 (JumpInComplete), then lifts the type-2
// invincibility.
int CSrvShip::JumpInComplete(unsigned systemID)
{
    unsigned int msg[2];
    msg[0] = systemID;
    msg[1] = GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::JUMP_IN_COMPLETE, msg);
    Invincibility cmd = {};
    cmd.type = 2;
    cmd.protect = false;
    cmd.fromPlayers = false;
    cmd.maxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// .text:06d020d0, the jettison request. Controller event 0x23 first; a stack
// in a pod (+0x20) is dropped by destroying the pod (fate 4, cause 0x16);
// otherwise the desc is queued for the bay (+0xa4), the bay opened (its float
// result dropped), and the system told (FUN_06d0f0c0).
int CSrvShip::JettisonCargo(unsigned short equipID, int count, int sourceClient)
{
    (void)sourceClient;   // retail never reads the third argument
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    CECargo* const cargo =
        CECargo::Cast(static_cast<CEqObj*>(m_Object)->m_EquipManager.FindByID(equipID));
    if (cargo == nullptr)
        return -2;

    // Unsigned min.
    unsigned int amount = (unsigned int)count;
    if (!(amount < cargo->m_Count))
        amount = cargo->m_Count;

    struct ControllerMsg23
    {
        unsigned int objID;
        unsigned short equipID;
        unsigned short pad;       // not written by retail
        unsigned int goodID;
        unsigned int count;
    } msg;
    msg.objID = GetID();
    msg.equipID = equipID;
    msg.pad = 0;
    msg.goodID = Arch2Good(cargo->EquipArch()->GetID());
    msg.count = amount;
    Server_ControllerDispatch(0, pub::Controller::Message::CARGO_JETTISONED, &msg);

    CEquip* const pod = cargo->m_CargoPod;
    if (pod != nullptr)
    {
        // m_InflictorOwner read through the unguarded (& 3) narrowing.
        DamageList damage;
        damage.m_Destroyed = false;
        damage.m_Cause = DamageCause::CARGO_POD_JETTISON;
        damage.m_InflictorID = GetID();
        damage.m_InflictorOwner = Csimple()->m_OwnerPlayer;
        DestroyEquip(pod, DamageEntry::SubObjFate::LOOT, damage);
        ApplyDamageList(damage);
        return 0;
    }

    EquipDesc desc;
    if (!cargo->GetEquipDesc(desc))
        return -5;
    desc.SetCount((int)amount);

    // Node copy is FUN_06ced210.
    m_Jettison.m_Items.push_back(desc);

    static_cast<CShip*>(m_Object)->OpenBay();
    if (!SinglePlayer())
        cargo->RemoveFromStack(amount);
    m_OwnerSystem->NotifyJettison(this, equipID, (int)amount);
    return 0;
}

// .text:06d02340. Single player with a SourceClient goes straight to the
// notification (FUN_06d0e670 with SUBOBJ_ID_NONE as the equip); the server's
// own unchanged request is not announced.
int CSrvShip::SetTarget(IObjRW* target, unsigned short subTarget, int sourceClient)
{
    if (m_OwnerSystem == nullptr)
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
    m_OwnerSystem->NotifySetTarget(id, SUBOBJ_ID_NONE, target, subTarget, sourceClient);
    return 0;
}

// .text:06d02410. The engine (CEEngine::cast of FindFirst(EQUIP_TYPE_ENGINE)) is used
// untested in retail; engaging cruise from the server switches the thrusters off first.
// Announced through FUN_06d0e580.
int CSrvShip::ToggleCruise(bool engage, bool instant, int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!(SinglePlayer() && sourceClient != 0))
    {
        bool changed = false;
        CEEngine* const engine =
            CEEngine::Cast(static_cast<CEqObj*>(m_Object)->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
        // Retail uses the engine without a test (06d0247f); the port refuses for a ship
        // without one.
        if (engine == nullptr)
            return -5;
        if (engine->m_CruiseActive != (unsigned char)engage)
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
    m_OwnerSystem->NotifyCruise(id, engage, instant, sourceClient);
    return 0;
}

// .text:06d02500. The engine (FindFirst(EQUIP_TYPE_ENGINE)) is used untested in retail; the
// server's own request to activate is refused (-5) under cruise and switches
// an inactive engine on. Announced through FUN_06d0e600.
int CSrvShip::ToggleThrusters(bool activate, int sourceClient)
{
    if (m_OwnerSystem == nullptr)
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
        CEquip* const engine = raw->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE);
        // Retail uses the engine without a test (06d02500); the port refuses for a ship without
        // one.
        if (engine == nullptr)
            return -5;
        unsigned char const cruiseActive = static_cast<CEEngine*>(engine)->m_CruiseActive;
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
        for (CEquip* thruster = raw->m_EquipManager.Traverse(walk); thruster != nullptr;
             thruster = raw->m_EquipManager.Traverse(walk))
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
    m_OwnerSystem->NotifyThrusters(id, activate, sourceClient);
    return result;
}

// .text:06d02670. m_PendingRequest and m_DockInUse are set BEFORE the type is
// looked at; an unknown type clears m_DockInUse but m_PendingRequest keeps the
// callback. Deviation: for type 0 retail never writes bytes +0xd..+0xf of the
// message (stack garbage); the port zeroes them. The system id is
// FUN_06d06cd0. Every path returns 0.
int CSrvShip::RequestEvent(int requestType, unsigned const* targetID, unsigned const* secondID,
                  int flag, CRequestCB* callback)
{
    if (m_DockInUse != 0)
        return 0;
    m_PendingRequest = callback;
    m_DockInUse = 1;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        // The words of a pub::Controller::DockRequestMessage.
        unsigned int msg[4] = { 0u, 0u, 0u, 0u };
        msg[0] = GetID();
        msg[1] = *targetID;
        msg[2] = m_OwnerSystem->m_SystemInfo->m_NicknameID;
        reinterpret_cast<unsigned char*>(&msg[3])[0] = (flag == 1) ? 1u : 0u;
        Server_ControllerDispatch(0, pub::Controller::Message::DOCK_REQUEST, msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_FORMATION)
    {
        // The words of a pub::Controller::ShipRequestMessage.
        unsigned int msg[3];
        msg[2] = m_OwnerSystem->m_SystemInfo->m_NicknameID;
        msg[0] = GetID();
        msg[1] = *targetID;
        Server_ControllerDispatch(0, pub::Controller::Message::FORMATION_REQUEST, msg);
        return 0;
    }
    if (requestType == REQUEST_EVENT_TRADELANE)
    {
        // The words of a pub::Controller::TradelaneRequestMessage.
        unsigned int msg[4];
        msg[0] = GetID();
        msg[1] = *targetID;
        msg[2] = *secondID;
        msg[3] = m_OwnerSystem->m_SystemInfo->m_NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_REQUEST, msg);
        return 0;
    }
    m_DockInUse = 0;
    return 0;
}

// .text:06d027a0 (FUN_06d027ac is the same body). Every path ends in
// SetInvincible({2, 0, 0, 1.0f}).
int CSrvShip::RequestCancel(int requestType, unsigned const* targetID, int arg3)
{
    m_PendingRequest = nullptr;
    m_DockInUse = 0;

    if (requestType == REQUEST_EVENT_DOCK)
    {
        // The words of a pub::Controller::DockCancelMessage.
        unsigned int msg[3];
        msg[0] = GetID();
        msg[1] = *targetID;
        msg[2] = (unsigned int)arg3;
        Server_ControllerDispatch(0, pub::Controller::Message::DOCK_CANCEL, msg);
    }
    else if (requestType == REQUEST_EVENT_FORMATION)
    {
        // The words of a pub::Controller::ShipRequestMessage.
        unsigned int msg[3];
        msg[0] = GetID();
        msg[1] = *targetID;
        msg[2] = m_OwnerSystem->m_SystemInfo->m_NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::FORMATION_LEAVE, msg);
    }
    else if (requestType == REQUEST_EVENT_TRADELANE)
    {
        // The words of a pub::Controller::ShipRequestMessage.
        unsigned int msg[3];
        msg[0] = GetID();
        msg[1] = *targetID;
        msg[2] = m_OwnerSystem->m_SystemInfo->m_NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::TRADELANE_RELEASE, msg);
    }

    Invincibility cmd = {};
    cmd.type = 2;
    cmd.protect = false;
    cmd.fromPlayers = false;
    cmd.maxHPLoss = 1.0f;
    SetInvincible(cmd);
    return 0;
}

// .text:06d028c0. EntranceRing is untested; announced through FUN_06d0df40.
int CSrvShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                       bool fastExit, float speed)
{
    if (static_cast<CShip*>(m_Object)->GoTradelane(entranceRing, exitRing, this, fastExit, speed) != 0)
        return -5;
    unsigned int const exitID = (exitRing != nullptr) ? exitRing->GetID() : 0;
    unsigned int const entranceID = entranceRing->GetID();
    unsigned int const shipID = GetID();
    m_OwnerSystem->NotifyGoTradelane(shipID, entranceID, exitID, fastExit, speed);
    return 0;
}

// FUN_06d02880. The exit ring is read before the entrance ring; announced
// through FUN_06d0e120.
int CSrvShip::StopTradelane()
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->StopTradelane();
    unsigned int const exitID = raw->GetTradelaneExitRing();
    unsigned int const entranceID = static_cast<CShip*>(m_Object)->GetTradelaneEntranceRing();
    unsigned int const shipID = GetID();
    m_OwnerSystem->NotifyStopTradelane(shipID, entranceID, exitID);
    return 0;
}

// .text:06d02940. retail CShip+0x1c0 on the raw object, untested; then the same
// client update as SetFormationLeader.
int CSrvShip::SetFormationOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->SetFormationOffset(offset);
    unsigned int const owner = Csimple()->m_OwnerPlayer;
    if (owner == 0)
        return 0;

    IObjRW* leader = nullptr;
    GetFormationLeader(leader);
    unsigned int const leaderID = (leader != nullptr) ? leader->GetID() : 0;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return 0;
}

// FUN_06d029c0. CShip::m_FormationLeader (+0x1b8) is a BaseWatcher (Leader + 8);
// BaseWatcher::set is the compare + set_pointer retail inlines. A player's ship
// (OwnerPlayer read unguarded) then tells its client (IClient +0x1e4,
// FORMATION_UPDATE).
int CSrvShip::SetFormationLeader(IObjRW* leader)
{
    CShip* const raw = static_cast<CShip*>(m_Object);
    raw->SetFormationLeader(leader);

    unsigned int const owner = Csimple()->m_OwnerPlayer;
    if (owner == 0)
        return 0;

    Vector offset;
    GetFormationOffset(offset);
    unsigned int const leaderID = (leader != nullptr) ? leader->GetID() : 0;
    g_ClientInterface->SendServerFormationUpdate(owner, leaderID, offset);
    return 0;
}

// .text:06d02a50 / 06d02a60 / 06d02a70 / 06d02ac0 / 06d02ad0 -- each a tail
// jump into the CShip export, whose FORMATION_RTYPE (or count) is the result.
int CSrvShip::AddFormationFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->AddFormationFollower(follower);
}

// .text:06d02a80.
int CSrvShip::SetFollowOffset(Vector const& offset)
{
    static_cast<CShip*>(m_Object)->SetFollowOffset(offset);
    return 0;
}

int CSrvShip::RemoveFormationFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->RemoveFormationFollower(follower);
}

int CSrvShip::GetFormationFollowerCount()
{
    return static_cast<CShip*>(m_Object)->GetFormationFollowerCount();
}

int CSrvShip::AddFollowFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->AddFollowFollower(follower);
}

int CSrvShip::RemoveFollowFollower(IObjRW* follower)
{
    return (int)static_cast<CShip*>(m_Object)->RemoveFollowFollower(follower);
}

// .text:06d02aa0.
int CSrvShip::SetFollowLeader(IObjRW* leader)
{
    static_cast<CShip*>(m_Object)->SetFollowLeader(leader);
    return 0;
}

// .text:06d02ae0.
int CSrvShip::GetData(void const*& outData) const
{
    outData = m_EquipStateData;
    return 0;
}
