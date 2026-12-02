// CLaunchAction and CJumpInAction: the controllers for a ship leaving a dock and for a ship
// arriving at a jump point.
//
// Also LaunchActionVars. Declared in common_cequip.h; shared helpers are in
// common_cequip_internal.h (namespace CmnCequip).
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#include "common_cequip.h"
#include "x86math.h"

#include "common_animdb.h"

#include "common_cobject.h"
#include "common_csys.h"
#include "common_fuses.h"
#include "common_iface.h"
#include "common_ini.h"
#include "common_misc.h"     // SinglePlayer
#include "common_physys.h"
#include "common_spatial.h"
#include "common_timing.h"
#include "common_universe.h"
#include "DALib.h"
#include "dacom.h"
#include "x87_trig.h"        // retail's inline FSIN / FCOS (CLaunchAction::update)
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"  // IVP_Event_Sim (do_simulation_controller)

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Equipment/common_cequip_internal.h"

using namespace CmnCequip;

// Retail exports 3235/3236 (.rdata:0639e568 / 0639e564), see common_cequip.h.
namespace LaunchActionVars
{
    COMMON_API float const LAUNCH_COAST_TIME = 0.5f;
    COMMON_API float const LAUNCH_DECEL_TIME = 2.5f;
}

namespace
{
    // The `Obj && (m_ObjectClass & 0x103) == 0x103 ? Obj : 0` receiver retail builds before
    // every CEqObj::set_control_exclusion call in this file; the call itself is made
    // through the possibly-null result with no test.
    CEqObj* EqObjOrNull(CObject* obj)
    {
        return ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
    }
}

// FUN_062afda0. m_DockObjWatcher retail +0x1c, m_BaseObj retail +0x24, m_DockPortIndex retail
// +0x2c. m_LaunchFlags is m_BaseObj's m_TypeBits (no null test); bit 0x20 forces
// m_DockPortIndex 1. The pad bytes retail +0x4e/+0x4f are not written.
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
    m_DockObjWatcher.Set(dockObj);   // IObjRW -> its Watchable base (+8); null stays null
    m_LaunchPos.x = 0.0f;
    m_LaunchPos.y = 0.0f;
    m_LaunchPos.z = 0.0f;
    m_LaunchDir.x = 0.0f;
    m_LaunchDir.y = 0.0f;
    m_LaunchDir.z = 0.0f;

    m_LaunchFlags = m_BaseObj->m_TypeBits;
    if ((m_LaunchFlags & OBJ_DOCKING_RING) != 0)
    {
        m_DockPortIndex = 1;
    }
}

CLaunchAction::~CLaunchAction()
{
    // FUN_062afec0. An AI-directive launch registered `this` as a directive callback (Start);
    // it is unregistered here so the BehaviorManager keeps no dangling pointer. The watcher
    // member destructor runs after this body.
    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    if (dock == nullptr)
        return;

    IBehaviorManager* bm = GetBehaviorManager(dock);
    if (bm != nullptr)
    {
        // Same retail +0x18 DirectiveCallback adjustment as set_directive_callback in Start.
        bm->ClearDirectiveCallback(this);
    }
}

// FUN_062b01f0, CLaunchAction's DirectiveCallback slot 0 (vtable 0639e57c). The original
// addresses the fields relative to the DirectiveCallback sub-object at retail +0x18; here the
// compiler's thunk does that.
void CLaunchAction::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    // RET 0x8 fixes two arguments, but retail never reads them.
    (void)completedBehavior;
    (void)directiveResult;

    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    if (dock == nullptr)
    {
        return;
    }

    CObject* docked = (CObject*)dock->Cobject();   // slot 84 (+0x150)

    // Called through the possibly-null narrowing, as in retail.
    EqObjOrNull(docked)->SetControlExclusion(0);

    {
        ObjAffectOf(dock)->LaunchComplete(m_BaseObj->m_ID);
    }

    m_UpdateComplete = true;
}

void CLaunchAction::Start()
{
    // FUN_062aff80. Retail quirk kept: Dock is dereferenced with no null test (a null DockObj
    // crashes).
    IObjRW* dock = WatchedObject(m_DockObjWatcher);

    CObject* docked = (CObject*)dock->Cobject();   // slot 84 (+0x150)

    if ((m_LaunchFlags & OBJ_DOCKING_RING) == 0)
    {
        // From a station or capital ship, an AI directive launch: the ship flies itself
        // out. From anything else, nothing happens.
        if ((m_LaunchFlags & (OBJ_STATION | OBJ_CAPITAL)) == 0)
            return;

        pub::AI::CDirectiveLaunchOp op;
        op.m_LaunchObjectID = m_BaseObj->m_ID; // CSimple::Id, +0xb0
        op.m_DockPortIndex = m_DockPortIndex;
        op.m_TerminalType = TERM_BERTH;

        IBehaviorManager* bm = GetBehaviorManager(dock);
        if (bm == nullptr)
            return;

        bm->SetDirectiveCallback(this);

        EqObjOrNull(docked)->SetControlExclusion(6);

        // IDirectiveInfo {1, Op+0x08, 8}; the middle dword is BaseOp::Priority, zeroed
        // by the DirectiveLaunchOp ctor.
        IDirectiveInfo dir;
        dir.m_Kind = 1;
        dir.m_Priority = (pub::AI::DirectivePriority)op.m_Priority;
        dir.m_BehaviorID = 8;

        bm->SetCurrentDirective(dir, &op);
        return;
    }

    // Immediate physical launch.
    docked->EnableCollisionsR(false);

    EqObjOrNull(docked)->SetControlExclusion(7);

    // IObjAffect slot 0 (IObjRW+4).
    ObjAffectOf(dock)->SetThrottle(0.0f);

    m_BaseObj->LaunchPos(m_LaunchPos, m_LaunchOrient, m_DockPortIndex);

    // Push the launch point 150 along the forward axis, then correct by the docked ship's
    // origin-to-"hpmount" offset (ported from the listing).
    Vector forward{-m_LaunchOrient.e[0][2], -m_LaunchOrient.e[1][2], -m_LaunchOrient.e[2][2]};
    m_LaunchPos.x += forward.x * 150.0f;
    m_LaunchPos.y += forward.y * 150.0f;
    m_LaunchPos.z += forward.z * 150.0f;

    Vector hpOut;
    HardpointPosition(docked->m_EngineInstanceID, "hpmount", &hpOut, nullptr);

    m_LaunchPos.x += docked->m_WorldPosition.x - hpOut.x;
    m_LaunchPos.y += docked->m_WorldPosition.y - hpOut.y;
    m_LaunchPos.z += docked->m_WorldPosition.z - hpOut.z;

    m_LaunchDir = Vector{m_LaunchOrient.e[0][2], m_LaunchOrient.e[1][2], m_LaunchOrient.e[2][2]};

    // 80.0f is an unnamed .rdata constant.
    m_CoastTimer = LaunchActionVars::LAUNCH_COAST_TIME * 80.0f;

    PhySys::CController::Register(this, docked);

    Archetype::CEqObjArchetype* arch = static_cast<Archetype::CEqObjArchetype*>(m_BaseObj->m_Archetype);
    m_NoDockingCamera = !arch->m_DockingCamera;
}

// LAB_062b0270, CLaunchAction's IAction slot 1 (vtable 0639e5a4), from the listing. Dt is never
// read.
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
        // Complete once m_CoastElapsed (retail +0x30, advanced by do_simulation_controller) reaches
        // launch_coast_time + launch_decel_time; unordered is not complete.
        m_UpdateComplete = ((double)m_CoastElapsed >=
                           (double)LaunchActionVars::LAUNCH_COAST_TIME +
                           LaunchActionVars::LAUNCH_DECEL_TIME);

        if (m_UpdateComplete)
        {
            // Throttle first, then a -80.0f (DAT_0639e560, negated) push along the docked
            // object's current forward axis (not m_LaunchOrient); no null test on cobject().
            ObjAffectOf(dock)->SetThrottle(1.0f);

            CObject* docked0 = (CObject*)dock->Cobject();   // slot 84 (+0x150)

            float const scale = -80.0f;
            Vector delta{ docked0->m_Orientation.e[0][2] * scale,
                          docked0->m_Orientation.e[1][2] * scale,
                          docked0->m_Orientation.e[2][2] * scale };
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

    // Retail re-resolves through the watcher rather than reusing Docked0.
    CObject* docked = (CObject*)dock->Cobject();   // slot 84 (+0x150)

    if (!SinglePlayer())
    {
        // IObjInspect slot 47 (+0xbc), is_player.
        bool const isServer = dock->IsPlayer();

        if (isServer)
        {
            // A multiplayer player leaves the dock with a random heading: two random angles in
            // [-pi/8, pi/8) (pi/4 double DAT_0639e5c8, pi/8 DAT_0639e5c0) turn the x/z, then y/z
            // columns, and the object is beamed to its centre of mass (slot 5). cos is rounded
            // to float, sin and every product are not.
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

    // No null test on Docked.
    docked->EnableCollisionsR(true);

    EqObjOrNull(docked)->SetControlExclusion(0);

    {
        // IObjAffect slot 28 (+0x70).
        ObjAffectOf(dock)->LaunchComplete(m_BaseObj->m_ID);
    }

    {
        // Retail sets the throttle a second time on this path.
        ObjAffectOf(dock)->SetThrottle(1.0f);
    }

    IBehaviorManager* bm = GetBehaviorManager(dock);
    if (bm != nullptr)
    {
        bm->UpdateCurrentBehaviorThrottle(1.0f);
    }

    return !m_UpdateComplete;
}

// LAB_062b0560, CLaunchAction's PhySys::Controller slot 4 (from the listing). Advances
// m_CoastElapsed (only when m_LaunchFlags == 0x20 exactly, not a bit test) and beams the docked
// object along m_LaunchDir: an ease-out (150.0f DAT_0639e56c, 80.0f DAT_0639e560) during
// launch_decel_time, then a linear countdown over launch_coast_time. With m_NoDockingCamera it
// beams straight to the launch pose and completes. No null test on cobject().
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

    CObject* dock = (CObject*)watched->Cobject();   // slot 84 (+0x150)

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
        x = (150.0 * frac * frac + 80.0 * remaining) + m_CoastTimer;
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

// Inlined in CShip::jump_in (FUN_062b2d40). m_JumpObjWatcher is retail +0x18, m_JumpComplete
// retail +0x64; the pad bytes retail +0x65..+0x67 are not written.
CJumpInAction::CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
    : m_JumpElapsed(0.0f)
    , m_JumpDuration(0.0f)
    , m_JumpApproachBudget(0.0f)
    , m_JumpOrient(1.0f, 0.0f, 0.0f,
                 0.0f, 1.0f, 0.0f,
                 0.0f, 0.0f, 1.0f)
    , m_Field5c(0.0f)
    , m_Field60(0.0f)
    , m_JumpComplete(false)
{
    m_JumpPos.x = 0.0f;
    m_JumpPos.y = 0.0f;
    m_JumpPos.z = 0.0f;

    m_JumpObjWatcher.Set(jumpObj);

    // No null test on the watched object (a null JumpObj faults, as in retail).
    IObjRW* const watched = WatchedObject(m_JumpObjWatcher);
    CObject* target = (CObject*)watched->Cobject();                     // slot 84 (+0x150)
    if (target == nullptr || !IsObjectClass(target, CObject::CLASS_SHIP))
    {
        target = nullptr;
    }

    m_JumpPos = pos;
    m_JumpOrient = orient;
    m_JumpDuration = duration;
    m_JumpApproachBudget = duration * 2000.0f;

    // Written but never read by CJumpInAction.
    m_Field5c = 1500.0f;
    m_Field60 = 10.0f;

    // Retail quirk kept: Target is dereferenced with no null test (a non-ship crashes).
    CShip* targetShip = static_cast<CShip*>(target);
    targetShip->EnableCollisionsR(false);
    targetShip->m_Throttle = 0.0f;

    CEquip* engineEquip = const_cast<CEquip*>(targetShip->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr)
    {
        if (!engineEquip->IsActive())
        {
            engineEquip->Activate(true);
        }
    }

    targetShip->BeamObject(pos, orient, false);
    PhySys::CController::Register(this, targetShip);
}

CJumpInAction::~CJumpInAction()
{
    // FUN_062b2f30. Undoes the ctor's enable_collisions_r(false) on the re-resolved target.
    IObjRW* const watched = WatchedObject(m_JumpObjWatcher);
    if (watched != nullptr)
    {
        CObject* target = (CObject*)watched->Cobject();   // slot 84 (+0x150)
        if (target != nullptr)
        {
            target->EnableCollisionsR(true);
        }
    }

    PhySys::CController::UnRegister(this);
}

bool CJumpInAction::Update(float /*Dt*/)
{
    // FUN_062afd80 (IAction slot 1). m_JumpComplete is set by do_simulation_controller.
    if (!m_JumpComplete)
    {
        PhySys::CController::Wakeup();
    }
    return !m_JumpComplete;
}

// LAB_062afbe0, CJumpInAction's PhySys::Controller slot 4 (from the listing). Until m_JumpDuration
// seconds have elapsed the ship eases toward m_JumpPos along m_JumpOrient's forward column by
// ((m_JumpDuration - t) / m_JumpDuration)^2 * m_JumpApproachBudget; then it is placed
// exactly, its engine re-activated and the arrival system id reported (IObjAffect
// JumpInComplete).
// Retail quirk kept: no null test on the resolved ship (a non-ship faults).
void CJumpInAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    IObjRW* watched = WatchedObject(m_JumpObjWatcher);

    if (watched == nullptr)
    {
        m_JumpComplete = true;
        return;
    }

    CObject* target = (CObject*)watched->Cobject();   // slot 84 (+0x150)
    CShip* targetShip = ObjectCast<CShip>(target, CObject::CLASS_SHIP);

    // FST: the float is stored, the unrounded sum feeds the compare and the ease.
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
        targetShip->BeamObject(interpPos, m_JumpOrient, false);   // vt+0x7c
        return;
    }

    m_JumpComplete = true;
    targetShip->BeamObject(m_JumpPos, m_JumpOrient, false);
    targetShip->m_Throttle = 0.0f;
    CEquip* engineEquip = const_cast<CEquip*>(targetShip->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr && !engineEquip->IsActive())
        engineEquip->Activate(true);

    // IObjAffect JumpInComplete (+0x74; ship gameobjects send JumpInComplete with it) gets
    // the id of the ship's system.
    IObjDB* objDB = targetShip->m_ObjectDB;   // +0xac
    if (objDB == nullptr)
        return;
    Universe::ISystem const* system = objDB->GetZoneDB();
    if (system == nullptr)
        return;
    unsigned const systemID = system->GetID();
    ObjAffectOf(watched)->JumpInComplete(systemID);
}
