// Declarations of IVP_Anomaly_Manager and IVP_Anomaly_Limits: the environment's policy for
// objects that violate its limits (speed, angular speed, collisions per PSI) and the limits.
//
// The environment creates and keeps both. The field roles are in the comments below.
//
// Retail: Common.dll (Ipion physics), IVP_Anomaly_Manager, IVP_Anomaly_Limits.

#pragma once

#include "Common/INIReader.h" // For Vector
#include <cstddef>
#include <cstdint>

class IVP_Core;
class IVP_Environment;
class IVP_Real_Object;
class IVP_Ledge_Mindist;

// IVP_Anomaly_Limits: the limits the anomaly manager enforces. The environment
// creates it with an argument of 1, a "delete with the environment" flag that
// EnvironmentWillBeDeleted tests. Field roles come from their consumers:
//   MaxVelocity: MaxVelocityExceeded rescales to 0.99f * it; DoImpactSystem
//         compares |speed|^2 against its square.
//   MaxCollisionsPerPsi (70000): compared against IVP_Core::PendingImpactCount
//         by CommitCoreVelocityImmediate.
//   MaxAngularVelocityPerPsi: times the environment's inv_delta_time in
//         MaxAngularVelocityExceeded and in DoImpactSystem's tail.
class IVP_Anomaly_Limits
{
public:
    explicit IVP_Anomaly_Limits(int32_t bDeleteWithEnvironment);

    // Deletes this when the flag is set; the Environment* argument is ignored.
    virtual void EnvironmentWillBeDeleted(IVP_Environment* Env);
    virtual ~IVP_Anomaly_Limits();

    // The constructor argument, 1 for the environment-owned singleton.
    int32_t bDeleteOnEnvironmentDelete;
    float   MaxVelocity;
    int32_t MaxCollisionsPerPsi;
    float   MaxAngularVelocityPerPsi;   // 1.5707964f (pi/2)
};

// IVP_Anomaly_Manager: the environment's policy for objects that violate the
// limits. The environment creates it with an argument of 1, the same "delete
// with the environment" flag as the limits; every caller reaches it through the
// core's environment, together with the limits.
class IVP_Anomaly_Manager
{
public:
    explicit IVP_Anomaly_Manager(int32_t bDeleteWithEnvironment);

    // Rescales *Speed to Limits->MaxVelocity * 0.99f. `this` and `Core` are
    // unused by the base body.
    virtual void MaxVelocityExceeded(IVP_Anomaly_Limits* Limits, IVP_Core* Core, Vector* Speed);

    // The same with the bound
    // Core->Environment->inv_delta_time * Limits->MaxAngularVelocityPerPsi * 0.9f.
    virtual void MaxAngularVelocityExceeded(IVP_Anomaly_Limits* Limits, IVP_Core* Core, Vector* RotSpeed);

    // The library's inter_penetration(mindist, object0, object1). Its caller is
    // IVP_Ledge_Mindist::mindist_rescue_push, which passes (this mindist,
    // synapse[0] object, synapse[1] object). When neither core is fixed, or the
    // fixed side's synapse is not a vertex / edge / face, both objects are pushed
    // apart (solve_inter_penetration_simple); otherwise the free object is pushed
    // out along the face normal of the fixed object's ledge that is farthest in
    // front of it. Body in ivp_environment.cpp.
    virtual void inter_penetration(IVP_Ledge_Mindist* Mindist, IVP_Real_Object* Object0, IVP_Real_Object* Object1);

    // Pushes the two objects apart along the line between their cores.
    // Non-virtual; its only callers are inter_penetration's two early exits.
    // Library name solve_inter_penetration_simple.
    void solve_inter_penetration_simple(IVP_Real_Object* Object0, IVP_Real_Object* Object1);

    // Returns 1 (always allows the freeze). CommitCoreVelocityImmediate calls it
    // when a core's PendingImpactCount exceeds Limits->MaxCollisionsPerPsi.
    virtual int32_t MaxCollisionsExceededCheckFreezing(IVP_Anomaly_Limits* Limits, IVP_Core* Core);

    // As IVP_Anomaly_Limits::EnvironmentWillBeDeleted, through this class's
    // destructor. Called by ~IVP_Environment.
    virtual void EnvironmentWillBeDeleted(IVP_Environment* Env);

    // The library's get_push_speed_penetration: 2 * |gravity| * delta_time of
    // Object0's environment. Returned as double: solve_inter_penetration_simple
    // rounds it to float, inter_penetration multiplies the unrounded value.
    virtual double get_push_speed_penetration(IVP_Real_Object* Object0, IVP_Real_Object* Object1);

    virtual ~IVP_Anomaly_Manager();

    // The constructor argument, 1 for the environment-owned singleton.
    int32_t bDeleteOnEnvironmentDelete;
};
