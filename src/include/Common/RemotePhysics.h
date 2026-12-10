// CRemotePhysicsSimulation, the network physics interpolation of a remotely simulated object, and
// CRemotePhysicsController, the Ipion controller that owns one.
//
// Common.dll classes; Server.dll and freelancer.exe emit their own copy of the eight inline
// members of CRemotePhysicsSimulation (see Exports.h). Implemented in
// Physics/RemotePhysics.cpp.
//
// Retail: Common.dll, CRemotePhysicsSimulation and CRemotePhysicsController.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Object.h"
#include "Common/DeadReckonedVector.h"  // CDeadReckonedVector complete, for the inline copy ctor / operator=
#include "IVP/ivp_controller.h"  // IVP_Controller_Golem, CRemotePhysicsController's first base

#include <cmath>     // sqrt (CRemotePhysicsSimulation::CalcPositionError)
#include <new>

// ============================================================================
// CRemotePhysicsSimulation — network physics interpolation for remote objects.
//
// A Common.dll class; Server.dll imports it. Common.dll exports all sixteen members.
// Server.dll and freelancer.exe each export their own copy of eight inline members
// (GetSimulationTime, CalcPositionError, GetSampleCount, GetLatestUpdate, GetSample,
// SetLogging, the copy constructor and operator=) plus their own vftable. The three modules'
// copies of the eight are identical. The other seven members exist only in Common.dll.
//
// The port mirrors this with a class-level SHARED_INLINE_API (dllexport in Common, Server
// and the exe): the eight shared members are inline below, so each module emits its own
// copy and vftable; the seven Common-only members have their only bodies in
// src/Game/Common/Physics/RemotePhysics.cpp and the other modules bind to Common.lib's import
// thunks. Do not give those seven bodies to Server.dll or the exe: duplicate bodies drift.
// ============================================================================
class SHARED_INLINE_API CRemotePhysicsSimulation {
public:
    CRemotePhysicsSimulation();                                                  // Common only

    // Memberwise copy: each embedded CDeadReckonedVector through its own copy constructor,
    // then the trailing members.
    CRemotePhysicsSimulation(const CRemotePhysicsSimulation& other)
        : m_PositionDRV(other.m_PositionDRV)
        , m_OrientAxisXDRV(other.m_OrientAxisXDRV)
        , m_OrientAxisYDRV(other.m_OrientAxisYDRV)
        , m_Velocity(other.m_Velocity)
        , m_BlendFromVelocity(other.m_BlendFromVelocity)
        , m_BlendToVelocity(other.m_BlendToVelocity)
        , m_Orientation(other.m_Orientation)
        , m_ProjectedPosition(other.m_ProjectedPosition)
        , m_SampleCount(other.m_SampleCount)
        , m_SimulationTime(other.m_SimulationTime)
        , m_ConvergeWindow(other.m_ConvergeWindow)
        , m_Unread2D0{other.m_Unread2D0[0], other.m_Unread2D0[1]}
        , m_SyncBackoff(other.m_SyncBackoff)
        , m_Logging(other.m_Logging)
    {
    }

    virtual ~CRemotePhysicsSimulation();                                         // Common only
    // Feeds one network sample to the three
    // dead-reckoning sub-objects: the position verbatim, then the orientation's first two
    // basis columns from CI3DMathEngine::QuaternionToMatrix. Common only.
    virtual void RemoteUpdate(Vector const& position, Quaternion const& orientation,
                              double timestamp);

    // Memberwise assignment; no self-assignment test, as in the original.
    CRemotePhysicsSimulation& operator=(const CRemotePhysicsSimulation& other)
    {
        m_PositionDRV = other.m_PositionDRV;
        m_OrientAxisXDRV = other.m_OrientAxisXDRV;
        m_OrientAxisYDRV = other.m_OrientAxisYDRV;
        m_Velocity = other.m_Velocity;
        m_BlendFromVelocity = other.m_BlendFromVelocity;
        m_BlendToVelocity = other.m_BlendToVelocity;
        m_Orientation = other.m_Orientation;
        m_ProjectedPosition = other.m_ProjectedPosition;
        m_SampleCount = other.m_SampleCount;
        m_SimulationTime = other.m_SimulationTime;
        m_ConvergeWindow = other.m_ConvergeWindow;
        m_Unread2D0[0] = other.m_Unread2D0[0];
        m_Unread2D0[1] = other.m_Unread2D0[1];
        m_SyncBackoff = other.m_SyncBackoff;
        m_Logging = other.m_Logging;
        return *this;
    }

    // The accessors below read the position sub-object's fields directly.

    // The distance from point to the tracked position. x87: every term stays unrounded, so
    // every intermediate is a double. Summation order: (dx^2 + dz^2) + dy^2.
    double CalcPositionError(Vector const& point)
    {
        Vector const& tracked = m_PositionDRV.GetTrackedPosition();
        double const dx = (double)point.x - tracked.x;
        double const dy = (double)point.y - tracked.y;
        double const dz = (double)point.z - tracked.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }

    // The position DRV's sample 0.
    Vector GetLatestUpdate()
    {
        return m_PositionDRV.GetSample(0);
    }

    // No bounds check.
    Vector GetSample(int index)
    {
        return m_PositionDRV.GetSample(index);
    }

    unsigned long GetSampleCount()
    {
        return m_SampleCount;
    }

    double GetSimulationTime()
    {
        return m_SimulationTime;
    }

    void SetLogging(bool enable)
    {
        m_Logging = enable;
    }

    // Common only from here to the end of the public section.
    // Advance the simulation by dt seconds (Server.dll's Observer update).
    void Doit(double dt);

    // Whether the caller should force a resync of this object's dead-reckoned state.
    // observerPosition and position are two independently sampled positions (their
    // separation scales the tolerance); orientation is checked against the tracked basis
    // vectors. Details on the implementation.
    bool CheckForSync(Vector const& observerPosition, Vector const& position, Quaternion const& orientation);

    // Re-primes the trailing scratch/sync fields (sample count, simulation time, sync
    // backoff) without touching the DRV sub-objects or m_Logging.
    void Reset();

    // Gated on m_Logging. Writes to c:\flservertrace.txt (MP server, fopen "wt"
    // once, handle kept open) or appends to c:\client.updates (otherwise, fopen "a+" per call).

    void Tracef(char const* format, ...);  // retail: tracef

    // PhySys::GetVelocity reads m_Velocity of a CRemotePhysicsController's simulation base.
    Vector const& GetVelocity() const { return m_Velocity; }

private:
    // Three CDeadReckonedVector sub-objects (Common/DeadReckonedVector.h); every method the
    // simulation calls on them is non-virtual. None is a velocity: RemoteUpdate feeds the
    // position sample to the first and the first and second columns of the orientation's
    // rotation matrix (the world-space X and Y axes; Z follows from them) to the other
    // two. CheckForSync compares the same two columns.
    CDeadReckonedVector m_PositionDRV;        // position
    CDeadReckonedVector m_OrientAxisXDRV;     // orientation basis column 0
    CDeadReckonedVector m_OrientAxisYDRV;     // orientation basis column 1

protected:
    // The velocity Doit() publishes this tick: a lerp from m_BlendFromVelocity to
    // m_BlendToVelocity inside the blend window, the position DRV's ProjectVelocity after
    // it. Read by PhySys::GetVelocity, copied into the golem's TargetSpeed by
    // do_simulation_controller, seeded by the controller's ctor.
    Vector m_Velocity;

private:
    // m_Velocity as of the last RemoteUpdate: the lerp's "from".
    Vector m_BlendFromVelocity;
    // Velocity + 0.5*Acceleration*Window^2 of the new fit (RemoteUpdate): the lerp's "to".
    Vector m_BlendToVelocity;

protected:
    // The orthonormal basis Doit() rebuilds each tick, written by
    // CI3DMathEngine::MatrixToQuaternion in (W,X,Y,Z) order.
    Quaternion m_Orientation;
    // Mirror of m_PositionDRV.m_ProjectedPosition.
    Vector m_ProjectedPosition;
    unsigned long m_SampleCount;

private:
    double m_SimulationTime;
    // The blend window: RemoteUpdate copies m_PositionDRV.m_ConvergeWindow here, Reset
    // zeroes it, Doit compares the clock with it.
    double m_ConvergeWindow;
    // Eight bytes the copy ctor and operator= copy as two dwords; no other Common.dll code
    // reads or writes them (the ctor and Reset leave them alone). Their type is unknown.
    unsigned long m_Unread2D0[2];
    // CheckForSync's resync backoff timer: 5.0 from the ctor/Reset, doubled each time
    // m_SimulationTime outgrows it, back to 5.0 once a resync is forced.
    double m_SyncBackoff;
    bool m_Logging;
};

// ============================================================================
// CRemotePhysicsController -- the controller PhySys::RCBegin hangs off a remotely simulated
// object's GolemController. It has a CRemotePhysicsSimulation as its second base; its
// priority is IVP_Controller_Motion's.
//
// The original does not export it. Server.dll only names it in a dynamic_cast and then reads
// the simulation base's sample count and latest sample through the inline accessors. Defined
// in src/Game/Common/Physics/RemotePhysics.cpp.
// ============================================================================
class CRemotePhysicsController : public IVP_Controller_Golem, public CRemotePhysicsSimulation
{
public:
    // Both bases, RemoteUpdate(position, orientation, 0.0) through this class's override
    // (called directly), then the velocity, the body and the sample count back to zero.
    CRemotePhysicsController(IVP_Real_Object* inBody, FLControllerGolemParms const& parms,
                             Vector const& position, Quaternion const& orientation,
                             Vector const& velocity);

    virtual ~CRemotePhysicsController();

    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* affectedCores) override;

    virtual int beam_to_target(IVP_Event_Sim const* eventSim, int reason) override;

    virtual void RemoteUpdate(Vector const& position, Quaternion const& orientation,
                              double timestamp) override;

private:
    // The object's body; stored but never read.
    IVP_Real_Object* m_RealObject;
};
