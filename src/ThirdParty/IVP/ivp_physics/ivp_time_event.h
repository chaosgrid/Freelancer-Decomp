// Declaration of IVP_Time_Event: the base of everything the environment's time manager keeps in
// its event pool.
//
// Retail: Common.dll (Ipion physics), IVP_Time_Event.

#pragma once

#include <cstddef>
#include <cstdint>

// ============================================================================
// IVP_Time_Event: the base of everything the environment's time manager
// (IVP_Sim_Unit_Manager) keeps in its event pool (library name).
//   simulate_time_event(IVP_Environment*) is dispatched after the event is
//   removed from the pool.
//   EventQueueHandle is the event's pool slot, 0xffff when not queued (set
//   after removal; queuing stores the IVP_Priority_Pool::Insert result).
// There is no virtual destructor: the PSI event's vtable holds only
// simulate_time_event, and the time manager's destructor frees queued events
// with a bare operator delete. Derived classes that need one (IVP_Collision)
// declare it themselves.
// ============================================================================

class IVP_Environment;

class IVP_Time_Event
{
public:
    int32_t EventQueueHandle;

    virtual void simulate_time_event(IVP_Environment* Environment) = 0;

protected:
    IVP_Time_Event() {}
    ~IVP_Time_Event() {}
};
