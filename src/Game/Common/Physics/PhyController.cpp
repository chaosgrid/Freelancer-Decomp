// PhySys::CController, the base class of the game's physics controllers: construction, copying
// and the list of cores it controls.
//
// The class is declared in PhySys.h.
//
// Retail: Common.dll, class PhySys::Controller.

#include "PhySysInternal.h"
#include "Port/TextOrEmpty.h"

using namespace CmnPhySys;

// ============================================================================
// PhySys::CController
// ============================================================================

// Retail: 0x06285b50
PhySys::CController::CController()
{
}

// A shallow copy; the core array is shared, not duplicated (retail).
// Retail: 0x0627ccf0
PhySys::CController::CController(CController const& other)
{
    m_Cores.memsize = other.m_Cores.memsize;
    m_Cores.n_elems = other.m_Cores.n_elems;
    m_Cores.elems = other.m_Cores.elems;
}

// With cores registered, the controller comes off every core and the vector is
// emptied; the vector member's own destructor then clears again.
// Retail: 0x06285b90
PhySys::CController::~CController()
{
    if (m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(this, 1);
        m_Cores.Clear();
    }
}

// The same shallow copy, no self test.
// Retail: 0x0627cd30
PhySys::CController& PhySys::CController::operator=(CController const& other)
{
    m_Cores.memsize = other.m_Cores.memsize;
    m_Cores.n_elems = other.m_Cores.n_elems;
    m_Cores.elems = other.m_Cores.elems;
    return *this;
}

// The destructor's first block.
// Retail: 0x06285c30
void PhySys::CController::core_is_going_to_be_deleted_event(IVP_Core* core)
{
    (void)core;
    if (m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(this, 1);
        m_Cores.Clear();
    }
}

// Retail: 0x06285c80
IVP_CONTROLLER_PRIORITY PhySys::CController::get_controller_priority()
{
    return IVP_CP_MOTION;
}

// Retail: 0x0632e7a0
IVP_U_Vector<IVP_Core>* PhySys::CController::get_associated_controlled_cores()
{
    return &m_Cores;
}

// Retail: 0x06285c90
void PhySys::CController::Wakeup()
{
    if (m_Cores.n_elems != 0)
        IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(this);
}

// An object with no physics body (its part had no surface, see PhySys::BuildIVPReal) gets
// no controller: the controller keeps no core and is never simulated.
// Retail: 0x06285cb0
void __cdecl PhySys::CController::Register(CController* ctrl, CObject* object)
{
    if (object->BodyPtr == nullptr)
    {
        Archetype::CRootArchetype const* const arch = object->GetArchetype();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: An object of archetype 0x%08x (%s) has no physics body; its "
              "controller is not attached\n",
              g_PhySysSource, __LINE__, arch->GetID(), TextOrEmpty(arch->DAArchetype.Value));
        return;
    }

    IVP_Core* const core = object->BodyPtr->core;
    ctrl->m_Cores.Add(core);

    // Reconciled through the controller manager's environment box.
    IVP_Environment* const* const holder = &core->Environment->controller_manager->environment;
    IVP_Controller_Reconcile_Associated_Cores(holder, ctrl);

    IVP_Controller_Wake_Or_Refresh_Associated_Sim_Unit(ctrl);
}

// core_is_going_to_be_deleted_event's body on ctrl. No null test.
// Retail: 0x06285d10
void __cdecl PhySys::CController::UnRegister(CController* ctrl)
{
    if (ctrl->m_Cores.n_elems != 0)
    {
        IVP_Controller_Detach_From_All_Cores(ctrl, 1);
        ctrl->m_Cores.Clear();
    }
}

// Only the first registered core, no loop and no test (push_core_linear).
// Retail: 0x06285d60
void PhySys::CController::Push(Vector const& force, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    Vector const copy = force;
    core->push_core_linear(&copy, dt);
}

// The same on elems[0] through push_core_angular_ws.
// Retail: 0x06285da0
void PhySys::CController::Rotate(Vector const& torque, float dt)
{
    IVP_Core* const core = m_Cores.elems[0];
    Vector const copy = torque;
    core->push_core_angular_ws(&copy, dt);
}

