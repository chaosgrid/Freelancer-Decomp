// Remote correction: CRemotePhysicsController and CRemotePhysicsSimulation make a remote
// object's body follow the position samples sent by the server.
//
// PhySys::RCBegin, RCSet and RCEnd start, feed and stop the correction. The controller class is
// declared in Common/RemotePhysics.h (Server.dll dynamic_casts to it).
//
// Retail: Common.dll, classes CRemotePhysicsController and CRemotePhysicsSimulation.

#include "PhySysInternal.h"
#include "Common/RemotePhysics.h"

using namespace CmnPhySys;

// ============================================================================
// Remote Correction (RC) -- CRemotePhysicsController
// ============================================================================
//
// The class is declared in Common/RemotePhysics.h (public: Server.dll dynamic_casts to it);
// its RTTI, both vftables and its layout are documented there.
//
// All three controller methods begin or end by enqueueing this->Core for wakeup
// (FUN_06348f50, IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation).

// Inlined into PhySys::RCBegin: the golem base, the CRemotePhysicsSimulation base at +0xd0,
// this class's RemoteUpdate called directly with time 0.0, then the velocity, the body and a
// zero sample count. The count is reset after RemoteUpdate so the seed sample does not count.
CRemotePhysicsController::CRemotePhysicsController(IVP_Real_Object* inBody,
                                                   FLControllerGolemParms const& parms,
                                                   Vector const& position,
                                                   Quaternion const& orientation,
                                                   Vector const& velocity)
    : IVP_Controller_Golem(inBody, parms)
    , CRemotePhysicsSimulation()
{
    CRemotePhysicsController::RemoteUpdate(position, orientation, 0.0);

    m_Velocity = velocity;                               // this+0x348
    m_RealObject = inBody;                                 // this+0x3b8
    m_SampleCount = 0;                                   // this+0x388
}

// FUN_06285aa0: the compiler's reverse-order base destruction, so the body is empty. FUN_06285a80
// is the scalar deleting destructor, LAB_06285de0 the this-adjusting thunk.
CRemotePhysicsController::~CRemotePhysicsController()
{
}

// FUN_062923a0, slot 1 of the CRemotePhysicsSimulation-side table (.rdata:0639ba2c): the base
// RemoteUpdate called directly, then the core wakeup.
void CRemotePhysicsController::RemoteUpdate(Vector const& position,
                                            Quaternion const& orientation,
                                            double timestamp)
{
    CRemotePhysicsSimulation::RemoteUpdate(position, orientation, timestamp);
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// LAB_062923e0, slot 4 of .rdata:0639ba38, overriding the golem's PD servo. It does not servo:
// it runs the dead reckoning one PSI forward, copies the result into the golem's target
// fields, keeps the golem's error accumulator up to date, and then beams the body onto the
// target every time.
void CRemotePhysicsController::do_simulation_controller(IVP_Event_Sim* eventSim,
                                                        IVP_U_Vector<IVP_Core>* affectedCores)
{
    (void)affectedCores;  // never read

    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);

    CRemotePhysicsSimulation::Doit((double)eventSim->delta_time);

    // Retail copies all four dwords of a stack IVP_U_Point, so +0x10 (hesse) gets an
    // unwritten stack slot; the port leaves +0x10 as it is.
    CurrentTargetPosition.k[0] = m_ProjectedPosition.x;
    CurrentTargetPosition.k[1] = m_ProjectedPosition.y;
    CurrentTargetPosition.k[2] = m_ProjectedPosition.z;

    // The same unwritten fourth dword goes into +0xb8 in retail; not reproduced.
    TargetSpeed.k[0] = m_Velocity.x;
    TargetSpeed.k[1] = m_Velocity.y;
    TargetSpeed.k[2] = m_Velocity.z;

    // The simulation's (W,X,Y,Z) quaternion into IVP's (x,y,z,w).
    CurrentTargetQuat.x = m_Orientation.x;
    CurrentTargetQuat.y = m_Orientation.y;
    CurrentTargetQuat.z = m_Orientation.z;
    CurrentTargetQuat.w = m_Orientation.w;

    IVP_U_Point delta;
    delta.k[0] = CurrentTargetPosition.k[0] - Core->MWorldFCore.vv.k[0];
    delta.k[1] = CurrentTargetPosition.k[1] - Core->MWorldFCore.vv.k[1];
    delta.k[2] = CurrentTargetPosition.k[2] - Core->MWorldFCore.vv.k[2];

    // The same core-shift block as the golem's integrator.
    if ((Body->flags & 0x0C00) == 0)
    {
        IVP_U_Point shiftWorld;
        Core->MWorldFCore.vmult(&Body->shift_core_f_object, &shiftWorld);
        delta.subtract(&delta, &shiftWorld);
    }

    // x87: the sum is never stored; decay factor 0.9f (DAT_0639c470).
    double const deltaQuadLength =
        ((double)delta.k[1] * delta.k[1] + (double)delta.k[2] * delta.k[2]) + (double)delta.k[0] * delta.k[0];
    SmoothedPositionErrorSq = (float)(deltaQuadLength + (double)SmoothedPositionErrorSq * (double)0.9f);

    beam_to_current_target(eventSim);
}

// FUN_06292570, slot 7 (the golem base's pure slot). Wakes the core, then beams for Reason 0
// and 1, nothing for anything else; returns 0 on every path.
int CRemotePhysicsController::beam_to_target(IVP_Event_Sim const* eventSim, int reason)
{
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);

    switch (reason)
    {
    case 0:
        beam_to_current_target(eventSim);
        break;
    case 1:
        beam_to_current_target(eventSim);
        return 0;
    default:
        break;
    }
    return 0;
}

// FUN_06285900. The angular velocity parameter is never read. Object is not null-tested.
void __cdecl PhySys::RCBegin(CSimple* object, Vector const& pos, Vector const& vel,
                             Quaternion const& orient, Vector const& angVel)
{
    (void)angVel;

    FLControllerGolemParms parms;

    // Retail copies a stack IVP_U_Point as four dwords, so parms+0x1c gets an unwritten slot.
    // Nothing reads it; the port keeps the 0.0f default.
    parms.MaxTranslationForce[0] = 1.0e12f;
    parms.MaxTranslationForce[1] = 1.0e12f;
    parms.MaxTranslationForce[2] = 1.0e12f;
    parms.MaxDeltaPosition = PhySys::g_RcMaxDeltaPosition;
    parms.DeltaOrientation = PhySys::g_RcMaxDeltaOrientation;
    parms.ForceFactor = 1.0f;
    parms.DampFactor = 1.0f;
    parms.TorqueFactor = 1.0f;
    parms.AngularDampFactor = 1.0f;
    parms.MaxTorque = 1.0e12f;

    // operator new(0x3c0) with retail's own null test: a failed allocation stores 0.
    IVP_Real_Object* const body = object->BodyPtr;
    CRemotePhysicsController* const controller =
        new (std::nothrow) CRemotePhysicsController(body, parms, pos, orient, vel);

    // The IVP_Controller subobject is at offset 0, so a null stays null.
    IVP_Controller* const asController = controller;
    object->GolemController = asController;
}

// FUN_06285b00. No dynamic cast: whatever controller is there is taken to be a
// CRemotePhysicsController. Object is not null-tested.
void __cdecl PhySys::RCSet(CSimple* object, Vector const& pos, Quaternion const& orient, double time)
{
    IVP_Controller* const rc = object->GolemController;
    if (rc != nullptr)
    {
        CRemotePhysicsSimulation* const sim =
            static_cast<CRemotePhysicsController*>(rc);            // this + 0xd0
        sim->RemoteUpdate(pos, orient, time);                     // virtual slot 1
    }
}

// FUN_06285b30. Object is not null-tested.
void __cdecl PhySys::RCEnd(CSimple* object)
{
    IVP_Controller* const rc = object->GolemController;
    if (rc != nullptr)
    {
        delete rc;
        object->GolemController = nullptr;
    }
}

// CRemotePhysicsSimulation's eight members retail compiled into Common.dll, Server.dll and
// freelancer.exe (GetSimulationTime, CalcPositionError, GetSampleCount, GetLatestUpdate,
// GetSample, SetLogging, the copy constructor and operator=) are inline in Common/RemotePhysics.h.

// ============================================================================
// CRemotePhysicsSimulation -- the seven members Common.dll exports and Server.dll
// does not. Several take a hidden return / out pointer
// in addition to their declared arguments.
//
// Helper leaves, expanded by hand below:
//   FUN_0628b030  Vector(float X, float Y, float Z) -- Vec3Assign (INIReader.h).
//   FUN_06288800  Out = A - B.
//   FUN_06347e60  |*This|.
//   FUN_06391cf0  Acquire3DMathEngine().
//
// Constants (from the data bytes): 0.5f DAT_0639c13c, 1e-5f DAT_0639b984, 1.0f DAT_0639a1d0;
// doubles 1.0, 10.0, 0.002, 500.0, and the sync tolerances 2.0 / 0.5 below.
// ============================================================================

// Variables local to this file.
namespace
{
    // .data:063eb390 / 063eb398, the sync tolerances CheckForSync scales by BlendScale. Retail has
    // only one read of each and no writer; if a writer ever turns up, these must become settable
    // globals.
    double g_RemoteSyncPositionTolerance = 2.0;   // .data:063eb390
    double g_RemoteSyncOrientTolerance   = 0.5;   // .data:063eb398

    // DAT_063fc104: the c:\flservertrace.txt handle tracef keeps open for the life of the
    // process.
    FILE* g_RemotePhysTraceFile = nullptr;
} // namespace

// FUN_06291bb0 (ordinal 3754). __cdecl varargs, so `this` is the first stack argument. Not
// called anywhere in retail or the port; it exists only as an export.

void CRemotePhysicsSimulation::Tracef(char const* format, ...)
{
    if (!m_Logging)
        return;

    char buffer[0x400];
    va_list args;
    va_start(args, format);
    vsprintf(buffer, format, args);
    va_end(args);

    if (!IsMPServer())
    {
        // One fopen/fprintf/fclose per call; no null test, as in retail.
        FILE* file = fopen("c:\\client.updates", "a+");
        fprintf(file, "%s", buffer);
        fclose(file);
        return;
    }

    // MP server: the handle is opened once and never closed.
    if (g_RemotePhysTraceFile == nullptr)
        g_RemotePhysTraceFile = fopen("c:\\flservertrace.txt", "wt");
    fputs(buffer, g_RemotePhysTraceFile);
    fflush(g_RemotePhysTraceFile);
}

// FUN_06291c70 (ordinal 180). Retail inlines the three CDeadReckonedVector default
// constructors and then an exact copy of Reset's body; expressed here as member construction
// plus a call to Reset. Retail writes nothing at +0x29c (the quaternion Doit rebuilds),
// +0x2bc, +0x2d0 or +0x2e0: m_Logging keeps whatever the allocation held until SetLogging.
CRemotePhysicsSimulation::CRemotePhysicsSimulation()
{
    Reset();
}

// The copy constructor (FUN_062835b0, ordinal 179) and operator= (FUN_06283b30, ordinal 742)
// are inline in Common/RemotePhysics.h.

// FUN_06291d50 (ordinal 571): only vptr stores; the class owns no heap memory.
CRemotePhysicsSimulation::~CRemotePhysicsSimulation()
{
}

// FUN_06291d70 (ordinal 1936). Re-primes only the trailing scratch fields: not the three
// sub-objects, not the +0x29c quaternion, not m_Logging.
void CRemotePhysicsSimulation::Reset()
{
    // The published velocity, its blend-from and blend-to values, and the mirror of the
    // position DRV's m_ProjectedPosition.
    Vec3Assign(&m_Velocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_BlendFromVelocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_BlendToVelocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_ProjectedPosition, 0.0f, 0.0f, 0.0f);

    m_SampleCount = 0;
    // +0x2d0 is left alone.
    m_ConvergeWindow = 0.0;
    m_SimulationTime = 0.0;
    m_SyncBackoff = 5.0;
}

// FUN_06291e10, vtable slot 1 (ordinal 1931). The only thing that feeds the three
// dead-reckoners a network sample: the position verbatim, and the orientation as the first
// two columns of its rotation matrix (two distinct axis vectors, neither a velocity).
void CRemotePhysicsSimulation::RemoteUpdate(Vector const& position,
                                            Quaternion const& orientation,
                                            double timestamp)
{
    // The engine is not tested for null, as in retail.
    Matrix basis;
    CI3DMathEngine* const math = Acquire3DMathEngine();
    math->QuaternionToMatrix(basis, orientation);

    m_PositionDRV.AddSample(position, timestamp);

    Vector axisX;                                           // column 0
    axisX.x = basis.e[0][0];
    axisX.y = basis.e[1][0];
    axisX.z = basis.e[2][0];
    m_OrientAxisXDRV.AddSample(axisX, timestamp);

    Vector axisY;                                           // column 1
    axisY.x = basis.e[0][1];
    axisY.y = basis.e[1][1];
    axisY.z = basis.e[2][1];
    m_OrientAxisYDRV.AddSample(axisY, timestamp);

    ++m_SampleCount;

    m_BlendFromVelocity = m_Velocity;

    // Read after AddSample re-fitted the quadratic. x87: the window is used once as a double
    // and once as a float copy.
    double const windowD = m_PositionDRV.ConvergeTime();
    float const windowF = (float)windowD;

    Vector const& accel = m_PositionDRV.GetAcceleration();
    Vector const& velocity = m_PositionDRV.GetVelocity();

    float const halfAccelX = accel.x * 0.5f;
    float const halfAccelY = accel.y * 0.5f;
    float const halfAccelZ = accel.z * 0.5f;

    float const scaledX = (float)(halfAccelX * windowD);
    float const scaledY = (float)(halfAccelY * windowD);
    float const scaledZ = (float)(halfAccelZ * windowD);

    // x87: the y and z products by WindowF are rounded first; x is added unrounded.
    float const productY = scaledY * windowF;
    float const productZ = scaledZ * windowF;
    Vec3Assign(&m_BlendToVelocity,
               (float)((double)scaledX * windowF + velocity.x),
               productY + velocity.y,
               productZ + velocity.z);

    // The window Doit's blend test compares the simulation clock against.
    m_ConvergeWindow = m_PositionDRV.ConvergeTime();
    m_SimulationTime = 0.0;
}

// FUN_06291fe0 (ordinal 1381). Advance the clock and the three dead-reckoners; renormalise
// both orientation dead-reckoners' projected and tracked vectors (dead-reckoning a unit vector
// does not keep it unit); rebuild an orthonormal basis from the two projected axes for
// MatrixToQuaternion; publish a velocity.
void CRemotePhysicsSimulation::Doit(double dt)
{
    m_SimulationTime += dt;
    m_PositionDRV.Doit(dt);
    m_OrientAxisXDRV.Doit(dt);
    m_OrientAxisYDRV.Doit(dt);

    // Retail inlines these four (normalise only when the length is strictly greater than
    // 1e-5f); they are the same instructions as CDeadReckonedVector's Normalize members.
    m_OrientAxisXDRV.NormalizeProjectedPosition();
    m_OrientAxisXDRV.NormalizeTrackedPosition();
    m_OrientAxisYDRV.NormalizeProjectedPosition();
    m_OrientAxisYDRV.NormalizeTrackedPosition();

    // Gram-Schmidt, then a cross product.
    Vector const& u = m_OrientAxisXDRV.GetProjectedPosition();
    Vector const& w = m_OrientAxisYDRV.GetProjectedPosition();

    // x87: summed z, y, x and never stored.
    double const dot = ((double)w.z * u.z + (double)w.y * u.y) + (double)w.x * u.x;

    Vector proj;
    Vec3Assign(&proj, (float)(u.x * dot), (float)(u.y * dot), (float)(u.z * dot));

    Vector perp;
    Vec3Assign(&perp, w.x - proj.x, w.y - proj.y, w.z - proj.z);

    // Retail guards the four normalisations above with an epsilon but not this one. x87: the
    // length and reciprocal stay unrounded.
    double const invPerpLen =
        1.0f / sqrt(((double)perp.x * perp.x + (double)perp.y * perp.y) + (double)perp.z * perp.z);
    Vector v;
    Vec3Assign(&v, (float)(perp.x * invPerpLen), (float)(perp.y * invPerpLen),
               (float)(perp.z * invPerpLen));

    // cross(U, V), each component one unrounded expression in retail's operand order.
    Vector cross;
    Vec3Assign(&cross,
               (float)((double)v.z * u.y - (double)u.z * v.y),
               (float)((double)u.z * v.x - (double)v.z * u.x),
               (float)((double)v.y * u.x - (double)u.y * v.x));

    // Columns U, V and U x V: a right-handed orthonormal frame.
    Matrix const basis(u.x, v.x, cross.x,
                       u.y, v.y, cross.y,
                       u.z, v.z, cross.z);

    // Written directly into m_Orientation; the engine is not tested for null.
    CI3DMathEngine* const math = Acquire3DMathEngine();
    math->MatrixToQuaternion(m_Orientation, basis);

    m_ProjectedPosition = m_PositionDRV.GetProjectedPosition();

    // Blend strictly inside the window; at or past it (NaN included) ProjectVelocity.
    Vector published;
    if (m_SimulationTime < m_ConvergeWindow)
    {
        // FUN_06292340: Out = (To - From) * t + From, t rounded to float though the divide is
        // double; each component rounded once.
        float const t = (float)(m_SimulationTime / m_ConvergeWindow);
        Vector const& from = m_BlendFromVelocity;
        Vector const& to = m_BlendToVelocity;
        Vec3Assign(&published,
                   (float)(((double)to.x - from.x) * t + from.x),
                   (float)(((double)to.y - from.y) * t + from.y),
                   (float)(((double)to.z - from.z) * t + from.z));
    }
    else
    {
        // The argument is m_SimulationTime, not Dt.
        published = m_PositionDRV.ProjectVelocity(m_SimulationTime);
    }
    m_Velocity = published;
}

// FUN_062925c0 (ordinal 1263): should the caller force a resync? Four reasons, in order:
//   1. the simulation clock has outgrown the backoff window;
//   2. the position error exceeds 2.0 * BlendScale;
//   3. the world-X basis error exceeds 0.5 * BlendScale;
//   4. the world-Y basis error exceeds 0.5 * BlendScale.
// Retail quirk kept: reason 1 doubles the backoff and returns without reseeding it; reasons
// 2-4 reseed it to 5.0. Every test is strictly greater (equality and NaN do not resync).
bool CRemotePhysicsSimulation::CheckForSync(Vector const& observerPosition,
                                            Vector const& position,
                                            Quaternion const& orientation)
{
    if (m_SimulationTime > m_SyncBackoff)
    {
        m_SyncBackoff += m_SyncBackoff;
        return true;
    }

    // The tolerance scale: the further apart the two sampled positions already are, the
    // looser every threshold. 1.0 up to 500, then |m_P1 - m_P2| * 0.002, clamped at 10.0.
    double blendScale = 1.0;
    {
        // Retail keeps these at x87 extended precision; double is the closest available.
        double const dx = (double)observerPosition.x - position.x;
        double const dy = (double)observerPosition.y - position.y;
        double const dz = (double)observerPosition.z - position.z;
        // Retail's summation order: (Dz^2 + Dx^2) + Dy^2.
        double const sampleDist = sqrt((dz * dz + dx * dx) + dy * dy);
        if (sampleDist > 500.0)
        {
            blendScale = sampleDist * 0.002;
            if (blendScale > 10.0)
                blendScale = 10.0;
        }
    }

    // Position error against the position dead-reckoner's m_TrackedPosition; the differences
    // are rounded to float first.
    bool forceSync = false;
    {
        Vector const& tracked = m_PositionDRV.GetTrackedPosition();
        float const ex = position.x - tracked.x;
        float const ey = position.y - tracked.y;
        float const ez = position.z - tracked.z;
        // (Ey^2 + Ez^2) + Ex^2.
        double const posError = sqrt(((double)ey * ey + (double)ez * ez) + (double)ex * ex);
        if (posError > g_RemoteSyncPositionTolerance * blendScale)
            forceSync = true;
    }

    if (!forceSync)
    {
        // The engine is not tested for null.
        Matrix basis;
        CI3DMathEngine* const math = Acquire3DMathEngine();
        math->QuaternionToMatrix(basis, orientation);

        // One product reused for both axis tests.
        double const axisThreshold = g_RemoteSyncOrientTolerance * blendScale;

        // Column 0 against the world-X dead-reckoner's m_TrackedPosition. (Xy^2 + Xz^2) + Xx^2.
        Vector const& axisXTracked = m_OrientAxisXDRV.GetTrackedPosition();
        float const xx = basis.e[0][0] - axisXTracked.x;
        float const xy = basis.e[1][0] - axisXTracked.y;
        float const xz = basis.e[2][0] - axisXTracked.z;
        double const axisXError = sqrt(((double)xy * xy + (double)xz * xz) + (double)xx * xx);
        if (axisXError > axisThreshold)
        {
            forceSync = true;
        }
        else
        {
            // Column 1 against the world-Y dead-reckoner. x87: only Yx is rounded to float; Yy
            // and Yz stay unrounded. (Yz^2 + Yy^2) + Yx^2.
            Vector const& axisYTracked = m_OrientAxisYDRV.GetTrackedPosition();
            float const yx = basis.e[0][1] - axisYTracked.x;
            double const yy = (double)basis.e[1][1] - axisYTracked.y;
            double const yz = (double)basis.e[2][1] - axisYTracked.z;
            double const axisYError = sqrt((yz * yz + yy * yy) + (double)yx * yx);
            if (axisYError > axisThreshold)
                forceSync = true;
        }
    }

    if (forceSync)
    {
        m_SyncBackoff = 5.0;
    }
    return forceSync;
}

