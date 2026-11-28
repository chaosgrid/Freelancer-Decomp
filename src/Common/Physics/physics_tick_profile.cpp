// The physics tick profiler: FPhysicsTickScope times a section of the physics tick and adds the
// ticks to the profile installed by PhySys::SetTickProfile.
//
// It is compiled in only when FREELANCER_ENABLE_TICK_PROFILE is set; otherwise SetTickProfile
// does nothing. The declarations are in common_tick_profile.h and physics_tick_profile.h.
//
// Port-only: diagnostics added to measure the physics step.

#include "Physics/physics_tick_profile.h"
#if FREELANCER_ENABLE_TICK_PROFILE
#include <windows.h>

namespace
{
    thread_local FPhysicsTickProfile* G_PhysicsTickProfile = nullptr;

    int64_t ReadPhysicsProfileTicks()
    {
        LARGE_INTEGER Ticks;
        QueryPerformanceCounter(&Ticks);
        return Ticks.QuadPart;
    }
}

FPhysicsTickProfile* __cdecl PhySys::SetTickProfile(FPhysicsTickProfile* Profile)
{
    FPhysicsTickProfile* const Previous = G_PhysicsTickProfile;
    G_PhysicsTickProfile = Profile;
    return Previous;
}

FPhysicsTickScope::FPhysicsTickScope(EPhysicsTickSection InSection)
    : Profile(G_PhysicsTickProfile), Section(InSection), Start(0)
{
    if (Profile != nullptr)
        Start = ReadPhysicsProfileTicks();
}

FPhysicsTickScope::~FPhysicsTickScope()
{
    Stop();
}

void FPhysicsTickScope::Stop()
{
    if (Profile == nullptr)
        return;
    Profile->Ticks[static_cast<int>(Section)] += ReadPhysicsProfileTicks() - Start;
    Profile = nullptr;
}

#else
FPhysicsTickProfile* __cdecl PhySys::SetTickProfile(FPhysicsTickProfile*)
{
    return nullptr;
}
#endif
