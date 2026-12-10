// The CMissionBriefing client state (CLIENT_STATE_MISSION_BRIEFING), a singleton the CGF base
// frame hands over to after RequestGameflowMissionBriefing.
//
// Retail: freelancer.exe, class MissionBriefing.

#pragma once

// The CGF base frame answers CLIENT_STATE_MISSION_BRIEFING after
// RequestGameflowMissionBriefing; the client state switch then destroys CGF and Inits this
// state with 0. The nav-map flags g_MissionBriefingNavMapUp and g_MissionBriefingContinue and
// the stored base live in GF.cpp, where their accessors are.

#include "Core/IEnvironment.h"

// PreInit is called by InitializeEngine, Shutdown by the client teardown.
IEnvironment* GetMissionBriefingState();
