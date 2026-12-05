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
// A Common.dll class (vftable ordinal 1023, .rdata:0639b994); Server.dll imports it.
//
// Exports differ per member. Retail Common.dll exports all sixteen; Server.dll
// and FreeLancer.exe each export their own copy of eight inline members plus their own
// vftable (Common / Server / exe):
//   GetSimulationTime  0x23500 / 0x2380 / 0053fcd0   CalcPositionError 0x23510 / 0x2390 / 0053fce0
//   GetSampleCount     0x23540 / 0x23c0 / 0053fd10   GetLatestUpdate   0x23550 / 0x23d0 / 0053fd20
//   GetSample          0x23570 / 0x23f0 / 0053fd40   SetLogging        0x235a0 / 0x2420 / 0053fd70
//   copy ctor          0x235b0 / 0x2430 / 0053fd80   operator=         0x23b30 / 0x29b0 / 00540300
//   vftable            0x13b994 / 0x84f18 / .rdata:005df89c
// Common only: default ctor 0x31c70, dtor 0x31d50, Reset 0x31d70, RemoteUpdate 0x31e10,
// Doit 0x31fe0, CheckForSync 0x325c0, tracef 0x31bb0. Server's own vftable slots still
// resolve into Common (slot 1 JMPs to the imported RemoteUpdate, slot 0's deleting dtor to
// the imported dtor). The three modules' copies of the eight are identical.
//
// The port mirrors this with a class-level SHARED_INLINE_API (dllexport in Common, Server
// and the exe): the eight shared members are inline below, so each module emits its own
// copy and vftable; the seven Common-only members have their only bodies in
// src/Game/Common/Physics/RemotePhysics.cpp and the other modules bind to Common.lib's import
// thunks. Do not give those seven bodies to Server.dll or the exe: duplicate bodies drift.
//
// Size 0x2E8 (stride pushed by the vector deleting dtor at .text:0628417a): the trailing
// bool at +0x2E0 is padded to the class's 8-byte alignment.
// Vtable: two slots, the vector deleting dtor (.text:06284160) and RemoteUpdate
// (.text:06291e10).
// ============================================================================
class SHARED_INLINE_API CRemotePhysicsSimulation {
public:
    CRemotePhysicsSimulation();                                                  // Common only

    // Copy constructor -- Common .text:062835b0. Retail's compiler-generated memberwise
    // copy: each embedded CDeadReckonedVector via its own (implicit) copy ctor, which
    // stamps the module's own ??_7CDeadReckonedVector, then the trailing members, then
    // this's vptr last. Only padding is left unwritten (+0x2bc, +0x2e1..+0x2e7).
    CRemotePhysicsSimulation(const CRemotePhysicsSimulation& other)
        : m_PositionDRV(other.m_PositionDRV)
        , m_OrientAxisXDRV(other.m_OrientAxisXDRV)
        , m_OrientAxisYDRV(other.m_OrientAxisYDRV)
        , m_Velocity(other.m_Velocity)                          // +0x278
        , m_BlendFromVelocity(other.m_BlendFromVelocity)        // +0x284
        , m_BlendToVelocity(other.m_BlendToVelocity)            // +0x290
        , m_Orientation(other.m_Orientation)                    // +0x29c
        , m_ProjectedPosition(other.m_ProjectedPosition)        // +0x2ac
        , m_SampleCount(other.m_SampleCount)                    // +0x2b8
        , m_SimulationTime(other.m_SimulationTime)              // +0x2c0
        , m_ConvergeWindow(other.m_ConvergeWindow)              // +0x2c8
        , m_Unread2D0{other.m_Unread2D0[0], other.m_Unread2D0[1]}  // +0x2d0
        , m_SyncBackoff(other.m_SyncBackoff)                    // +0x2d8
        , m_Logging(other.m_Logging)                          // +0x2e0
    {
    }

    virtual ~CRemotePhysicsSimulation();                                         // vtable slot 0, Common only
    // vtable slot 1 (.text:06291e10). Feeds one network sample to the three
    // dead-reckoning sub-objects: the position verbatim, then the orientation's first two
    // basis columns from CI3DMathEngine::QuaternionToMatrix. Common only.
    virtual void RemoteUpdate(Vector const& position, Quaternion const& orientation,
                              double timestamp);

    // operator= -- Common .text:06283b30. Compiler-generated memberwise assignment; no
    // vptr writes and no self-assignment test, as in retail.
    CRemotePhysicsSimulation& operator=(const CRemotePhysicsSimulation& other)
    {
        m_PositionDRV = other.m_PositionDRV;
        m_OrientAxisXDRV = other.m_OrientAxisXDRV;
        m_OrientAxisYDRV = other.m_OrientAxisYDRV;
        m_Velocity = other.m_Velocity;                                // +0x278
        m_BlendFromVelocity = other.m_BlendFromVelocity;              // +0x284
        m_BlendToVelocity = other.m_BlendToVelocity;                  // +0x290
        m_Orientation = other.m_Orientation;                          // +0x29c
        m_ProjectedPosition = other.m_ProjectedPosition;              // +0x2ac
        m_SampleCount = other.m_SampleCount;                          // +0x2b8
        m_SimulationTime = other.m_SimulationTime;                    // +0x2c0
        m_ConvergeWindow = other.m_ConvergeWindow;                    // +0x2c8
        m_Unread2D0[0] = other.m_Unread2D0[0];                        // +0x2d0
        m_Unread2D0[1] = other.m_Unread2D0[1];                        // +0x2d4
        m_SyncBackoff = other.m_SyncBackoff;                          // +0x2d8
        m_Logging = other.m_Logging;                                // +0x2e0
        return *this;
    }

    // The accessors below read the position sub-object's fields directly, as retail does
    // (e.g. this+0x74 = m_PositionDRV(+0x08) + m_TrackedPosition(+0x6c)).

    // CalcPositionError -- Common .text:06283510. Every term stays on the x87 stack and
    // the FSQRT result is returned in ST0, so the port keeps every intermediate in double.
    // Summation order is retail's: (Dx^2 + Dz^2) + Dy^2.
    double CalcPositionError(Vector const& point)
    {
        Vector const& tracked = m_PositionDRV.m_TrackedPosition;      // this+0x74
        double const dx = (double)point.x - tracked.x;
        double const dy = (double)point.y - tracked.y;
        double const dz = (double)point.z - tracked.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }

    // Common .text:06283550: the position DRV's Samples[0].
    Vector GetLatestUpdate()
    {
        return m_PositionDRV.m_Samples[0];                             // this+0x10
    }

    // Common .text:06283570. No bounds check.
    Vector GetSample(int index)
    {
        return m_PositionDRV.m_Samples[index];                         // this+0x10+Index*0xc
    }

    // Common .text:06283540.
    unsigned long GetSampleCount()
    {
        return m_SampleCount;
    }

    // Common .text:06283500.
    double GetSimulationTime()
    {
        return m_SimulationTime;
    }

    // Common .text:062835a0.
    void SetLogging(bool enable)
    {
        m_Logging = enable;
    }

    // Common only from here to the end of the public section.
    // Doit — advance simulation by Dt seconds (Server.dll's Observer update).
    void Doit(double dt);

    // Common.dll.c 0x325c0: whether the caller should force a resync of this object's
    // dead-reckoned state. Param1/Param2 are two independently sampled positions (their
    // separation scales the tolerance); Param3 is the orientation checked against the
    // tracked basis vectors. Details on the implementation.
    bool CheckForSync(Vector const& param1, Vector const& param2, Quaternion const& param3);

    // Common.dll.c 0x31d70: re-primes the trailing scratch/sync fields (sample count,
    // simulation time, sync backoff) without touching the DRV sub-objects or m_Logging.
    void Reset();

    // FUN_06291bb0: gated on m_Logging. Writes to c:\flservertrace.txt (MP server, fopen "wt"
    // once, handle kept open) or appends to c:\client.updates (otherwise, fopen "a+" per call).

    void Tracef(char const* format, ...);  // retail: tracef

public:
    // Data members are public: PhySys::GetVelocity (.text:06285823) reads m_Velocity
    // of a CRemotePhysicsController's simulation base directly.
    //
    // No explicit padding after the vptr: the class is 8-aligned (doubles), so MSVC
    // already starts the first DRV at +0x08.
    // Three CDeadReckonedVector sub-objects (Common/DeadReckonedVector.h, 0xD0 each); every method the
    // simulation calls on them is non-virtual. None is a velocity: RemoteUpdate feeds the
    // position sample to the first and the first and second columns of the orientation's
    // rotation matrix (the world-space X and Y axes; Z follows from them) to the other
    // two. CheckForSync compares the same two columns.
    CDeadReckonedVector m_PositionDRV;        // +0x08   position
    CDeadReckonedVector m_OrientAxisXDRV;     // +0xD8   orientation basis column 0
    CDeadReckonedVector m_OrientAxisYDRV;     // +0x1A8  orientation basis column 1
    // The velocity Doit() publishes this tick: a lerp from m_BlendFromVelocity to
    // m_BlendToVelocity inside the blend window, the position DRV's ProjectVelocity after
    // it. Read by PhySys::GetVelocity, copied into the golem's TargetSpeed by
    // do_simulation_controller, seeded by the controller's ctor.
    Vector m_Velocity;                        // +0x278
    // m_Velocity as of the last RemoteUpdate: the lerp's "from".
    Vector m_BlendFromVelocity;               // +0x284
    // Velocity + 0.5*Acceleration*Window^2 of the new fit (RemoteUpdate): the lerp's "to".
    Vector m_BlendToVelocity;                 // +0x290
    // The orthonormal basis Doit() rebuilds each tick, written by
    // CI3DMathEngine::MatrixToQuaternion in (W,X,Y,Z) order.
    Quaternion m_Orientation;                 // +0x29C
    // Mirror of m_PositionDRV.m_ProjectedPosition.
    Vector m_ProjectedPosition;               // +0x2AC
    unsigned long m_SampleCount;              // +0x2B8
    // (+0x2BC: alignment padding, not copied by the copy ctor / operator=)
    double m_SimulationTime;                  // +0x2C0
    // The blend window: RemoteUpdate copies m_PositionDRV.m_ConvergeWindow here, Reset
    // zeroes it, Doit compares the clock with it.
    double m_ConvergeWindow;                  // +0x2C8
    // Eight bytes the copy ctor and operator= copy as two dwords; no other Common.dll code
    // reads or writes them (the ctor and Reset leave them alone). Their type is unknown.
    unsigned long m_Unread2D0[2];             // +0x2D0
    // CheckForSync's resync backoff timer: 5.0 from the ctor/Reset, doubled each time
    // m_SimulationTime outgrows it, back to 5.0 once a resync is forced.
    double m_SyncBackoff;                     // +0x2D8
    bool m_Logging;                          // +0x2E0
};

static_assert(offsetof(CRemotePhysicsSimulation, m_PositionDRV) == 0x08, "CRPS +0x08");
static_assert(offsetof(CRemotePhysicsSimulation, m_OrientAxisXDRV) == 0xD8, "CRPS +0xd8");
static_assert(offsetof(CRemotePhysicsSimulation, m_OrientAxisYDRV) == 0x1A8, "CRPS +0x1a8");
static_assert(offsetof(CRemotePhysicsSimulation, m_Velocity) == 0x278, "CRPS +0x278");
static_assert(offsetof(CRemotePhysicsSimulation, m_Orientation) == 0x29C, "CRPS +0x29c");
static_assert(offsetof(CRemotePhysicsSimulation, m_ProjectedPosition) == 0x2AC, "CRPS +0x2ac");
static_assert(offsetof(CRemotePhysicsSimulation, m_SampleCount) == 0x2B8, "CRPS +0x2b8");
static_assert(offsetof(CRemotePhysicsSimulation, m_SimulationTime) == 0x2C0, "CRPS +0x2c0");
static_assert(offsetof(CRemotePhysicsSimulation, m_ConvergeWindow) == 0x2C8, "CRPS +0x2c8");
static_assert(offsetof(CRemotePhysicsSimulation, m_SyncBackoff) == 0x2D8, "CRPS +0x2d8");
static_assert(offsetof(CRemotePhysicsSimulation, m_Logging) == 0x2E0, "CRPS +0x2e0");

// Retail's element stride from the vector deleting destructor; no STL member, so safe.
static_assert(sizeof(CRemotePhysicsSimulation) == 0x2E8, "CRemotePhysicsSimulation sizeof 0x2e8");

// ============================================================================
// CRemotePhysicsController -- the object PhySys::RCBegin hangs off CObject+0x60 for a
// remotely simulated object. It has a CRemotePhysicsSimulation as its second base.
//
// RTTI: TypeDescriptor .data:063eadf4, hierarchy descriptor .rdata:063a6af8 (multiple
// inheritance; CRemotePhysicsSimulation at mdisp 0xd0).
// Vftables:
//   .rdata:0639ba38 (IVP_Controller_Golem base, +0x00), eight slots: [0..3] inherited,
//     [4] 062923e0 do_simulation_controller, [5] 06285a70 get_controller_priority
//     (IVP_Controller_Motion's, 500), [6] 06285a80 scalar deleting dtor, [7] 06292570
//     beam_to_target.
//   .rdata:0639ba2c (CRemotePhysicsSimulation base, +0xd0): [0] 06285de0 this-adjusting
//     dtor thunk, [1] 062923a0 RemoteUpdate.
// Layout (operator new(0x3c0), .text:06285962): +0x000 IVP_Controller_Golem (0xd0),
// +0x0d0 CRemotePhysicsSimulation (0x2e8), +0x3b8 m_RealObject (the CObject's +0x54 body;
// stored but never read by Common).
//
// Not exported by retail. Server.dll only names it in an __RTDynamicCast (FUN_06d4ccd0)
// and then reads the simulation base's sample count and latest sample through the inline
// accessors. Defined in src/Game/Common/Physics/RemotePhysics.cpp.
// ============================================================================
class CRemotePhysicsController : public IVP_Controller_Golem, public CRemotePhysicsSimulation
{
public:
    // Inlined by retail into PhySys::RCBegin: both bases, the two vptrs,
    // RemoteUpdate(Pos, Orient, 0.0) through this class's override (called directly), then
    // the velocity into +0x348, the body into +0x3b8 and the sample count back to zero.
    CRemotePhysicsController(IVP_Real_Object* inBody, FLControllerGolemParms const& parms,
                             Vector const& position, Quaternion const& orientation,
                             Vector const& velocity);

    // FUN_06285aa0 (body) / FUN_06285a80 (scalar deleting) / LAB_06285de0 (thunk).
    virtual ~CRemotePhysicsController();

    // LAB_062923e0
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* affectedCores) override;

    // FUN_06292570
    virtual int beam_to_target(IVP_Event_Sim const* eventSim, int reason) override;

    // FUN_062923a0
    virtual void RemoteUpdate(Vector const& position, Quaternion const& orientation,
                              double timestamp) override;

public:
    IVP_Real_Object* m_RealObject;  // +0x3b8
};

static_assert(sizeof(CRemotePhysicsController) == 0x3C0,
              "CRemotePhysicsController is operator new(0x3c0) at .text:06285962");
