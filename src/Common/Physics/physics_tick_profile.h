// FPhysicsTickScope: times a section of the physics tick for the profile installed with
// PhySys::SetTickProfile, or does nothing when profiling is not compiled in.
//
// Private to Common.dll, including its Ipion translation units. The profile types are in
// common_tick_profile.h and the implementation is in physics_tick_profile.cpp.
//
// Port-only: diagnostics added to measure the physics step.

#pragma once

#include "common_tick_profile.h"

// Private to Common.dll (including its IVP translation units).
#if FREELANCER_ENABLE_TICK_PROFILE
class FPhysicsTickScope
{
public:
    explicit FPhysicsTickScope(EPhysicsTickSection InSection);
    ~FPhysicsTickScope();
    void Stop();
    FPhysicsTickScope(FPhysicsTickScope const&) = delete;
    FPhysicsTickScope& operator=(FPhysicsTickScope const&) = delete;

private:
    FPhysicsTickProfile* Profile;
    EPhysicsTickSection Section;
    int64_t Start;
};

#else
class FPhysicsTickScope
{
public:
    explicit FPhysicsTickScope(EPhysicsTickSection) {}
    void Stop() {}
    FPhysicsTickScope(FPhysicsTickScope const&) = delete;
    FPhysicsTickScope& operator=(FPhysicsTickScope const&) = delete;
};
#endif
