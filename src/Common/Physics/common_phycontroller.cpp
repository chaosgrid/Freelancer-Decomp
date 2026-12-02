// PhySys::Controller, the base class of the game's physics controllers: construction, copying
// and the list of cores it controls.
//
// The class is declared in common_physys.h.
//
// Retail: Common.dll, class PhySys::Controller.

#include "Physics/common_physys_internal.h"

using namespace CmnPhySys;

// ============================================================================
// PhySys::Controller
// ============================================================================

// FUN_06285b50. Deviation: retail leaves +0x0c unwritten; the port zeroes it.
PhySys::CController::CController()
    : m_PadC(0)
{
}

// FUN_0627ccf0: a shallow copy; the core array is shared, not duplicated (retail).
PhySys::CController::CController(CController const& other)
    : m_PadC(other.m_PadC)
{
    m_Cores.memsize = other.m_Cores.memsize;
    m_Cores.n_elems = other.m_Cores.n_elems;
    m_Cores.elems = other.m_Cores.elems;
}

// FUN_06285b90: with cores registered, the controller comes off every core and the vector is
// emptied; the vector member's own destructor then clears again.
PhySys::CController::~CController()
{
    if (m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(this, 1);
        m_Cores.Clear();
    }
}

// FUN_0627cd30: the same shallow copy, no self test.
PhySys::CController& PhySys::CController::operator=(CController const& other)
{
    m_Cores.memsize = other.m_Cores.memsize;
    m_Cores.n_elems = other.m_Cores.n_elems;
    m_Cores.elems = other.m_Cores.elems;
    m_PadC = other.m_PadC;
    return *this;
}

// FUN_06285c30: the destructor's first block.
void PhySys::CController::core_is_going_to_be_deleted_event(IVP_Core* core)
{
    (void)core;
    if (m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(this, 1);   // FUN_06348f60(this, 1)
        m_Cores.Clear();
    }
}

IVP_CONTROLLER_PRIORITY PhySys::CController::get_controller_priority()
{
    // FUN_06285c80: 1500.
    return IVP_CP_MOTION;
}

IVP_U_Vector<IVP_Core>* PhySys::CController::get_associated_controlled_cores()
{
    // FUN_0632e7a0 (ICF)
    return &m_Cores;
}

// FUN_06285c90
void PhySys::CController::Wakeup()
{
    if (m_Cores.n_elems != 0)
        IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(this);   // FUN_06348fe0
}

// FUN_06285cb0. No null tests.
void __cdecl PhySys::CController::Register(CController* ctrl, CObject* object)
{
    IVP_Core* const core = object->m_BodyPtr->core;
    ctrl->m_Cores.Add(core);

    // FUN_06349040 on the controller manager's environment box.
    IVP_Environment* const* const holder = &core->Environment->controller_manager->environment;
    IVP_Controller_Reconcile_Associated_Cores(holder, ctrl);

    IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(ctrl);   // FUN_06348fe0
}

// FUN_06285d10: core_is_going_to_be_deleted_event's body on Ctrl. No null test.
void __cdecl PhySys::CController::UnRegister(CController* ctrl)
{
    if (ctrl->m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(ctrl, 1);   // FUN_06348f60(Ctrl, 1)
        ctrl->m_Cores.Clear();
    }
}

// FUN_06285d60: only the first registered core, no loop and no test (push_core_linear).
void PhySys::CController::Push(Vector const& force, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    Vector const copy = force;
    core->push_core_linear(&copy, dt);
}

// FUN_06285da0: the same on elems[0] through push_core_angular_ws.
void PhySys::CController::Rotate(Vector const& torque, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    Vector const copy = torque;
    core->push_core_angular_ws(&copy, dt);
}

