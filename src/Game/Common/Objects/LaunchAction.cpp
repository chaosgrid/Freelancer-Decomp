// CLaunchAction and CJumpInAction: the controllers for a ship leaving a dock and for a ship
// arriving at a jump point.
//
// Also LaunchActionVars. Declared in LaunchAction.h; shared helpers are in
// EquipInternal.h (namespace CmnCequip).
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Math/X87Trig.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Equipment/EquipInternal.h"
#include "LaunchAction.h"

using namespace CmnCequip;

// Exported by the original; see ActionDB.h.
namespace LaunchActionVars
{
    COMMON_API float const LAUNCH_COAST_TIME = 0.5f;
    COMMON_API float const LAUNCH_DECEL_TIME = 2.5f;
}

// Helpers local to this file.
namespace
{
    // The speed a launched ship leaves the dock with.
    constexpr float LAUNCH_SPEED = 80.0f;
    // How far ahead of the launch point the interpolated path starts.
    constexpr float LAUNCH_PUSH_DISTANCE = 150.0f;

    // The `obj is a CEqObj ? obj : null` receiver the original builds before every
    // CEqObj::SetControlExclusion call in this file; the call itself is made through the
    // possibly-null result with no test.
    CEqObj* EqObjOrNull(CObject* obj)
    {
        return ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
    }
} // namespace

// m_LaunchFlags is m_BaseObj's type (no null test); a docking ring forces m_DockPortIndex 1.
// Retail: 0x062afda0
CLaunchAction::CLaunchAction(IObjRW* dockObj, CEqObj* inBaseObj, int inDockPortIndex)
    : m_BaseObj(inBaseObj)
    , m_LaunchFlags(0)
    , m_DockPortIndex(inDockPortIndex)
    , m_CoastElapsed(0.0f)
    , m_NoDockingCamera(false)
    , m_UpdateComplete(false)
    , m_LaunchOrient(1.0f, 0.0f, 0.0f,
                   0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f, 1.0f)
    , m_CoastTimer(0.0f)
{
    m_DockObjWatcher.Set(dockObj);   // IObjRW -> its CWatchable base; null stays null
    m_LaunchPos.x = 0.0f;
    m_LaunchPos.y = 0.0f;
    m_LaunchPos.z = 0.0f;
    m_LaunchDir.x = 0.0f;
    m_LaunchDir.y = 0.0f;
    m_LaunchDir.z = 0.0f;

    m_LaunchFlags = m_BaseObj->GetType();
    if ((m_LaunchFlags & OBJ_DOCKING_RING) != 0)
    {
        m_DockPortIndex = 1;
    }
}

// Retail: 0x062afec0
CLaunchAction::~CLaunchAction()
{
    // An AI-directive launch registered `this` as a directive callback (Start);
    // it is unregistered here so the BehaviorManager keeps no dangling pointer. The watcher
    // member destructor runs after this body.
    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    if (dock == nullptr)
        return;

    IBehaviorManager* bm = GetBehaviorManager(dock);
    if (bm != nullptr)
    {
        // The same CDirectiveCallback pointer SetDirectiveCallback got in Start.
        bm->ClearDirectiveCallback(this);
    }
}

// Retail: 0x062b01f0
void CLaunchAction::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    // The original never reads the two arguments.
    (void)completedBehavior;
    (void)directiveResult;

    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    if (dock == nullptr)
    {
        return;
    }

    CObject* docked = (CObject*)dock->Cobject();

    // Called through the possibly-null narrowing, as in the original.
    EqObjOrNull(docked)->SetControlExclusion(0);

    {
        ObjAffectOf(dock)->LaunchComplete(m_BaseObj->GetID());
    }

    m_UpdateComplete = true;
}

// Retail: 0x062aff80
void CLaunchAction::Start()
{
    // As in the original, dock is dereferenced with no null test (a null dock object
    // crashes).
    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    CObject* docked = (CObject*)dock->Cobject();

    if ((m_LaunchFlags & OBJ_DOCKING_RING) == 0)
    {
        // From a station or capital ship, an AI directive launch: the ship flies itself
        // out. From anything else, nothing happens.
        if ((m_LaunchFlags & (OBJ_STATION | OBJ_CAPITAL)) == 0)
            return;

        pub::AI::CDirectiveLaunchOp op;
        op.LaunchObjectID = m_BaseObj->GetID();
        op.DockPortIndex = m_DockPortIndex;
        op.TerminalType = TERM_BERTH;

        IBehaviorManager* bm = GetBehaviorManager(dock);
        if (bm == nullptr)
            return;

        bm->SetDirectiveCallback(this);

        EqObjOrNull(docked)->SetControlExclusion(6);

        // A Launch behavior directive; the priority is CBaseOp::Priority, zeroed by the
        // CDirectiveLaunchOp constructor.
        IDirectiveInfo dir;
        dir.Kind = DIRECTIVE_INFO_BEHAVIOR;
        dir.Priority = (pub::AI::DirectivePriority)op.Priority;
        dir.BehaviorID = BEHAVIOR_LAUNCH;

        bm->SetCurrentDirective(dir, &op);
        return;
    }

    // Immediate physical launch.
    docked->EnableCollisionsR(false);

    EqObjOrNull(docked)->SetControlExclusion(7);

    ObjAffectOf(dock)->SetThrottle(0.0f);

    m_BaseObj->LaunchPos(m_LaunchPos, m_LaunchOrient, m_DockPortIndex);

    // Push the launch point LAUNCH_PUSH_DISTANCE along the forward axis, then correct by the
    // docked ship's origin-to-"hpmount" offset.
    Vector forward{-m_LaunchOrient.e[0][2], -m_LaunchOrient.e[1][2], -m_LaunchOrient.e[2][2]};
    m_LaunchPos.x += forward.x * LAUNCH_PUSH_DISTANCE;
    m_LaunchPos.y += forward.y * LAUNCH_PUSH_DISTANCE;
    m_LaunchPos.z += forward.z * LAUNCH_PUSH_DISTANCE;

    Vector hpOut;
    HardpointPosition(docked->GetIndex(), "hpmount", &hpOut, nullptr);

    m_LaunchPos.x += docked->GetPosition().x - hpOut.x;
    m_LaunchPos.y += docked->GetPosition().y - hpOut.y;
    m_LaunchPos.z += docked->GetPosition().z - hpOut.z;

    m_LaunchDir = Vector{m_LaunchOrient.e[0][2], m_LaunchOrient.e[1][2], m_LaunchOrient.e[2][2]};

    m_CoastTimer = LaunchActionVars::LAUNCH_COAST_TIME * LAUNCH_SPEED;

    PhySys::CController::Register(this, docked);

    Archetype::CEqObjArchetype* arch = static_cast<Archetype::CEqObjArchetype*>(m_BaseObj->GetArchetype());
    m_NoDockingCamera = !arch->DockingCamera;
}

// dt is never read.
// Retail: 0x062b0270
bool CLaunchAction::Update(float /*Dt*/)
{
    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    if (dock == nullptr)
    {
        m_UpdateComplete = true;
        return !m_UpdateComplete;
    }

    if ((m_LaunchFlags & OBJ_DOCKING_RING) == 0)
    {
        // AI-directive launch: done once OnDirectiveComplete fires.
        return !m_UpdateComplete;
    }

    if (!m_NoDockingCamera)
    {
        // Complete once m_CoastElapsed (advanced by do_simulation_controller) reaches
        // LAUNCH_COAST_TIME + LAUNCH_DECEL_TIME; unordered is not complete.
        m_UpdateComplete = ((double)m_CoastElapsed >=
                           (double)LaunchActionVars::LAUNCH_COAST_TIME +
                           LaunchActionVars::LAUNCH_DECEL_TIME);

        if (m_UpdateComplete)
        {
            // Throttle first, then a LAUNCH_SPEED push along the docked object's current
            // forward axis (not m_LaunchOrient); no null test on Cobject().
            ObjAffectOf(dock)->SetThrottle(1.0f);

            CObject* docked0 = (CObject*)dock->Cobject();

            float const scale = -LAUNCH_SPEED;
            Vector delta{ docked0->GetOrientation().e[0][2] * scale,
                          docked0->GetOrientation().e[1][2] * scale,
                          docked0->GetOrientation().e[2][2] * scale };
            PhySys::AddToVelocity(docked0, delta);
        }
    }

    if (!m_UpdateComplete)
    {
        // Not complete: keep the controller awake. With m_NoDockingCamera the coast check above
        // is skipped; do_simulation_controller sets the flag instead.
        PhySys::CController::Wakeup();
        return !m_UpdateComplete;
    }

    // As in the original, the object is resolved again through the watcher rather than
    // reusing docked0.
    CObject* docked = (CObject*)dock->Cobject();

    if (!SinglePlayer())
    {
        bool const isServer = dock->IsPlayer();

        if (isServer)
        {
            // A multiplayer player leaves the dock with a random heading: two random angles in
            // [-pi/8, pi/8) turn the x/z, then y/z columns, and the object is beamed to its
            // centre of mass. cos is rounded to float, sin and every product are not.
            Matrix orient = dock->GetTransform().rotation;

            double angle = (double)((float)rand() * 3.0517578125e-05f) *
                           0.78539818525314331 - 0.39269909262657166;
            float cos = X87CosF(angle);
            double sin = X87Sin(angle);
            unsigned row = 0;
            for (; row < 3; ++row)
            {
                float x = orient.e[row][0];
                float z = orient.e[row][2];
                orient.e[row][0] = (float)((double)cos * x - sin * z);
                orient.e[row][2] = (float)((double)cos * z + x * sin);
            }

            angle = (double)((float)rand() * 3.0517578125e-05f) *
                    0.78539818525314331 - 0.39269909262657166;
            cos = X87CosF(angle);
            sin = X87Sin(angle);
            for (row = 0; row < 3; ++row)
            {
                float y = orient.e[row][1];
                float z = orient.e[row][2];
                orient.e[row][1] = (float)(sin * z + (double)cos * y);
                orient.e[row][2] = (float)((double)cos * z - y * sin);
            }

            Vector center = dock->GetCenterOfMass();
            docked->BeamObject(center, orient, false);
        }
    }

    // No null test on docked.
    docked->EnableCollisionsR(true);

    EqObjOrNull(docked)->SetControlExclusion(0);

    {
        ObjAffectOf(dock)->LaunchComplete(m_BaseObj->GetID());
    }

    {
        // As in the original, the throttle is set a second time on this path.
        ObjAffectOf(dock)->SetThrottle(1.0f);
    }

    IBehaviorManager* bm = GetBehaviorManager(dock);
    if (bm != nullptr)
    {
        bm->UpdateCurrentBehaviorThrottle(1.0f);
    }

    return !m_UpdateComplete;
}

// Advances m_CoastElapsed (only when m_LaunchFlags is exactly OBJ_DOCKING_RING, not a bit
// test) and beams the docked object along m_LaunchDir: an ease-out during LAUNCH_DECEL_TIME,
// then a linear countdown over LAUNCH_COAST_TIME. With m_NoDockingCamera it beams straight to
// the launch pose and completes. No null test on Cobject().
// Retail: 0x062b0560
void CLaunchAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    float const dt = eventSim->delta_time;
    if (m_LaunchFlags == OBJ_DOCKING_RING)
    {
        m_CoastElapsed += dt;
    }

    IObjRW* watched = WatchedObject(m_DockObjWatcher);
    if (watched == nullptr)
    {
        return;
    }

    CObject* dock = (CObject*)watched->Cobject();

    if (m_NoDockingCamera)
    {
        dock->BeamObject(m_LaunchPos, m_LaunchOrient, false);
        m_UpdateComplete = true;
        return;
    }

    // Unordered takes the countdown branch; all unrounded.
    double x;
    float const decel = LaunchActionVars::LAUNCH_DECEL_TIME;
    float const coast = LaunchActionVars::LAUNCH_COAST_TIME;
    if (m_CoastElapsed < decel)
    {
        double const remaining = (double)decel - m_CoastElapsed;
        double const frac = remaining / decel;
        x = ((double)LAUNCH_PUSH_DISTANCE * frac * frac + (double)LAUNCH_SPEED * remaining) +
            m_CoastTimer;
    }
    else
    {
        x = (((double)coast + decel - m_CoastElapsed) / coast) * m_CoastTimer;
    }

    // x87: the x product is added unrounded; the y and z products are rounded to float first.
    float const stepY = (float)(x * m_LaunchDir.y);
    float const stepZ = (float)(x * m_LaunchDir.z);
    Vector interpPos;
    interpPos.x = (float)(x * m_LaunchDir.x + m_LaunchPos.x);
    interpPos.y = stepY + m_LaunchPos.y;
    interpPos.z = stepZ + m_LaunchPos.z;

    dock->BeamObject(interpPos, m_LaunchOrient, false);
}

// The original inlines it in CShip::JumpIn.
CJumpInAction::CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
    : m_JumpElapsed(0.0f)
    , m_JumpDuration(0.0f)
    , m_JumpApproachBudget(0.0f)
    , m_JumpOrient(1.0f, 0.0f, 0.0f,
                 0.0f, 1.0f, 0.0f,
                 0.0f, 0.0f, 1.0f)
    , m_JumpComplete(false)
{
    m_JumpPos.x = 0.0f;
    m_JumpPos.y = 0.0f;
    m_JumpPos.z = 0.0f;

    m_JumpObjWatcher.Set(jumpObj);

    // No null test on the watched object (a null jumpObj faults, as in the original).
    IObjRW* const watched = WatchedObject(m_JumpObjWatcher);
    CObject* target = (CObject*)watched->Cobject();
    if (target == nullptr || !IsObjectClass(target, CObject::CLASS_SHIP))
    {
        target = nullptr;
    }

    m_JumpPos = pos;
    m_JumpOrient = orient;
    m_JumpDuration = duration;
    m_JumpApproachBudget = duration * 2000.0f;

    // As in the original, target is dereferenced with no null test (a non-ship crashes).
    CShip* targetShip = static_cast<CShip*>(target);
    targetShip->EnableCollisionsR(false);
    targetShip->SetThrottle(0.0f);

    targetShip->BeamObject(pos, orient, false);
    PhySys::CController::Register(this, targetShip);
}

// Retail: 0x062b2f30
CJumpInAction::~CJumpInAction()
{
    // Undoes the constructor's EnableCollisionsR(false) on the re-resolved target.
    IObjRW* const watched = WatchedObject(m_JumpObjWatcher);
    if (watched != nullptr)
    {
        CObject* target = (CObject*)watched->Cobject();
        if (target != nullptr)
        {
            target->EnableCollisionsR(true);
        }
    }

    PhySys::CController::UnRegister(this);
}

// Retail: 0x062afd80
bool CJumpInAction::Update(float /*Dt*/)
{
    // m_JumpComplete is set by do_simulation_controller.
    if (!m_JumpComplete)
    {
        PhySys::CController::Wakeup();
    }
    return !m_JumpComplete;
}

// Until m_JumpDuration seconds have elapsed the ship eases toward m_JumpPos along
// m_JumpOrient's forward column by ((m_JumpDuration - t) / m_JumpDuration)^2 *
// m_JumpApproachBudget; then it is placed exactly, its engine re-activated and the arrival
// system id reported (IObjAffect::JumpInComplete).
// As in the original, no null test on the resolved ship (a non-ship faults).
// Retail: 0x062afbe0
void CJumpInAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    IObjRW* watched = WatchedObject(m_JumpObjWatcher);

    if (watched == nullptr)
    {
        m_JumpComplete = true;
        return;
    }

    CObject* target = (CObject*)watched->Cobject();
    CShip* targetShip = ObjectCast<CShip>(target, CObject::CLASS_SHIP);

    // The float is stored; the unrounded sum feeds the compare and the ease.
    double const elapsed = (double)m_JumpElapsed + eventSim->delta_time;
    m_JumpElapsed = (float)elapsed;

    // Unordered eases.
    if (!(elapsed >= m_JumpDuration))
    {
        // Clamped to [0, 1] (NaN passes), all unrounded.
        double blend = ((double)m_JumpDuration - elapsed) / m_JumpDuration;
        blend = blend * blend;
        if (blend > 1.0)
            blend = 1.0;
        else if (blend < 0.0)
            blend = 0.0;
        blend = blend * m_JumpApproachBudget;

        // x87: x and z are rounded before the add, y is not.
        float const offsetX = (float)(m_JumpOrient.e[0][2] * blend);
        float const offsetZ = (float)(m_JumpOrient.e[2][2] * blend);
        Vector interpPos;
        interpPos.x = offsetX + m_JumpPos.x;
        interpPos.y = (float)(m_JumpOrient.e[1][2] * blend + m_JumpPos.y);
        interpPos.z = offsetZ + m_JumpPos.z;
        targetShip->BeamObject(interpPos, m_JumpOrient, false);
        return;
    }

    m_JumpComplete = true;
    targetShip->BeamObject(m_JumpPos, m_JumpOrient, false);
    targetShip->SetThrottle(0.0f);

    // IObjAffect::JumpInComplete (ship game objects send JumpInComplete with it) gets the id
    // of the ship's system.
    IObjDB* objDB = targetShip->GetObjectDatabase();
    if (objDB == nullptr)
        return;
    Universe::ISystem const* system = objDB->GetZoneDB();
    if (system == nullptr)
        return;
    unsigned const systemID = system->GetID();
    ObjAffectOf(watched)->JumpInComplete(systemID);
}
